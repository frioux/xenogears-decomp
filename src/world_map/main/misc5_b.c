#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"

// Tile coordinates the sprite-group calls below read out of the scratchpad: the
// three halfwords at 0x1F8000A0 are one short vector, handed over by address.
#define WORLD_MAP_TILE_POS ((SVECTOR *)0x1F8000A0)

// sprite group this slot drives, and how long its activation lasts
#define WORLD_MAP_SPRITE_GROUP9 9
#define WORLD_MAP_SPRITE_GROUP9_TIMER 60

// the map display buffer copied into VRAM when a mode initialises, and the VRAM
// position it is copied to
#define WORLD_MAP_SCREEN_WIDTH 320
#define WORLD_MAP_SCREEN_HEIGHT 216
#define WORLD_MAP_SCREEN_VRAM_X 0x2C0
#define WORLD_MAP_SCREEN_VRAM_Y 0x100

// the archive directory this overlay's files are read through
#define WORLD_MAP_ARCHIVE_DIRECTORY_INDEX 0x24

// the two scene layers each group actor pair scales (4/5 and 6/7)
#define WORLD_MAP_GROUP_LAYER_COUNT 2

// the 12-bit fixed-point scale both layer updaters clamp to
#define WORLD_MAP_SCALE_MAX 0x7F00

typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ s16 command;
    /* 0x06 */ u8 unk6[0x1A];
    /* 0x20 */ s16 state;
    /* 0x22 */ u16 stateTimer;
    /* 0x24 */ u8 unk24[0x4];
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ s32 w; // fourth word of the x/y/z vector, copied whole with it
    /* 0x38 */ u32 dirX;
    /* 0x3C */ u32 dirY;
    /* 0x40 */ u32 dirZ; // added to z every update
    /* 0x44 */ u8 unk44[0xC];
    /* 0x50 */ s32 unk50;
    /* 0x54 */ s32 unk54;
    /* 0x58 */ s32 unk58;
    /* 0x5C */ s32 unk5C;
    /* 0x60 */ s32 unk60; // path speed acceleration per frame
    /* 0x64 */ u8 unk64[0x18];
    /* 0x7C */ s32 unk7C; // 12.12 proximity scale, walked between 0x1000 and 0xF000
} WorldMapPlayer; // Size: 0x80

// sound-effect bank header: +0x14 is the sed id sound commands are played from,
// the same field SoundFile declares at the same offset
typedef struct {
    /* 0x00 */ u8 unk0[0x14];
    /* 0x14 */ u16 sedId;
} SoundSedsBank; // Size: unknown, only +0x14 is read

// One control point of the track table at g_WorldMapGroup0PathPoints (stride 8): three halfword
// coordinates that WorldMapInterpolateQuadraticVector reads, plus the -1
// terminator that ends a track.
typedef struct {
    /* 0x00 */ s16 vx;
    /* 0x02 */ s16 vy;
    /* 0x04 */ s16 vz;
    /* 0x06 */ s16 unk6;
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
    /* 0x02 */ u8 unk2[0x6];
    /* 0x08 */ WorldMapPos pos;
    /* 0x18 */ SVECTOR rot;
    /* 0x20 */ MATRIX mat;
    /* 0x40 */ u8 *pPrimHeader; // header whose +0x4 is the prim count
    /* 0x44 */ u8 unk44[0x4];
    /* 0x48 */ u8 *pPrims; // prim list drawn for the layer
    /* 0x4C */ u8 *pPrimsCopy; // the layer's copy of pPrims
    /* 0x50 */ struct WorldMapSceneLayer *pParent; // layer WorldMapSetSpriteSetParent hangs this set off
} WorldMapSceneLayer; // Size: 0x54

// the prim template header a layer's pPrimHeader points at: +0x4 is how many
// prims WorldMapSetupPrimTemplates copies out of the layer's pPrims
typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ u16 primCount;
} WorldMapPrimHeader; // Size: unknown, only +0x4 is read

extern WorldMapPlayer *g_WorldMapSlots;
extern WorldMapSceneLayer *g_WorldMapGroups;
extern u16 g_WorldMapSlotStateIds[];
extern u16 g_WorldMapSlotStateFrames[];
extern WorldMapTrackPoint g_WorldMapGroup0PathPoints[];
extern u16 g_WorldMapActorParamStateIds[];
extern u16 g_WorldMapActorParamStateFrames[];
extern s16 g_WorldMapCameraRot;
// The three g_WorldMapCameraTarget words at 0x8009BE28 are one x/y/z triple. A field
// address of a struct-typed symbol survives gcc's `*&x` fold where the address of the
// plain global does not, and case 4 of func_8007ADD4 keeps that address in a register.
extern WorldMapPos g_WorldMapCameraTargetTriple __asm__("g_WorldMapCameraTarget");
extern WorldMapPos g_WorldMapScrollTriple __asm__("g_WorldMapScrollX");
extern WorldMapPos g_WorldMapScrollTargetTriple __asm__("g_WorldMapScrollTargetX");
extern s16 g_WorldMapViewRotationY;
extern s16 g_WorldMapViewRotationZ;
// the two offsets accumulated by the random jitter below: [0] the path frame
// func_80097244 builds the view matrix from, [1] the one WorldMapBuildPathFrame fills
extern SVECTOR g_WorldMapPathFrame[];
extern u16 D_8009BD42;
extern u16 D_8009BD44;
extern u16 D_8009BD48;
extern u16 D_8009BD4A;
extern u16 D_8009BD4C;
extern s32 D_8009BD50;
extern s32 D_8009BD54;
extern s32 D_8009BD58;
extern WorldMapTrackPoint g_WorldMapCameraPathPoints[];
extern void WorldMapWrapDelta(void *pVec);
extern MATRIX g_WorldMapViewMatrix;
extern void WorldMapBuildPathFrame(void *, void *, s32, void *);
extern void func_80097244(s32 *pPos);
extern int rand(void);
extern s32 g_WorldMapFadeLevel;
extern s32 g_WorldMapCameraTarget;
extern s32 g_WorldMapCameraTargetY;
extern s32 g_WorldMapCameraTargetZ;
extern s32 g_WorldMapPlayerPosition;
extern s32 g_WorldMapPlayerPositionY;
extern s32 g_WorldMapPlayerPositionZ;
extern s32 g_WorldMapCameraHeight;
extern s32 g_WorldMapScrollTargetX;
extern s32 g_WorldMapScrollTargetY;
extern s32 g_WorldMapScrollTargetZ;
extern s32 g_WorldMapScrollZ;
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
extern void WorldMapFreeTileVertexBuffers(void);
extern void WorldMapFreeSemiTransPrimBuffers(void);
extern void WorldMapFreeTileAnimEntries(void);
extern void WorldMapFreeFrameAnimEntries(void);
extern void WorldMapFreeSpriteGroupTable(void);
extern void WorldMapFreePrimTemplateBuffers(void);
extern void WorldMapFreeGridImages(void);
extern void WorldMapFreeSlotPool(void);
extern void WorldMapWrapPosition(void *p);
extern s32 func_80093A5C(s32, s32);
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
extern s32 g_WorldMapDrawMode;
extern s32 g_WorldMapLoopActive;
extern s32 g_WorldMapAreaMode;
extern s32 g_WorldMapMode4EntryTriggered;
extern void (*g_WorldMapWrapPositionsCallback)(void);
extern void WorldMapWrapTileVertexPositions(void);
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
extern void func_800736DC(void);
extern void func_800863E0(void);
extern void WorldMapInitTileAnimEntries(void);
extern void WorldMapInitFrameAnimEntries(void);
extern void WorldMapSetupMapPrims(void);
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
extern void WorldMapAllocSemiTransPrimBuffers(void);
extern void WorldMapInitRandomTimers(void);
extern void WorldMapModeInitFadeRect(void);
extern void func_800925A0(void);
extern int WorldMapInitActorParamsFromTable(int idx);
extern int func_8007C3B8(int idx);
extern int WorldMapSnapCameraToPlayer(int idx);
extern int func_8007C7D8(int idx);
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
extern void WorldMapUpdateFrameWithParticles(void);
extern void WorldMapSetupPrimTemplates(void *pBlock, s32 arg, s32 arg2);

// The slot handler WorldMapAddSlot(WorldMapInitActorParamsFromTable, func_8007C3B8)
// registers: switches on pPlayer->state (65 cases). Its table has to sit at an 8-aligned
// rodata offset, which is the only reason this unit is split out of main/misc5.
s32 func_8007C3B8(s32 idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    u16 *pScratchPos = (u16 *)0x1F800000;

    switch (pPlayer->state) {
    case 0:
        break;
    case 1:
        if ((s16)--pPlayer->stateTimer < 0) {
            pPlayer->state = g_WorldMapActorParamStateIds[pPlayer->unk50];
            pPlayer->stateTimer = g_WorldMapActorParamStateFrames[pPlayer->unk50];
            pPlayer->unk50++;
        }
        break;
    case 2:
        WorldMapStartSlot(2, 1);
        pPlayer->state = 1;
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0xD);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0xE);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0xF);
        break;
    case 0x10:
        *(volatile u16 *)&pScratchPos[0x51] = 0;
        pScratchPos[0x50] = g_WorldMapCameraTarget >> 12;
        pScratchPos[0x52] = g_WorldMapCameraTargetZ >> 12;
        WorldMapInitSpriteGroupSprites(0x14, (void *)&pScratchPos[0x50], 0);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x10);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x11);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x12);
        pPlayer->state = 1;
        break;
    case 0x11:
        WorldMapStartSlot(2, 2);
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = 1;
        pPlayer->state = 1;
        g_WorldMapDrawMode = 0x40;
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x13);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x14);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x15);
        break;
    case 0x12:
        WorldMapStartSlot(2, 3);
        WorldMapStartSlot(3, 1);
        WorldMapStartSlot(4, 1);
        WorldMapStartSlot(5, 1);
        WorldMapStartSlot(6, 1);
        WorldMapStartSlot(7, 1);
        WorldMapStartSlot(0, 0xC);
        g_WorldMapTpageAbr = 1;
        g_WorldMapDrawMode = 1;
        pPlayer->state = 1;
        break;
    case 0x13:
        WorldMapStartSlot(2, 4);
        WorldMapStartSlot(9, 1);
        pPlayer->state = 1;
        break;
    case 0x14:
        WorldMapStartSlot(2, 6);
        WorldMapStartSlot(3, 2);
        WorldMapStartSlot(9, 2);
        pPlayer->state = 1;
        break;
    case 0x16:
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = 2;
        g_WorldMapDrawMode = 4;
        pPlayer->state = 1;
        break;
    case 0x40:
        g_WorldMapLoopActive = 0;
        g_WorldMapAreaMode = 0;
        pPlayer->state = 1;
        break;
    }
    return 1;
}


// The volatile casts, the pRot pointer local and the empty do-while are all
// load-bearing, not debris: without them gcc's -O2 scheduler hoists the three
// position loads above the unk7C store and sinks the six target stores below
// the unk58/unk50 stores (44.62% at the same 180 bytes); the do-while's basic-
// block boundary is what lets the unk50 store land in the jr delay slot.
int WorldMapSnapCameraToPlayer(int idx) {
    WorldMapPlayer *pPlayer;
    s32 a;
    s32 b;
    s16 *pRot;
    s32 c;

    *(volatile s32 *)&g_WorldMapFadeLevel = 0x78;
    *(volatile s32 *)&g_WorldMapCameraHeight = 0x400000;
    pPlayer = g_WorldMapSlots + idx;
    *(volatile s32 *)&g_WorldMapRotationMatrixValid = 1;
    *(volatile u32 *)&pPlayer->unk7C = 0x1000;
    a = *(volatile s32 *)&g_WorldMapPlayerPosition;
    pRot = &g_WorldMapCameraRot;
    b = *(volatile s32 *)&g_WorldMapPlayerPositionY;
    c = *(volatile s32 *)&g_WorldMapPlayerPositionZ;
    do {
    } while (0);
    *(volatile s16 *)pRot = -0x40;
    *(volatile s16 *)&g_WorldMapViewRotationY = 0;
    *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
    *(volatile s32 *)&g_WorldMapCameraTarget = a;
    *(volatile s32 *)&g_WorldMapScrollTargetX = a;
    *(volatile s32 *)&g_WorldMapCameraTargetY = b;
    *(volatile s32 *)&g_WorldMapScrollTargetY = b;
    *(volatile s32 *)&g_WorldMapCameraTargetZ = c;
    *(volatile s32 *)&g_WorldMapScrollTargetZ = c;
    *(volatile s32 *)&pPlayer->unk58 = 0x40;
    pPlayer->unk50 = 0;
    return 1;
}

// 96.50% PARK (1172 bytes / 293 insns = retail's exact size and count, 180 differing lines, of
// which the two jtbl operands, the .L label offsets and the `addiu r,r,+8` relocation spellings
// (g_WorldMapScrollTargetTriple.z IS g_WorldMapScrollTargetZ, link-identical) are unfixable).
// RESIDUALS, in diff order:
// 1. case 4: retail emits `move a2,zero; sh zero,162(s3)` BEFORE the two g_WorldMapCameraTarget
//    loads, ours sinks both behind them (4 instructions displaced, no size change). A
//    do { } while (0) after `((u16 *)pScratch)[0x51] = 0;` measures 91.86% / 196 differing
//    lines: it splits the block those loads want to hoist into. Wrong knob.
// 2. `g_WorldMapPathFrame[0].vx = ((SVECTOR *)pScratch)->vy;` compiles to `lhu a0,2(s3)` where
//    retail has `lh a0,2(s3)`: the destination is a 16-bit field, so cc1 narrows the
//    sign-extending load away. Tried ((s16 *)pScratch)[1] and an intermediate s32 local - both
//    also lhu.
// 3. tail block: retail hoists `lui v1,%hi(g_WorldMapCameraTargetY) / lw v1` above the
//    D_8009BD44 store and keeps that value in $v1 with the negu in $v0; ours is mirrored.
//    One allocator tie over two adjacent temporaries.
// WHAT CLOSED 84.09 -> 96.50 this round (each measured):
// (1) 84.09 -> 85.15: `*pCamZ = *pScrollZ;` in BOTH camera blocks instead of
//     `nTargetZ = *pScrollZ; *pCamZ = nTargetZ;`. With the temp, cc1 coalesced the load into the
//     DYING pScrollZ's $s0 (`lw s0,0(s0)`) and case 0's pScroll fell to $a0 where retail has
//     $a1; without it case 0 is instruction- and register-exact.
// (2) 85.15 -> 93.43: two `do { } while (0);` barriers in the InterpolateQuadraticVector tail -
//     one after `D_8009BD58 = 0;` (keeps `li v1,-0x1000` from hoisting above the zero stores)
//     and one between the D_8009BD44 and D_8009BD4A stores (retail stores BD44 first). A barrier
//     after `D_8009BD50 = 0;`/`D_8009BD54` instead measures 92.59, and with the tail also split
//     after `D_8009BD54` 91.86 - the boundary has to sit above the constant, not above the loads.
// (3) 93.43 -> 96.50: the jitter epilogue writes the shared path-frame fields through the typed
//     array, `g_WorldMapPathFrame[0].vy += ...; g_WorldMapPathFrame[1].vy += ...;` (0x8009BD42
//     and 0x8009BD4A are PathFrame[0].vy and PathFrame[1].vy). That is what holds 0x8009BD42's
//     address in ONE register (`lui a3 / addiu a3 / lhu v1,0(a3) ... sh v1,0(a3)`) as retail
//     does, where the D_ scalar form re-forms it through `lui at` on both uses.
// Measured dead: the typed-array spelling for the WHOLE tail (1168 bytes / 292 insns, 4 short).
// The D_ scalars stay for 0x8009BD48/4C and 0x8009BD50/54/58 (a 12-byte s32 triple no header
// types yet).
//
// RE-MEASURED 96.50% / 1172 bytes / 293 insns = retail's exact size and count. Of the 180
// differing lines everything except THREE sites is a relocation spelling that links
// identically: the two jtbl operands are `.rodata+0x108/0x120` against jtbl_8006FD58/70 (the
// same offsets - the unit owns its table range, config/world_map.yaml line 64), the D_ addend
// folds that keep a named base (`g_WorldMapScrollTargetX+8` IS g_WorldMapScrollTargetZ at
// 0x8009D564, `g_WorldMapScrollX+8` IS g_WorldMapScrollZ, `g_WorldMapCameraTarget+8` IS
// g_WorldMapCameraTargetZ, `g_WorldMapPathFrame+2/+10` ARE D_8009BD42/BD4A, and
// D_8009A4F8/A568 ARE g_WorldMapCameraPathPoints+0x108/+0x178), and the .L label offsets.
// The three REAL residuals were re-confirmed by reading build/src/.../misc5_b.c.s, not by
// objdiff: (1) case 4 emits `move a2,zero; sh zero,162(s3)` after the two camera-target
// lui/lw pairs where retail has them before; (2) `lhu $4,2($19)` where retail has
// `lh $a0,2(s3)` (residual 2 above, unchanged); (3) the tail loads g_WorldMapCameraTargetY
// (lui+lw) after the D_8009BD44 store where retail loads it right after the D_8009BD54 store,
// and the v0/v1 pair mirrors with that placement.
// Measured dead this round: the s32-intermediate lever for (2) (`s32 nFrameVx` assigned the
// scratch vy and stored next line) still compiles `lhu $4,2($19)` - the local is a single-use
// copy of a field whose destination is also 16-bit, so cc1 folds it back. Preset screen on
// this body: gcc-2.7.2-cdk 81.46, -O3 96.50 (byte-identical schedule), 2.6.0 and -G0 reject it.
//
// ROUND 672 RE-MEASURED 96.50% / 1172 bytes / 293 insns and tried the three residuals again:
// (1) case 4 -- a `u16 *pPos = (u16 *)pScratch + 0x50;` local (the shape retail's own
//     `addiu s0,s3,160 / move a1,s0` shows) keeps 96.50 and is kept for its readability; the
//     two-instruction sink of `move a2,zero; sh zero,162(s3)` is unchanged by it.
// (2) tail -- a top-declared `s32 nCamY = g_WorldMapCameraTargetY;` placed between the
//     D_8009BD54 store and the PathFrame store measures 95.53, and the same local in place of the
//     do{}while(0) barrier before D_8009BD4A measures 93.69: the barrier is worth more than the
//     hoisted load. Both reverted.
// (3) the `lh`/`lhu` narrowing: not retried, measured dead twice above.
// permute.sh CANNOT run on this function: the permuter's objdump fold asserts on its
// R_MIPS_PC16 branch relocations (`permute.py fold -> process_mips_reloc`), so the base never
// parses. Every residual left is a scheduler/allocator tie in a body that is the right size.
/*
s32 func_8007C7D8(s32 idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    WorldMapTrackPoint *pPoint;
    s32 *pScratch = (s32 *)PSX_SCRATCH; // interpolated position (16.16), then the wrap delta
    s32 nOffset;
    s16 nCommand;
    s32 jitter;

    nCommand = (u16)pPlayer->command - 1;
    switch (nCommand) {
    case 0:
        pPlayer->state = 1;
        pPlayer->unk5C = 0x8200;
        pPlayer->command = 0;
        pPlayer->unk60 = 1;
        break;
    case 1:
        pPlayer->command = 0;
        pPlayer->state = 3;
        break;
    case 2:
        pPlayer->command = 0;
        pPlayer->state = 4;
        break;
    case 3:
        pPlayer->state = 5;
        pPlayer->unk5C = 0xA800;
        pPlayer->command = 0;
        pPlayer->unk60 = 8;
        break;
    case 4:
        break;
    case 5:
        pPlayer->state = 6;
        pPlayer->command = 0;
        pPlayer->unk50 = 0;
        pPlayer->unk58 = 0x40;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      &g_WorldMapCameraRot);
    }
    switch (pPlayer->state) {
    case 2:
        pPlayer->unk58 -= pPlayer->unk60;
        if (pPlayer->unk58 < 0) {
            pPlayer->unk58 = 0;
            pPlayer->state = 0;
        }
        // fallthrough
    case 1:
        pPlayer->unk50 += pPlayer->unk58;
        if (pPlayer->unk50 > pPlayer->unk5C) {
            pPlayer->state = 2;
        }
        // fallthrough
    case 0:
    moveCamera: {
        s32 *pScrollZ = &g_WorldMapScrollTargetTriple.z;
        s32 *pCamZ = &g_WorldMapCameraTargetTriple.z;
        s32 *pScroll = &g_WorldMapScrollTriple.z;

        pScratch[2] = *pScrollZ - *pCamZ;
        pScratch[1] = 0;
        pScratch[0] = 0;
        WorldMapWrapDelta(pScratch);
        *pScroll += pScratch[2];
        *pCamZ = *pScrollZ;
        nOffset = pPlayer->unk50;
        pPoint = &g_WorldMapCameraPathPoints[33 + (nOffset >> 12)];
        break;
    }
    case 3:
        pPlayer->unk7C = 0xF000;
        pPlayer->state = 0;
        goto moveCamera;
    case 4: {
        u16 *pPos = (u16 *)pScratch + 0x50;

        pPos[1] = 0;
        pPos[0] = g_WorldMapCameraTarget >> 12;
        pPos[2] = g_WorldMapCameraTargetZ >> 12;
        WorldMapInitSpriteGroupSprites(0x1A, pPos, 0);
        WorldMapInitSpriteGroupSprites(0x1B, pPos, 0);
        pPlayer->unk7C -= 0x120;
        if (pPlayer->unk7C < 0x1000) {
            pPlayer->unk7C = 0x1000;
            pPlayer->state = 0;
            WorldMapDeactivateSpriteGroup(0x1A);
            WorldMapDeactivateSpriteGroup(0x1B);
        }
        goto moveCamera;
    }
    case 5:
        pPlayer->unk58 = 0x100;
        pPlayer->state = 1;
        goto moveCamera;
    case 6: {
        s32 *pScrollZ = &g_WorldMapScrollTargetTriple.z;
        s32 *pCamZ = &g_WorldMapCameraTargetTriple.z;
        s32 *pScroll = &g_WorldMapScrollTriple.z;

        pScratch[2] = *pScrollZ - *pCamZ;
        pScratch[1] = 0;
        pScratch[0] = 0;
        WorldMapWrapDelta(pScratch);
        *pScroll += pScratch[2];
        g_WorldMapCameraTarget = g_WorldMapScrollTargetX;
        g_WorldMapCameraTargetY = g_WorldMapScrollTargetY;
        *pCamZ = *pScrollZ;
        do {
        } while (0);
        pPlayer->unk50 += pPlayer->unk58;
        if (pPlayer->unk50 >= 0x4801) { // past the end of the walk
            pPlayer->unk58--;
            if (pPlayer->unk58 < 0) {
                pPlayer->unk58 = 0;
            }
        }
        nOffset = pPlayer->unk50;
        pPoint = &g_WorldMapCameraPathPoints[47 + (nOffset >> 12)];
        break;
    }
    default:
        goto skipPath;
    }
    if (pPoint[2].unk6 != -1) {
        WorldMapInterpolateQuadraticVector(nOffset & 0xFFF, (s16 *)pPoint,
                                           (s16 *)&pPoint[1], (s16 *)&pPoint[2], pScratch);
        D_8009BD4C = 0;
        D_8009BD48 = 0;
        D_8009BD58 = 0;
        do {
        } while (0);
        D_8009BD50 = 0;
        D_8009BD54 = -0x1000;
        g_WorldMapPathFrame[0].vx = ((SVECTOR *)pScratch)->vy;
        D_8009BD44 = -(pScratch[2] >> 16);
        do {
        } while (0);
        D_8009BD4A = g_WorldMapCameraTargetY >> 12;
        D_8009BD42 = pScratch[1] >> 16;
    }
    func_80097244((s32 *)g_WorldMapPathFrame);
    WorldMapExtractRotationFromMatrix(&g_WorldMapViewMatrix, (SVECTOR *)&g_WorldMapCameraRot);
skipPath:
    jitter = rand() % (pPlayer->unk7C >> 12) - (pPlayer->unk7C >> 13);
    ((u16 *)pScratch)[0x51] = jitter;
    g_WorldMapPathFrame[0].vy += ((u16 *)pScratch)[0x51];
    g_WorldMapPathFrame[1].vy += ((u16 *)pScratch)[0x51];
    return 1;
}*/
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc5_b", func_8007C7D8);







int WorldMapInitGroup4Actor(int idx) {
    WorldMapSceneLayer *pLayer;
    WorldMapPlayer *pPlayer;

    WorldMapSetSpriteSetParent(4, 0);
    WorldMapSetSpriteSetParent(4, 2);
    WorldMapSetSpriteSetParent(4, 1);
    WorldMapSetSpriteSetParent(4, 3);
    pLayer = &g_WorldMapGroups[4];
    pLayer->hidden = 0;
    pLayer->rot.vx = pLayer->rot.vy = pLayer->rot.vz = 0;
    RotMatrixYXZ(&pLayer->rot, &pLayer->mat);
    pPlayer = g_WorldMapSlots + idx;
    pPlayer->dirZ = -0x4000;
    pPlayer->x = 0xD00000;
    pPlayer->dirY = 0;
    pPlayer->dirX = 0;
    pPlayer->y = 0;
    pPlayer->z = 0x400000;
    return 1;
}
int WorldMapUpdateGroup4Actor(int idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    WorldMapSceneLayer *pBlock = (WorldMapSceneLayer *)&((u8 *)g_WorldMapGroups)[0x150];
    u16 *pScratchPos = (u16 *)0x1F800000;
    s32 scratchX;
    s32 scratchZ;
    s16 mode;

    mode = pPlayer->command;
    if (mode == 1) {
        pPlayer->command = 0;
        pPlayer->state = 1;
    } else if (mode == 2) {
        pPlayer->command = 0;
        pPlayer->state = 2;
    }
    pPlayer->z += pPlayer->dirZ;
    WorldMapWrapPosition(&pPlayer->x);
    pBlock->pos.x = pPlayer->x >> 12;
    pBlock->pos.y = pPlayer->y >> 12;
    pBlock->pos.z = pPlayer->z >> 12;
    pScratchPos[0x50] = pPlayer->x >> 12;
    pScratchPos[0x51] = pPlayer->y >> 12;
    pScratchPos[0x52] = pPlayer->z >> 12;
    WorldMapInitSpriteGroupSprites(0x13, (void *)&pScratchPos[0x50], 0);
    switch (pPlayer->state) {
    case 1:
        WorldMapInitSpriteGroupSprites(0x1F, (void *)&pScratchPos[0x50], 0);
        /* fallthrough */
    case 0:
        g_WorldMapScrollTargetZ = pPlayer->z;
        break;
    case 2:
        WorldMapInitSpriteGroupSprites(0x1F, (void *)&pScratchPos[0x50], 0);
        break;
    }
    return 1;
}
int WorldMapInitGroup5Actor(int idx) {
    WorldMapSceneLayer *pLayer;
    WorldMapPlayer *pPlayer;

    WorldMapSetSpriteSetParent(5, 6);
    pLayer = &g_WorldMapGroups[5];
    pLayer->hidden = 0;
    pLayer->rot.vx = pLayer->rot.vy = pLayer->rot.vz = 0;
    RotMatrixYXZ(&pLayer->rot, &pLayer->mat);
    pPlayer = g_WorldMapSlots + idx;
    pPlayer->dirZ = -0x4000;
    pPlayer->x = 0xB00000;
    pPlayer->state = 0;
    pPlayer->dirY = 0;
    pPlayer->dirX = 0;
    pPlayer->y = 0;
    pPlayer->z = 0x200000;
    return 1;
}
int WorldMapUpdateGroup5Actor(int idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    WorldMapSceneLayer *pLayer = &g_WorldMapGroups[5];

    if (pPlayer->command == 1) {
        pPlayer->command = 0;
        pPlayer->state = 1;
    }
    pPlayer->z += pPlayer->dirZ;
    WorldMapWrapPosition(&pPlayer->x);
    pPlayer->y = func_80093A5C(pPlayer->x, pPlayer->z) - 0x4000;
    pLayer->pos.x = pPlayer->x >> 12;
    pLayer->pos.y = pPlayer->y >> 12;
    pLayer->pos.z = pPlayer->z >> 12;
    WORLD_MAP_TILE_POS->vx = pPlayer->x >> 12;
    // retail holds the scratchpad address in a general register for the vz store;
    // a fresh local folds back to the absolute-lui form (348 bytes, 95.72%), so the
    // dead index parameter carries it
    idx = 0x1F8000A0;
    WORLD_MAP_TILE_POS->vy = pPlayer->y >> 12;
    ((SVECTOR *)idx)->vz = pPlayer->z >> 12;
    WorldMapInitSpriteGroupSprites(0x15, WORLD_MAP_TILE_POS, 0);
    if (pPlayer->state == 1) {
        WORLD_MAP_TILE_POS->vx = pPlayer->x >> 12;
        WORLD_MAP_TILE_POS->vy = pPlayer->y >> 12;
        WORLD_MAP_TILE_POS->vz = pPlayer->z >> 12;
        WorldMapInitSpriteGroupSprites(0x1E, WORLD_MAP_TILE_POS, 0);
    }
    return 1;
}
int WorldMapInitGroup9Actor(int idx) {
    WorldMapSceneLayer *pLayer;
    WorldMapPlayer *pPlayer;

    WorldMapSetSpriteSetParent(9, 7);
    WorldMapSetSpriteSetParent(9, 8);
    pLayer = &g_WorldMapGroups[9];
    pLayer->hidden = 0;
    pLayer->rot.vx = pLayer->rot.vy = pLayer->rot.vz = 0;
    RotMatrixYXZ(&pLayer->rot, &pLayer->mat);
    pPlayer = g_WorldMapSlots + idx;
    pPlayer->dirZ = -0x4000;
    pPlayer->dirY = 0;
    pPlayer->dirX = 0;
    pPlayer->x = 0xC00000;
    pPlayer->y = 0;
    pPlayer->z = 0;
    return 1;
}
int WorldMapUpdateGroup9Actor(int idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    WorldMapSceneLayer *pLayer = g_WorldMapGroups;

    if (pPlayer->command == 1) {
        pPlayer->command = 0;
        pLayer[9].hidden = 1;
        pLayer[7].hidden = 1;
        pLayer[8].hidden = 1;
        WorldMapDeactivateSpriteGroup(0x16);
        return 3;
    }
    pPlayer->z += pPlayer->dirZ;
    WorldMapWrapPosition(&pPlayer->x);
    pPlayer->y = func_80093A5C(pPlayer->x, pPlayer->z) - 0x4000;
    pLayer[9].pos.x = pPlayer->x >> 12;
    pLayer[9].pos.y = pPlayer->y >> 12;
    pLayer[9].pos.z = pPlayer->z >> 12;
    WORLD_MAP_TILE_POS->vx = pPlayer->x >> 12;
    WORLD_MAP_TILE_POS->vy = pPlayer->y >> 12;
    WORLD_MAP_TILE_POS->vz = pPlayer->z >> 12;
    WorldMapInitSpriteGroupSprites(0x16, WORLD_MAP_TILE_POS, 0);
    return 1;
}

int WorldMapInitGroup10Actor(int idx) {
    WorldMapSceneLayer *pLayer;
    WorldMapPlayer *pPlayer;

    WorldMapSetSpriteSetParent(0xA, 0xB);
    pLayer = &g_WorldMapGroups[10];
    pLayer->hidden = 0;
    pLayer->rot.vx = pLayer->rot.vy = pLayer->rot.vz = 0;
    RotMatrixYXZ(&pLayer->rot, &pLayer->mat);
    pPlayer = g_WorldMapSlots + idx;
    pPlayer->dirZ = -0x4000;
    pPlayer->x = 0xE00000;
    pPlayer->dirY = 0;
    pPlayer->dirX = 0;
    pPlayer->y = 0;
    pPlayer->z = 0x100000;
    return 1;
}

int WorldMapUpdateGroup10Actor(int idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    WorldMapSceneLayer *pLayer = g_WorldMapGroups;

    if (pPlayer->command == 1) {
        pPlayer->command = 0;
        pLayer[10].hidden = 1;
        pLayer[11].hidden = 1;
        WorldMapDeactivateSpriteGroup(0x17);
        WORLD_MAP_TILE_POS->vx = pPlayer->x >> 12;
        WORLD_MAP_TILE_POS->vy = pPlayer->y >> 12;
        WORLD_MAP_TILE_POS->vz = pPlayer->z >> 12;
        WorldMapInitSpriteGroupSprites(0x1C, WORLD_MAP_TILE_POS, 0);
        return 3;
    }
    pPlayer->z += pPlayer->dirZ;
    WorldMapWrapPosition(&pPlayer->x);
    pPlayer->y = func_80093A5C(pPlayer->x, pPlayer->z) - 0x4000;
    pLayer[10].pos.x = pPlayer->x >> 12;
    pLayer[10].pos.y = pPlayer->y >> 12;
    pLayer[10].pos.z = pPlayer->z >> 12;
    WORLD_MAP_TILE_POS->vx = pPlayer->x >> 12;
    WORLD_MAP_TILE_POS->vy = pPlayer->y >> 12;
    WORLD_MAP_TILE_POS->vz = pPlayer->z >> 12;
    WorldMapInitSpriteGroupSprites(0x17, WORLD_MAP_TILE_POS, 0);
    return 1;
}
