#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/memory.h"
#include "psyq/rand.h"
#include "system/model.h"
#include "system/sound.h"

// The fade table is 0xC0 halfword entries, filled by WorldMapFillFadeTable; the slot's
// fade level walks between these two bounds.
#define WORLD_MAP_FADE_ENTRY_COUNT 0xC0
#define WORLD_MAP_FADE_LEVEL_MAX 0x40
#define WORLD_MAP_FADE_LEVEL_MIN 2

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
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ s16 command;
    /* 0x06 */ s16 targetSlot;
    /* 0x08 */ u8 unk8[0x18];
    /* 0x20 */ s16 state;
    /* 0x22 */ u16 stateTimer;
    /* 0x24 */ s16 hidden;
    /* 0x26 */ u8 pad26[0x2];
    /* 0x28 */ Vec3 pos;
    /* 0x34 */ u8 unk34[0x4];
    /* 0x38 */ s32 unk38;
    /* 0x3C */ s32 unk3C;
    /* 0x40 */ s32 unk40;
    /* 0x44 */ u8 unk44[0xC];
    /* 0x50 */ s32 unk50;
    /* 0x54 */ s32 unk54;
    /* 0x58 */ s32 unk58;
    /* 0x5C */ s32 unk5C;
    /* 0x60 */ s32 unk60;
    /* 0x64 */ u8 pad64[0x18];
    /* 0x7C */ s32 shakeAmount; // 12-bit fixed: rand() takes its range from it
} WorldMapSlot; // Size: 0x80

typedef struct WorldMapEntry {
    /* 0x00 */ u8 unk0[0x8];
    /* 0x08 */ s32 x;
    /* 0x0C */ s32 y;
    /* 0x10 */ s32 z;
    /* 0x14 */ u8 unk14[0xC];
    /* 0x20 */ MATRIX matrix;
    /* 0x40 */ ModelPart *pModel;
    /* 0x44 */ u32 unk44;
    /* 0x48 */ void *pPackets[2]; // prim lists, [0] source and [1] destination; g_WorldMapPrimPacketIndex picks one
    /* 0x50 */ struct WorldMapEntry *pParent;
} WorldMapEntry; // Size: 0x54

// One world map fade quad: a textured quad per fade-table entry, jittered by
// WorldMapUpdateFadeQuads so the wipe does not move in one block. The tpage word sits after the
// second vertex's texcoords, where the original object reads it.
typedef struct {
    /* 0x00 */ u8 tag[3];
    /* 0x03 */ u8 unk3;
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
} WorldMapFadeQuad; // Size: 0x28

// The world map frame render context g_WorldMapRenderContext points at: partial view of the
// two ordering table heads it fills each frame.
typedef struct {
    /* 0x00 */ u8 unk0[0x70];
    /* 0x70 */ u_long *pOt[2];
} WorldMapRenderContext; // partial view

extern WorldMapSlot *g_WorldMapSlots;
extern WorldMapEntry *g_WorldMapGroups;
extern WorldMapRenderContext *g_WorldMapRenderContext;
extern DR_MOVE g_WorldMapDrawMovePrims[];
extern void WorldMapInitPolyFt4Prims(WorldMapEntry *pEntry, POLY_FT4 *pPrim, s32 count, s32 abr);
extern u8 D_8009A758[];
extern void WorldMapStartSlot(s32 arg0, s32 arg1);
extern void SoundPlaySoundEffectOnFreePair(s32 arg0);
extern void SoundSetAudioManagerVolumeWithFade(s32 *pManager, s32 arg1, s32 arg2);
extern s32 *g_SoundAudioManager;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapDrawMode;
extern s32 g_WorldMapLoopActive;
extern s32 g_WorldMapAreaMode;
// externs used by the parked attempts below
extern Vec3 g_WorldMapPlayerPosition;
extern MATRIX g_WorldMapIdentityMatrix;
extern s32 g_WorldMapPlayerPositionY;
extern s32 g_WorldMapPlayerPositionZ;
extern s32 g_WorldMapCameraTarget;
extern s32 g_WorldMapCameraTargetY;
extern s32 g_WorldMapCameraTargetZ;
extern s32 g_WorldMapScrollTargetX;
extern s32 g_WorldMapScrollTargetY;
extern s32 g_WorldMapScrollTargetZ;
// The scroll target is an x/y/z triple (0x8009D55C). A function that keeps the X word's
// address in a register across calls has to read it through an array-typed alias: the
// scalar `&g_WorldMapScrollTargetX` is folded back into each access (cc1_probe.sh: scalar
// alias -> $a0, array alias -> $s0).
extern s32 g_WorldMapScrollTargetWords[] __asm__("g_WorldMapScrollTargetX");
extern s32 g_WorldMapFadeLevel;
extern s32 g_WorldMapCameraHeight;
extern s32 g_WorldMapRotationMatrixValid;
extern s16 g_WorldMapCameraRot;
extern s16 g_WorldMapViewRotationY;
extern s16 g_WorldMapViewRotationZ;
extern s16 D_1F8000A0[];
extern void WorldMapInitSpriteGroupSprites(s32, s16 *, s32);
extern u16 g_WorldMapFadeIds[];
extern u16 g_WorldMapFadeFrameCounts[];
extern s32 g_WorldMapRotationMatrixValid;
extern s32 g_WorldMapFadeLevel;
extern s32 g_WorldMapCameraTarget;
extern s32 g_WorldMapCameraTargetY;
extern s32 g_WorldMapCameraTargetZ;
extern s32 g_WorldMapScrollTargetX;
extern s32 g_WorldMapScrollTargetY;
extern s32 g_WorldMapScrollTargetZ;
extern void WorldMapSetupPrimTemplates(WorldMapEntry *pEntry, POLY_FT4 *pPrim, s32 count);
extern s16 g_WorldMapCameraRot;
extern s16 g_WorldMapViewRotationY;
extern s16 g_WorldMapViewRotationZ;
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
extern u8 *g_WorldMapFadeQuadBuffers[];
extern u8 *D_8009D15C;
extern u16 *g_WorldMapFadeTable;
extern s16 g_WorldMapPathFrame;
// Second declarations with an asm label: an address taken from a scalar global is a
// rematerialisable constant, so cc1 re-forms lui/addiu at each use or folds the store
// into the $at macro; the array form keeps the address in a register.
extern s16 g_WorldMapCameraRotTable[] __asm__("g_WorldMapCameraRot");
extern s16 g_WorldMapViewRotation[] __asm__("g_WorldMapViewRotationY");
extern s16 g_WorldMapViewRotationZTable[] __asm__("g_WorldMapViewRotationZ");
extern u16 D_8009BD42[];
extern u16 D_8009BD4A;
extern void WorldMapBuildPathFrame(s16 *pOut, s32 *pSrc, s32 nHeight, u16 *pAngles);
extern void SoundRemoveSedsEntry(void *p);
extern void WorldMapFreeTileAnimEntries(void);
extern void WorldMapFreeFrameAnimEntries(void);
extern void WorldMapFreeSpriteSets(void);
extern void WorldMapFreeTileVertexBuffers(void);
extern void WorldMapFreeSemiTransPrimBuffers(void);
extern void WorldMapFreeSpriteGroupTable(void);
extern void WorldMapFreePrimTemplateBuffers(void);
extern void WorldMapFreeSlotPool(void);
extern void WorldMapFreeGridImages(void);
// mode initialisation
typedef s32 (*WorldMapSlotFunc)(s32 index);

extern void WorldMapInitGfxEnv(void);
extern void WorldMapDrawFadeFrames(s32 arg0, s32 arg1, s32 arg2, s32 arg3);
extern s32 ArchiveDataSync(void);
extern void WorldMapDecompressMapData(void);
extern void WorldMapAllocSlotPool(void);
extern MATRIX g_WorldMapModeMatrix;
extern s32 g_WorldMapMode4EntryTriggered;
extern s32 g_WorldMapWrapPositionsCallback;
extern void WorldMapWrapTileVertexPositions(void);
extern void WorldMapComputeClipPlaneVectors(void);
extern void ArchiveCdDataSync(s32 arg0);
extern void SoundFreeLoadedWdsAndAudioManager(void);
extern void WorldMapInitSpriteSets(void);
extern void WorldMapLoadTextureClut(void);
extern void WorldMapLoadClutAndTpageIds(void);
extern void WorldMapQueueFileLoads(void);
extern void func_800736DC(void);
extern void WorldMapAllocTileVertexBuffers(void);
extern void WorldMapRelocateMapEntryOffsets(void);
extern void WorldMapInitTileAnimEntries(void);
extern void WorldMapInitFrameAnimEntries(void);
extern void WorldMapSetupMapPrims(void);
extern void WorldMapInitSpriteGroupTables(void);
extern void *g_GameCurLoadedWDS;
extern void *SoundLoadWdsFile(void *pWdsFile, s32 arg1);
extern void *g_WorldMapWdsFileBuffer;
extern void ArchiveSetIndex(s32 directoryIndex, s32 entryIndex);
extern void WorldMapSetGridPosition(Vec3 *pPos);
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
extern void WorldMapAllocSemiTransPrimBuffers(void);
extern void WorldMapAllocSpritePrimBuffers(void);
extern void WorldMapInitRandomTimers(void);
extern s32 WorldMapModeInitFadeRect(s32 index);
extern s32 func_800925A0(s32 index);
extern s32 WorldMapBeginSlotAnimFrame(s32 index);
extern s32 WorldMapUpdateSlotState(s32 index);
extern s32 WorldMapInitCameraTargetSlotAtPlayerPosition(s32 index);
extern s32 func_80081470(s32 index);
extern s32 WorldMapInitGroupSlotAtPlayerPosition(s32 index);
extern s32 WorldMapUpdateSlotColorFade(s32 index);
extern s32 WorldMapInitScaledGroupSlot(s32 index);
extern s32 WorldMapUpdateSlotColorFadeFast(s32 index);
extern s32 WorldMapInitFadePrims(s32 index);
extern s32 WorldMapUpdateFadeQuads(s32 index);
extern s32 WorldMapResetSlotColorFade(s32 index);
extern s32 WorldMapFillFadeTable(s32 index);
extern s32 WorldMapEnterNop(s32 index);
extern s32 WorldMapUpdateFrameWithParticles(s32 index);
extern s32 WorldMapSetSlotScriptTable(s32 index);
extern s32 WorldMapRunSlotScript(s32 index);
extern s32 func_800827EC(s32 index);
extern s32 func_800828DC(s32 index);
// the camera easing helpers (misc3.c) and the wrap check they feed their deltas to
extern s32 WorldMapApproachValue(s32 value, s32 target, s32 step);
extern void WorldMapApproachViewRotation(WorldMapSlot *pSlot, s32 *pScratch);
extern void WorldMapApproachHeight(WorldMapSlot *pSlot, s32 *pScratch);
extern void WorldMapApproachScrollTarget(WorldMapSlot *pSlot, s32 *pScratch);
extern void WorldMapWrapPosition(s32 *pPos);
extern s32 WorldMapSetupSpriteSetPrims(s32 index);
extern s32 WorldMapUpdateSpriteSetPrims(s32 index);
extern s32 WorldMapReturnSuccess(s32 index);
extern s32 WorldMapWaitForQueueDrain(s32 index);
extern s32 WorldMapInitNop(s32 index);
extern s32 WorldMapUpdateFrame(s32 index);

// Preset screen: every body parked below was also compiled with this unit's
// maspsx flags under gcc-2.7.2-cdk and gcc-2.6.0, and none reaches 100% (best
// alternative 95.26, equal to its current score), so the parks are C problems
// and not this unit's compiler. Per-function alternative scores are in the
// notes beside each park.
s32 WorldMapInitSlotAtScrollPosition(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->pos.x = g_WorldMapPlayerPosition.x;
    pSlot->pos.y = g_WorldMapPlayerPosition.y;
    pSlot->pos.z = g_WorldMapPlayerPosition.z;
    return 1;
}
s32 WorldMapInitSpriteGroupsAtSlotPosition(s32 index) {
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

// Best: 94.87%, 156 bytes = retail's exact size; the group entries are typed
// (pModel->polyCount, pPackets[0]). The single residue is the placement of the first
// call's argument copy: retail has `move a0,s0` between the pos.y lui and its store
// (i.e. before the Z load), this gcc puts it after the Z load and `li v1,-2048`. The
// empty do/while after the pos.y store is load-bearing (retail keeps the pos.y store
// above the Z load; without it 92.64). Declaring a pEntry variable and assigning it at
// four different source positions, and passing pGroup directly (no pEntry at all),
// all measure the identical body - the copy comes from local_alloc, not from a source
// statement. A 4-minute permuter run (1887 iterations) found nothing. Preset screen:
// cdk 87.51, gcc-2.6.0 87.15.
// Round 377 re-measured after unpark: 94.87, compiles, 156 bytes. Five more cc1_probe
// shapes (each compiled alone with this unit's cc1) give the same body with the copy
// after the li -2048: a pArg local assigned between the pos.x and pos.y stores, one
// assigned after the pos.y store, 0xFFF80000 in a local first, and the unk50/unk54
// statements swapped (gcc reorders those back). Wrapping the three trailing stores in a
// do/while moves the copy to the call site but also hands z $a0, which is what blocks
// it there. So the 4-instruction hoist of the first call's argument copy is allocator
// placement, not statement order.
// Best: 94.87%, 156 bytes = retail's exact size, compiles. ONE residue: the first call's
// a0 copy. Retail has `move a0,s0` between the pos.y lui and its sw; this cc1 emits it
// between the unk54 `li v1,-2048` and its sw (4 slots later). cc1's own .s and RTL put the
// copy at that point, so it is the placement of that copy, not a post-pass reorder.
// Round 377 re-measured after unpark: 94.87, compiles, 156 bytes.
// Best: 94.87%, 156 bytes / 39 insns = retail's exact size; re-measured this round.
// ONE residue: the first call's `move a0,s0` sits 3 slots late (after `li v1,-2048`
// instead of just before the pos.y store). sched2 placement: the copy has no
// dependences, so no source statement moves it (rounds 377 and this round re-measured
// round 377's five pArg/0xFFF80000-local shapes: identical body). Presets ruled out.
// Round 458 measured the empty-statement barrier as the only knob that MOVES the copy,
// and both of its positions miss retail by one: dropping the do/while entirely is
// 92.64 / 12 differing lines (the copy lands right after the Z load and `sll a1,a0,7`
// takes $a1); moving the barrier ABOVE the pos.y store instead of below it is 89.74 /
// 4 differing lines with the copy at its region's head, i.e. one slot LATE (after the
// Z load) and the Z load hoisted above the pos.y store; barrier on both sides is
// identical to the one below (94.87 / 2 lines). So sched2 ranks the copy below the Z
// load wherever the region starts, and retail's position - between the 0xFFF80000 lui
// and its store - is not a region head in any of the three shapes.

// Best: 94.87%, 156 bytes / 39 insns = retail's exact size, compiles. ONE residue: the first call's move a0,s0 is 3 slots late (after li v1,-2048, retail has it between the 0xFFF80000 lui and its pos.y store). Round 458 measured the empty-statement barrier as the only knob that moves it: no barrier 92.64 / 12 lines (copy right after the Z load, sll takes $a1), barrier above the pos.y store 89.74 / 4 lines (copy one slot late at the region head, Z load hoisted above the pos.y store), barrier on both sides identical to the one below (94.87 / 2 lines). sched2 ranks the copy below the Z load wherever the region starts; plus round 377's five pArg/0xFFF80000-local shapes (identical body), a 1887-iteration permuter run (NONE) and the preset screen (cdk 87.51, 2.6.0 87.15).
// Best: 94.87%, 156 bytes / 39 insns = retail's exact size; re-measured this round (round 471), compiles.
// ONE residue: the first call's move a0,s0 sits 3 slots late (right after li v1,-2048; retail has it between the 0xFFF80000 lui and its pos.y sw).
// Round 471 measured two new positions: a do-while barrier BETWEEN the pos.x and pos.y stores is byte-identical to the existing one below pos.y (94.87, same 2 lines), and declaring s32 z first (declaration order/pseudo numbers) is identical too. Presets screened (cdk 87.51, 2.6.0 87.15), permuter 1887 iterations NONE, five pArg/local shapes identical - this is sched2's ranking of the copy, park.
// Best: 94.87%, 156 bytes / 39 insns = retail's exact size, compiles (re-measured round 576).
// ONE residue: the first call's `move a0,s0` sits 4 slots late (right after `li v1,-2048`; retail has it
// right after the 0xFFF80000 lui, one slot before the pos.y store). Everything else is retail's stream.
// Round 576 re-read the diff row by row: the instruction multiset is identical and the ONLY delta is that
// slot, i.e. retail's pos.y store was scheduled one cycle after its lui where this build puts it adjacent,
// and the unrelated copy fills the gap. Prior measurements stand (do/while barrier below pos.y = 94.87,
// none = 92.64, above = 89.74; five pArg/0xFFF80000-local shapes identical; permuter 1887 iters NONE;
// preset screen cdk 87.51 / gcc-2.6.0 87.15). sched2 ranks the copy, park.
// Round 601 (re-measured live, 94.87% / 156 bytes / 39 insns = retail's exact, 2 differing
// lines = the copy alone): `pGroup = g_WorldMapGroups;` as a statement right after the
// declaration is byte-identical; assigning it AFTER the pos stores (so the load is not the
// function's first) is 76.79 / 40 lines, so the pGroup load order is retail's and fixed.
// A volatile pos.y store (meant to pin the store ahead of the Z load without the do/while)
// is 94.36 / 6 lines. Both refute the two remaining "move the source statement" routes.
// Best: 94.87%, 156 bytes / 39 insns = retail's exact size, compiles.
// ONE residue: the first call's `move a0,s0` sits 4 slots late - retail has it between the
// `lui v1,0xfff8` and its `sw v1,44(v0)`; this build puts it right after `li v1,-2048`.
// The instruction multiset is identical, so this is one scheduled slot, not a statement.
// Tried and measured (each one line): do/while barrier below the pos.y store = 94.87 (this
// body); no barrier = 92.64 / 12 lines; barrier above the pos.y store = 89.74 / 4 lines;
// barrier between pos.x and pos.y = byte-identical to the one below; inline Z (no `z` local)
// = 93.33, `li -2048` hoists to slot 12 and the copy lands at 16; Z load moved below the
// three unk stores = 93.33 / 4 lines; `do { WorldMapSetupPrimTemplates(...); } while (0)`
// on the first call (levers.md round 578, the only lever that MOVED the copy in this unit)
// = 94.36 / 8 lines, the copy falls into the jal delay slot and `sw a0,48(v0)` takes a0;
// volatile pos.y store = 94.36; `pGroup = g_WorldMapGroups;` as a bare statement =
// byte-identical; the same assignment after the pos stores = 76.79 / 40 lines; five
// pArg / 0xFFF80000-local shapes = identical; s32 z declared first = identical.
// Preset screen: gcc-2.7.2-cdk 87.51, gcc-2.6.0 87.15. Permuter 1887 iterations NONE.
// Verdict: sched2 orders this zero-successor arg copy below the may-alias store chain in
// every source shape; retail's slot is not a region head in any of them.
// Round 664 re-measured live (94.87%, 156 / 39 = retail's exact, 2 rows): spelling the
// first call's argument `&pGroup[0]` is byte-identical, so the address-of form is not the
// slot either. Left parked.
// Round 686 redo: re-measured live, 94.87% / 156 bytes / 39 insns = retail's exact, 2 rows (the
// first call's arg copy alone). New measured shapes this round, both dead: (1) 'WorldMapEntry *pArg = pGroup;'
// assigned between the pos.x and pos.y stores and used as the call's receiver AND argument is
// BYTE-IDENTICAL - copy propagation deletes the copy and re-creates it at the call; (2) no do-while
// barrier plus a volatile Z read (meant to pin the load below the pos.y store) is 92.64 / 12 rows,
// identical to the plain no-barrier body, so volatility does not pin that load either.
// Mechanism, now located: in every body the arg copy's LUID is later than the Z load's, and sched2's
// tie-break keeps the load first, so the copy never reaches the pos.y constant's delay slot; retail's
// copy must have been created BEFORE the Z load in RTL, which no spelling that survives copy
// propagation produces. The lever lookup 'move copy missing extra' has nothing on this.
// Round 727 redo: re-measured live 94.87 / 156 bytes / 39 insns = retail's exact, the same 2 rows (the first call's arg copy only).
// Presets re-screened this round: -O3 94.87 (identical object), cdk -G0 81.92, cdk -O3 does not compile, plain 2.7.2 -G0 does not compile.
// Lever 'move copy missing extra' re-read (round 570's a-global-allocno-priority-is entry: 'get the arg copy emitted above the
// stores, no source copy of the pointer survives copy-propagation') - there is no source copy left to try, so the slot stays sched2's.
// Round 747: re-measured live 94.87 / 156 bytes / 39 insns = retail's exact, the same 2 rows (the first call's arg copy only: retail schedules 'move a0,s0' between 'lui v1,0xfff8' and the pos.y store, gcc puts it after the Z load and the -0x800 li, 4 slots later). New shape this round: direct 'pSlot->pos.z = g_WorldMapPlayerPositionZ;' with the pos.z store last and no early z local = 93.33 / 4 rows (the Z load sinks to its store). Below 99%, so no permuter run (1887 iterations already NONE at round 664). Residual is the scheduler slot for the call-arg copy; no source shape reaches it.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc7", func_80080A28);
#else
s32 func_80080A28(s32 index) {
    WorldMapEntry *pGroup = g_WorldMapGroups;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    s32 z;

    pSlot->pos.x = g_WorldMapPlayerPosition.x;
    pSlot->pos.y = 0xFFF80000;
    do { } while (0); // keeps the pos.y store ahead of the Z load
    z = g_WorldMapPlayerPositionZ;
    pSlot->unk54 = -0x800;
    pSlot->unk50 = 0;
    pSlot->unk58 = 0x80;
    pSlot->pos.z = z;
    WorldMapSetupPrimTemplates(pGroup, pGroup->pPackets[0], pGroup->pModel->polyCount);
    pGroup = pGroup + 1;
    WorldMapSetupPrimTemplates(pGroup, pGroup->pPackets[0], pGroup->pModel->polyCount);
    return 3;
}
#endif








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
    WORLD_MAP_SCALE_VECTORS->first.vx = WORLD_MAP_SCALE_VECTORS->first.vz = pSlot->unk50;
    spread = pSlot->unk54;
    WORLD_MAP_SCALE_VECTORS->first.vy = WORLD_MAP_SCALE_VECTORS->second.vy = 0x1000;
    WORLD_MAP_SCALE_VECTORS->second.vx = WORLD_MAP_SCALE_VECTORS->second.vz = spread;
    ScaleMatrix(&pGroup->matrix, &WORLD_MAP_SCALE_VECTORS->first);
    ScaleMatrix(&pGroup[1].matrix, &WORLD_MAP_SCALE_VECTORS->second);
    pNextGroup = pGroup + 1;
    pSlot->unk50 += 0x180;
    if (pSlot->unk50 > 0x7FFF) {
        pSlot->unk50 = 0x7FFF;
    }
    pSlot->unk54 += 0x180;
    if (pSlot->unk54 > 0x7FFF) {
        pSlot->unk54 = 0x7FFF;
    }
    WorldMapSetPrimColors(pGroup->pPackets[g_WorldMapPrimPacketIndex], pGroup->pModel->polyCount,
                          pSlot->unk58, pSlot->unk58, pSlot->unk58);
    pGroup = pNextGroup;
    WorldMapSetPrimColors(pGroup->pPackets[g_WorldMapPrimPacketIndex], pGroup->pModel->polyCount,
                          pSlot->unk58, pSlot->unk58, pSlot->unk58);
    pSlot->unk58 -= 4;
    if (pSlot->unk58 < 0) {
        pSlot->unk58 = 0;
        return 3;
    }
    return 1;
}
// The world map mode whose slots fade the screen in through the fade table
// (WorldMapFillFadeTable, WorldMapUpdateSlotColorFade), initialised the same way as
// the other modes: load the map, its textures and its sound bank, then register each
// slot's init/update pair. Proposed name: WorldMapInitializeFadeMode.
void WorldMapInitializeFadeMode(void) {
    RECT rect;
    Vec3 *pPos;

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
    g_WorldMapWrapPositionsCallback = (s32)WorldMapWrapTileVertexPositions;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    SoundFreeLoadedWdsAndAudioManager();
    pPos = &g_WorldMapPlayerPosition;
    pPos->x = 0x4000000;
    g_WorldMapPlayerPositionY = 0xFFF40000;
    g_WorldMapPlayerPositionZ = 0x4000000;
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
    memcpy(g_SoundBankLoadBuffer, g_WorldMapSoundBankBuffer,
           ArchiveDecodeAlignedSize(g_WorldMapSoundBankFileIndex));
    g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
    SoundPlayAudioManager(g_SoundAudioManager, SPU_VOL_MAX, 0);
    WorldMapAddSlot(WorldMapModeInitFadeRect, func_800925A0);
    WorldMapAddSlot(WorldMapBeginSlotAnimFrame, WorldMapUpdateSlotState);
    WorldMapAddSlot(WorldMapInitCameraTargetSlotAtPlayerPosition, func_80081470);
    WorldMapAddSlot(WorldMapInitGroupSlotAtPlayerPosition, WorldMapUpdateSlotColorFade);
    WorldMapAddSlot(WorldMapInitScaledGroupSlot, WorldMapUpdateSlotColorFadeFast);
    WorldMapAddSlot(WorldMapInitFadePrims, WorldMapUpdateFadeQuads);
    WorldMapAddSlot(WorldMapResetSlotColorFade, WorldMapFillFadeTable);
    WorldMapAddSlot(WorldMapEnterNop, WorldMapUpdateFrameWithParticles);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocSemiTransPrimBuffers();
    WorldMapInitRandomTimers();
}

void WorldMapExitToMap1FA(void) {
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
    v = *(u16 *)&g_WorldMapViewRotationY;
    g_NextMapId = 0x1FA;
    g_NextMapFlags = 0;
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = v;
}
// The empty do/while is load-bearing: without it gcc hoists the g_WorldMapFadeIds load
// above the slot address formation (65.26%); with it the schedule is retail's.
s32 WorldMapBeginSlotAnimFrame(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    do { } while (0);
    pSlot->unk50 = 0;
    pSlot->state = g_WorldMapFadeIds[0];
    pSlot->stateTimer = g_WorldMapFadeFrameCounts[pSlot->unk50];
    pSlot->unk50 = pSlot->unk50 + 1;
    return 1;
}
s32 WorldMapUpdateSlotState(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    switch (pSlot->state) {
    case 1:
        pSlot->stateTimer = pSlot->stateTimer - 1;
        if ((s16)pSlot->stateTimer < 0) {
            pSlot->state = g_WorldMapFadeIds[pSlot->unk50];
            pSlot->stateTimer = g_WorldMapFadeFrameCounts[pSlot->unk50];
            pSlot->unk50 = pSlot->unk50 + 1;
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
        g_WorldMapDrawMode = 4;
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
// Ported from the matched misc6_b twin WorldMapInitCameraTargetsAtPlayerPosition (identical
// instruction stream). Three spellings are load-bearing: the posY/posZ loads, the slot's
// shakeAmount store and its command store must be volatile (a plain command store lets sched2
// sink it after the return constant, 88.24%; dropping all of them reorders the whole group,
// 65.74%), and the x load must be the plain field read - `&g_WorldMapPlayerPosition` re-forms
// the address with lui/addiu because a Vec3 is not one scalar object, costing an instruction
// (96.62%).
s32 WorldMapInitCameraTargetSlotAtPlayerPosition(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    u32 posX;
    u32 posY;
    u32 posZ;

    g_WorldMapRotationMatrixValid = 0;
    *(volatile u32 *)&pSlot->shakeAmount = 0x1000;
    posX = g_WorldMapPlayerPosition.x;
    posY = *(volatile u32 *)&g_WorldMapPlayerPositionY;
    posZ = *(volatile u32 *)&g_WorldMapPlayerPositionZ;
    do { } while (0);
    g_WorldMapFadeLevel = 0x78;
    g_WorldMapCameraTarget = posX;
    g_WorldMapScrollTargetX = posX;
    g_WorldMapCameraTargetY = posY;
    g_WorldMapScrollTargetY = posY;
    g_WorldMapCameraTargetZ = posZ;
    g_WorldMapScrollTargetZ = posZ;
    *(volatile s16 *)&pSlot->command = 1;
    pSlot->state = 0;
    return 1;
}



// Ported from the matched misc6_b twin WorldMapUpdateCameraSlot. Two spellings are
// load-bearing: the do-block around the two view-angle stores and the slot's 0x50 store
// (without it sched2 pulls the ViewRotationY load up over the rotation stores, 95.29% and
// one instruction short), and the unk58/unk54 stores written volatile (a plain store lets
// the same load into their delay slot, 94.48%). Retail's arm is otherwise source order.
s32 func_80081470(s32 index) {
    u8 *pScratch = (u8 *)0x1F800000;
    s16 *pRot;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    s32 angle;
    s32 diff;
    s32 shake;

    switch (pSlot->command) {
    case 1:
        pRot = g_WorldMapCameraRotTable;
        pSlot->state = 1;
        pSlot->command = 0;
        *(volatile s16 *)pRot = -0x80;
        do {
            *(volatile s16 *)&g_WorldMapViewRotationY = -0x200;
            *(volatile u16 *)&g_WorldMapViewRotationZ = 0;
            pSlot->unk50 = 0x980000;
        } while (0);
        angle = pRot[0] << 12;
        *(volatile s32 *)&pSlot->unk58 = angle;
        *(volatile s32 *)&pSlot->unk54 = angle;
        g_WorldMapCameraHeight = 0x980000;
        angle = g_WorldMapViewRotationY << 12;
        pSlot->unk60 = angle;
        pSlot->unk5C = angle;
        break;
    case 2:
        break;
    case 3:
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      &g_WorldMapCameraRot);
    }
    if (pSlot->state == 1) {
        pSlot->unk50 -= 0x10000;
        if (pSlot->unk50 < 0x630000) {
            pSlot->unk50 = 0x630000;
        }
        diff = pSlot->unk50 - g_WorldMapCameraHeight;
        if (diff != 0) {
            g_WorldMapCameraHeight += diff >> 5;
        }
        pSlot->unk54 += 0x1000;
        if (pSlot->unk54 > 0x10000) {
            pSlot->unk54 = 0x10000;
        }
        diff = pSlot->unk54 - pSlot->unk58;
        if (diff != 0) {
            pSlot->unk58 += diff >> 4;
            g_WorldMapCameraRot = pSlot->unk58 >> 12;
        }
        pSlot->unk5C += 0x10000;
        if (pSlot->unk5C > 0x4B0000) {
            pSlot->unk5C = 0x4B0000;
        }
        diff = pSlot->unk5C - pSlot->unk60;
        if (diff != 0) {
            pSlot->unk60 += diff >> 5;
            g_WorldMapViewRotationY = pSlot->unk60 >> 12;
        }
    }
    shake = rand() % (pSlot->shakeAmount >> 12) - (pSlot->shakeAmount >> 13);
    *(u16 *)(pScratch + 0xA2) = shake;
    D_8009BD42[0] = D_8009BD42[0] + shake;
    D_8009BD4A = D_8009BD4A + *(volatile u16 *)(pScratch + 0xA2);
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
    WorldMapEntry *pEntry;
    s32 posZ;

    pSlot->state = 0;
    do { } while (0); // keeps the position loads below the state store
    pSlot->pos.x = g_WorldMapPlayerPosition.x;
    pSlot->pos.y = g_WorldMapPlayerPositionY - 0x100000;
    pEntry = &g_WorldMapGroups[2];
    do { } while (0); // keeps the z load out of the block above
    posZ = g_WorldMapPlayerPositionZ;
    pSlot->unk50 = 0;
    pSlot->unk54 = 0;
    pSlot->unk58 = 0;
    pSlot->pos.z = posZ;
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
            pSlot->unk50 += 1;
            pSlot->unk54 += 1;
            pSlot->unk58 += 1;
            if (pSlot->unk50 >= WORLD_MAP_SHADE_MAX) {
                pSlot->unk58 = WORLD_MAP_SHADE_MAX;
                pSlot->unk54 = WORLD_MAP_SHADE_MAX;
                pSlot->unk50 = WORLD_MAP_SHADE_MAX;
                pSlot->state = 0;
            }
        }
    }
    WorldMapSetPrimColors(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                  pEntry->pModel->polyCount,
                  pSlot->unk50, pSlot->unk54, pSlot->unk58);
    return 1;
}
// Best: 87.03%. Every call, offset and relocation is right (the 8-word matrix
// copy from g_WorldMapIdentityMatrix, the three scratchpad words, ScaleMatrix with the
// 0x1F800000 scale vector, the matrix copy to +0x74, both WorldMapInitPolyFt4Prims
// calls). The only delta is the block of pSlot stores: gcc hoists the
// g_WorldMapPlayerPositionY/g_WorldMapPlayerPositionZ loads and the lui 0x1F80 to the top of the block and
// sinks the g_WorldMapPlayerPosition store below the three zero stores, while retail keeps
// statement order and reuses $v1 for all three loads. Same blocker as
// WorldMapInitGroupSlotAtPlayerPosition above; pointer local, zero-store order and x/y/z order were
// all no better (vec3 through a pointer local: 87.03, zeros first: 84.43).
s32 WorldMapInitScaledGroupSlot(s32 index) {
    u8 *pEntry = (u8 *)g_WorldMapGroups;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->state = 0;
    *(volatile s32 *)&pSlot->pos.x = g_WorldMapPlayerPosition.x;
    *(volatile s32 *)&pSlot->pos.y = g_WorldMapPlayerPositionY;
    pSlot->pos.z = g_WorldMapPlayerPositionZ;
    pSlot->unk50 = 0;
    pSlot->unk54 = 0;
    pSlot->unk58 = 0;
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
            pSlot->unk50 += 4;
            pSlot->unk54 += 2;
            pSlot->unk58 += 1;
            if (pSlot->unk50 >= WORLD_MAP_SHADE_MAX_STEP4) {
                pSlot->unk50 = WORLD_MAP_SHADE_MAX_STEP4;
                pSlot->state = 0;
            }
        }
    }
    WorldMapSetPrimColors(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                  pEntry->pModel->polyCount,
                  pSlot->unk50, pSlot->unk54, pSlot->unk58);
    pEntry++;
    WorldMapSetPrimColors(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                  pEntry->pModel->polyCount,
                  pSlot->unk50, pSlot->unk54, pSlot->unk58);
    return 1;
}
s32 WorldMapInitFadePrims(s32 index) {
    u8 **ppQuadBuffers = g_WorldMapFadeQuadBuffers;
    Quad *pSrc;
    Quad *pDst;
    Quad *pEnd;
    u16 *pFill;
    u16 value;
    u8 level;
    u8 code;
    u8 shade;
    WorldMapFadeQuad *pQuad;
    s32 i;

    ppQuadBuffers[0] = HeapAlloc(WORLD_MAP_FADE_ENTRY_COUNT * sizeof(WorldMapFadeQuad), 0);
    D_8009D15C = HeapAlloc(WORLD_MAP_FADE_ENTRY_COUNT * sizeof(WorldMapFadeQuad), 0);
    g_WorldMapFadeTable = HeapAlloc(WORLD_MAP_FADE_ENTRY_COUNT * sizeof(u16), 0);
    i = 0;
    level = 9;
    code = 0x2C;
    pQuad = (WorldMapFadeQuad *)ppQuadBuffers[0];
    shade = WORLD_MAP_SHADE_NEUTRAL;
    for (; i < WORLD_MAP_FADE_ENTRY_COUNT; i++) {
        pQuad->code = code;
        pQuad->unk3 = level;
        pQuad->r = shade;
        pQuad->g = shade;
        pQuad->b = shade;
        pQuad->code |= 1;
        pQuad->tpage = GetTPage(2, 0, 0x280, 0x100);
        pQuad++;
    }
    pSrc = (Quad *)g_WorldMapFadeQuadBuffers[0];
    pDst = (Quad *)D_8009D15C;
    pEnd = pSrc + 0x1E0;
    do {
        *pDst++ = *pSrc++;
    } while (pSrc != pEnd);
    pFill = g_WorldMapFadeTable;
    // u16 local, not a literal: retail materialises the 1 once before the loop
    value = 1;
    for (i = WORLD_MAP_FADE_ENTRY_COUNT - 1; i >= 0; i--) {
        *pFill++ = value;
    }
    return 1;
}
s32 WorldMapUpdateFadeQuads(s32 index) {
    WorldMapFadeQuad *pQuad = (WorldMapFadeQuad *)g_WorldMapFadeQuadBuffers[g_WorldMapPrimPacketIndex];
    u16 *pFade = g_WorldMapFadeTable;
    DR_MOVE *pMove;
    s32 delta;
    s32 i;
    RECT rect;

    for (i = 0; i < WORLD_MAP_FADE_ENTRY_COUNT; i++) {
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
s32 WorldMapResetSlotColorFade(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->state = 0;
    pSlot->unk50 = 1;
    return 1;
}

s32 WorldMapFillFadeTable(s32 index) {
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
        pFill = g_WorldMapFadeTable;
        for (i = WORLD_MAP_FADE_ENTRY_COUNT - 1; i >= 0; i--) {
            *pFill++ = pSlot->unk50;
        }
        start = rand() & 0x3F;
        pFill = g_WorldMapFadeTable + start;
        i = start;
        while (i < start + (rand() & 0x1F) + 1) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            i++;
            pFill++;
        }
        start = (rand() & 0x3F) + 0x40;
        pFill = g_WorldMapFadeTable + start;
        i = start;
        while (i < start + (rand() & 0x1F) + 1) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            i++;
            pFill++;
        }
        start = (rand() & 0x1F) + 0x80;
        pFill = g_WorldMapFadeTable + start;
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
        pFill = g_WorldMapFadeTable;
        pSlot->unk50 += 1;
        if (pSlot->unk50 > WORLD_MAP_FADE_LEVEL_MAX) {
            pSlot->unk50 = WORLD_MAP_FADE_LEVEL_MAX;
        }
        for (i = WORLD_MAP_FADE_ENTRY_COUNT - 1; i >= 0; i--) {
            *pFill++ = pSlot->unk50;
        }
        break;
    case 3:
        pFill = g_WorldMapFadeTable;
        pSlot->unk50 -= 1;
        if (pSlot->unk50 < WORLD_MAP_FADE_LEVEL_MIN) {
            pSlot->unk50 = WORLD_MAP_FADE_LEVEL_MIN;
        }
        for (i = WORLD_MAP_FADE_ENTRY_COUNT - 1; i >= 0; i--) {
            *pFill++ = pSlot->unk50;
        }
        break;
    case 4:
        pFill = g_WorldMapFadeTable;
        for (i = 0; i < WORLD_MAP_FADE_ENTRY_COUNT; i++) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            pFill++;
        }
        break;
    case 5:
        pFill = g_WorldMapFadeTable;
        // s16 local, not a literal: retail materialises the 2 once before the loop
        level = WORLD_MAP_FADE_LEVEL_MIN;
        for (i = WORLD_MAP_FADE_ENTRY_COUNT - 1; i >= 0; i--) {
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
    Vec3 *pPos;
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
    g_WorldMapDrawMode = 0x10;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapWrapPositionsCallback = (s32)WorldMapWrapTileVertexPositions;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    SoundFreeLoadedWdsAndAudioManager();
    pPos = &g_WorldMapPlayerPosition;
    pPos->x = 0x70A9000;
    g_WorldMapPlayerPositionY = 0xFFEB8000;
    g_WorldMapPlayerPositionZ = 0x42AA000;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    WorldMapQueueFileLoads();
    func_800736DC();
    WorldMapRelocateMapEntryOffsets();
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
    memcpy(g_SoundBankLoadBuffer, g_WorldMapSoundBankBuffer,
           ArchiveDecodeAlignedSize(g_WorldMapSoundBankFileIndex));
    g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
    SoundPlayAudioManager(g_SoundAudioManager, SPU_VOL_MAX, 0);
    WorldMapAddSlot(WorldMapModeInitFadeRect, func_800925A0);
    WorldMapAddSlot(WorldMapSetSlotScriptTable, WorldMapRunSlotScript);
    WorldMapAddSlot(func_800827EC, func_800828DC);
    pSpriteSetInit = WorldMapSetupSpriteSetPrims;
    pSpriteSetUpdate = WorldMapUpdateSpriteSetPrims;
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(WorldMapReturnSuccess, WorldMapWaitForQueueDrain);
    WorldMapAddSlot(WorldMapInitNop, WorldMapUpdateFrame);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocSemiTransPrimBuffers();
    WorldMapAllocSpritePrimBuffers();
    WorldMapInitRandomTimers();
}

s32 WorldMapExitToMap269(void) {
    u16 v;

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
    v = *(u16 *)&g_WorldMapViewRotationY;
    g_NextMapId = 0x269;
    g_NextMapFlags = 2;
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = v;
    return 1;
}

// The live body directly below this block matches 100% (index-then-symbol
// order): the pointer local is what misallocates here.
// Parked alternative: 51.67%. Instruction multiset is identical; the original computes the
// slot pointer (sll/addu) before forming the address of D_8009A758, gcc forms
// the address first. 46.11% for the slot-pointer-first order; declaring pData
// before pSlot puts the symbol address first and reaches 51.67%. Also tried:
// two separate statements, a s32 value temp, `g_WorldMapSlots + index`, and an
// explicit offset local.
/*
s32 WorldMapSetSlotScriptTable(s32 index) {
    u8 *pData = D_8009A758;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->unk50 = (s32)pData;
    return 1;
}
*/
s32 WorldMapSetSlotScriptTable(s32 index) {
    g_WorldMapSlots[index].unk50 = (u32)D_8009A758;
    return 1;
}
// Best: 96.08%, 240 bytes and 60 instructions = retail's own (0x800828DC is the next
// function, so the old "200 bytes" note was wrong). Ported from the misc8 twin
// func_8008390C's park: the position triples reuse one s32 local (retail reuses $v0), the
// camera height constant is a variable assigned right after the third position load, the
// state/command/unk5C stores are a do-block, and the two view-angle reads go through
// ((s16 *)&g_WorldMapCameraRot)[1]/[2] so store-to-load folding does not eat retail's
// lui/lh/sll (that spelling is a base+addend relocation, so diff_func can never print
// MATCH for this body; the linked bytes are identical).
// Residues: (1) the 0x500000 constant lives in $a0 here and in $a1 in retail (its lui and
// both its sw differ) - the same allocator tie misc8's func_8008390C is parked on at
// 96.15; (2) the angleZ `lh` lands between the two `<< 12` stores where retail has it
// after both.
// Tried: typed struct fields instead of the u8 *p casts (76.47 - the cast spelling is
// load-bearing), literals instead of the cameraHeight local (92.73), dropping the
// do-block (87.57), both `<< 12` stores ahead of the angleZ load (92.58), two declaration
// orders and a separate rotation local (identical), permuter 4 min -j2 (2056 iterations,
// base 95 best 95, NONE).
// Best: 96.25% (this round, up from 96.08), 240 bytes / 60 instructions = retail's exact.
// The find: the two view-angle reads (retail lh g_WorldMapViewRotationY / -Z) go through a
// 2-element array alias, extern s16 g_WorldMapViewRotation[] __asm__(g_WorldMapViewRotationY)
// declared beside the g_WorldMapCameraRotTable alias. Reading [0]/[1] is a zero/no-addend
// relocation on retail's own symbol instead of the ((s16 *)&g_WorldMapCameraRot)[1] addend
// form, and it keeps retail's whole register set (slot pointer $v1, angle in $a0). The
// label alias is what stops store-to-load folding, so the lui/lh/sll survives; spellings
// that block it another way lose the allocation: volatile s16 *pViewY store+read 87.98
// (cc1 emits lhu + sll 16/sra 4), volatile store + plain read 93.33, plain store + array
// read with the load written after both <<12 stores 93.17, u32 angleZ + v=angleZ 92.75.
// Residues: (a) the 0x500000 constant lands in $a0 here and in $a1 in retail (its lui and
// both its sw) - the allocator tie misc8's func_8008390C parks on too; (b) the Z lh is one
// slot early (between the two <<12 stores where retail has it after both).
// Kept: cameraHeight is declared with the 0x500000 initialiser (identical body, tidier),
// the state/command/unk5C do-block is load-bearing, permuter 4 min -j2 finds nothing.
// Round 458: 96.25 re-measured (240 bytes / 60 insns = retail's). Both residues are one
// allocation fact: the Z `lh` placed BEFORE the 0x3C store keeps $a0 for itself and the
// 0x500000 constant lands in $a0 too; moving the load after both <<12 stores is 93.17
// (Y and Z then share $v0) and reading Z early (right after the ViewZ store, so $a0 is
// live across the constant) puts the constant in $a1 exactly as retail but leaves the
// load where it was written - 89.90, 10 differing lines. So the constant's register is
// decided by whether $a0 is live at that point, and the only way to have both is a load
// the scheduler sinks, which sched2 does not do for this one. Park at 96.25.

// Best: 96.42%, 240 bytes / 60 insns = retail's exact size (round 471, up from 96.25). Only 8 differing lines, two residues:
// (a) the 0x500000 constant is in $a0 here and $a1 in retail (its lui and both its sw, 3 rows);
// (b) retail has sw v0,60(v1) (the 0x3C store) BEFORE the ViewRotationZ load's lui+lh, this body one slot after (5 rows).
// Round 471 find: the Z read must name retail's own symbol. A second asm-label alias extern s16 g_WorldMapViewRotationZTable[] __asm__("g_WorldMapViewRotationZ") beside g_WorldMapViewRotation[] gives lh a0,lo(g_WorldMapViewRotationZ)(a0) exactly as retail, where the old g_WorldMapViewRotation[1] spelling emitted ViewRotationY+2 (96.25).
// Round 471 measurements, all on this body: writing the Z read AFTER both <<12 stores is 93.33 / 48 lines and shows the cause - the whole allocation rotates (slot pointer to $a1, the constant to $v1, the Z angle to $v0), same with a barrier before the read; a barrier between the 0x54 store and the read gives lh a0,2(a1) off a reused ViewRotationY base, 86.17 / 22 lines; s32 vs u32 angleZ is byte-identical (96.42); the typed-struct spelling of all eight p+0x casts is 76.63 / 84 lines, so the u8* cast spelling really is load-bearing here.
// Residues (a)+(b) are one trade: round 458 measured that reading Z early (so $a0 is live across the constant) puts the constant in $a1 as retail but leaves the load at the read position, 89.90 / 10 lines, and sched2 will not sink it. (b) is stream order - the read's statement has to precede the 0x3C store to keep the 96.42 allocation - so the two cannot be had together. Presets screened (cdk 80.46, gcc-2.6.0 does not compile), permuter 4 min NONE on the earlier body.
// Round 476 re-measured this body live: 96.42%, 240 bytes / 60 insns = retail's exact, 8 differing
// lines. Three more spellings of retail's own store order (second angle load AFTER both unk54/unk3C
// stores), all measured, all 93.33% / 48 lines with the slot pointer rotating from $v1 to $a1:
// plain stores; a chained assignment (unk3C = unk54 = v << 12); a mirrored store (unk3C = unk54 read
// back, which cse forwards into two sw v0 exactly as retail). So the store wording is not the handle -
// the SECOND angle load's pseudo creation slot decides the whole local allocation, and writing it one
// statement earlier (between the two stores, i.e. not retail's own order) is what buys 96.42.
// Also measured worse this round: one reused s32 angle local for both angles with the load after both
// stores, 94.58 / 24 lines - the first lh moves to $a1 and the second chain to $a1/$v0.
// See tools/rounds/levers.md a-store-order-spelling-cannot-move-the-loads-allocno.
// Best: 96.42%, 240 bytes / 60 insns = retail's exact size, compiles (re-measured round 576).
// Round 576 closed the last open axis with the multiset check the lever recommends
// (objdiff-cli json, left vs right instruction counters on the same 61 rows): the ONLY
// multiset delta is the 0x500000 constant's register - retail 'lui a1,0x50 / sw a1,92(v1) /
// sw a1,g_WorldMapCameraHeight', ours the same three rows in $a0 - plus the one ROW position
// of the unk3C store (retail sw v0,60(v1) BEFORE the ViewRotationZ lui+lh, ours after, which
// is the same 8-line diff already recorded in round 471). Everything else, including all 60
// bytes and the whole register map, is retail's.
// Why the register cannot move: the two deltas are ONE fact. local-alloc reuses $a0 for the
// constant because the Z-angle pseudo's live range does not reach it; the only spelling that
// makes it reach (read Z before the CameraHeight store) puts the constant in $a1 exactly as
// retail but leaves the lh at its source position - 89.90, measured in round 458. sched2 will
// not sink that load, so the store position and the register are exclusive.
// Re-measured dead this round: cameraHeight declared without an initialiser and assigned as a
// statement right above the do-block (later RTL birth for the constant) = byte-identical 96.42,
// the lui is placed at 2844 either way. Lever lookup 'regalloc caller-saved tie constant'
// returns a-no-callee-saved-tie-has-no-dump: this function saves only ra, so the tie is between
// block-local caller-saved quantities and -dl/-dg have nothing to report; the misc13 sibling is
// parked on the same class at 98.21. Six earlier rounds, a 2056-iteration permuter run and the
// preset screen (cdk 80.46, gcc-2.6.0 does not compile) all stand. Park.
// Round 601 re-measured live: 96.42 / 240 bytes / 60 insns, 8 differing lines, the same two
// residues. New: a volatile store on the 0x3C field (meant to pin `sw v0,60(v1)` ahead of the
// ViewRotationZ lui+lh, i.e. residue (b)) compiles BYTE-IDENTICALLY to the plain store - sched2
// still sinks it past the load, so (b) is not reachable through volatility either.
// Round 645 re-measured live: 96.42%, 240 bytes / 60 insns = retail's exact, 8 differing lines, the same two residues.
// Two new measured shapes: a volatile store on the 0x5C constant store (to re-rank cameraHeight) is BYTE-IDENTICAL
// to the plain store, 96.42; and an empty do-block wrapping BOTH <<12 stores, which is the first spelling to put
// retail's store order right (sw v0,60(v1) before the ViewRotationZ lui+lh), measures 94.75 / 22 lines because it
// rotates all three constants the other way - the 0x500000 stays in $a0 while the Z angle drops to $v0 and
// li 0x78 to $a0 - and loses the sw a0,64(v1) delay slot (jr ra holds li v0,1 instead). Splitting that barrier
// into one per store is byte-identical to the single barrier. So the barrier buys residue (b) and pays residue (a)
// plus the slot: the two are still one allocation fact. Park.
// 
// Round 676 re-measured live: 96.42%, 240 bytes / 60 insns = retail's exact, 8 differing lines, same two residues
// (constant 0x500000 in a0 vs retail a1; the sw v0,60(v1) one slot late).
// Two new spellings this round, and the first that reaches retail's a1 register: (1) dropping the cameraHeight
// local and writing 0x500000 at both sites is WORSE, 93.07 / 8 lines, because the single definition site is what
// puts the lui up at the CameraTargetZ store; (2) moving the g_WorldMapCameraHeight store BELOW the Z-angle read
// (so the constant's live range covers that load) DOES hand the constant retail's a1 for both its stores, 89.98 /
// 10 lines - the store itself then stays at its source position, because sched2 will not hoist a store up past
// the slot-pointer stores. So the mechanism is confirmed from the store side as well as round 458's load side:
// a register is decided by live-range overlap alone, and overlap is reachable only by moving one of the two
// statements. Park.
// Round 690 re-measured live: 96.42% / 240 bytes / 60 insns = retail's exact, the same 8 rows, and
// measured the one barrier variant round 645 did not: an empty do { } while (0) wrapping the
// ViewRotationY load TOGETHER with both <<12 stores (so the block boundary sits before the Z read
// instead of between the stores). It does give retail's adjacent `sw v0,84 / sw v0,60`, but pays more
// than round 645's 94.75 - 91.42% / 240 bytes / 60 insns / 24 differing lines: the Z angle drops to
// $v0, the FadeLevel `li` takes $a0 and `jr ra` takes `li v0,1` where retail has `sw a0,64(v1)`. So the
// trade is confirmed from a third angle: retail's store order and retail's constant register are
// exclusive on this stream. Park.
// Round 727 redo: re-measured live 96.42 / 240 bytes / 60 insns = retail's exact, the same 8 rows (the 0x500000 constant's register + the one-slot
// unk3C store). Presets re-screened this round on this body: -O3 96.42, -G0 96.42, cdk and gcc-2.6.0 do not compile. The sibling misc8 func_8008390C
// (same head, parked 96.48 on the same two residues) has since measured the register contest from the -dg side and the 'load before the CameraHeight
// store' side; its note is the reference for why the $a1 hand-out is unreachable here - park.
// Round 748 re-measured live: 96.42 / 240 bytes / 60 insns = retail's exact, the same 8 rows, and the two shapes round 471 and 676 had measured reproduce to the digit
// (Z read after both <<12 stores 93.33 / 48 lines, whole map rotates; 0x500000 as two literals 93.07 / 8 lines), so those numbers are trustworthy. Untried axis this round was the local-alloc
// QTY ORDER: to hand the constant $a1 the Z-angle pseudo must be processed FIRST in block 0, and the only handle on that is its live length/refs, i.e. the early read - which is round 458's
// 89.90. The constant's own priority cannot be lowered (its refs are pinned by retail's two sw) and two named constants are CSE'd into one pseudo. Nine rounds + a 2056-iteration permuter
// run + the preset screen stand: park at 96.42.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc7", func_800827EC);
#else
s32 func_800827EC(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    s32 cameraHeight = 0x500000;
    s32 v;
    u32 angleZ;
    u8 *p = (u8 *)pSlot;

    *(s32 *)(p + 0x7C) = 0x1000;
    v = g_WorldMapPlayerPosition.x;
    g_WorldMapCameraTarget = v;
    g_WorldMapScrollTargetX = v;
    pSlot->pos.x = v;
    v = g_WorldMapPlayerPositionY;
    g_WorldMapCameraTargetY = v;
    g_WorldMapScrollTargetY = v;
    pSlot->pos.y = v;
    v = g_WorldMapPlayerPositionZ;
    g_WorldMapCameraTargetZ = v;
    g_WorldMapScrollTargetZ = v;
    pSlot->pos.z = v;
    v = -0x220;
    do {
        pSlot->state = 0;
        pSlot->command = 0;
        *(s32 *)(p + 0x5C) = cameraHeight;
    } while (0);
    g_WorldMapCameraRot = v;
    g_WorldMapViewRotationY = 0;
    g_WorldMapViewRotationZ = 0;
    *(s32 *)(p + 0x50) = -0x220000;
    *(s32 *)(p + 0x38) = -0x220000;
    v = g_WorldMapViewRotation[0];
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapCameraHeight = cameraHeight;
    *(s32 *)(p + 0x54) = v << 12;
    angleZ = g_WorldMapViewRotationZTable[0];
    *(s32 *)(p + 0x3C) = v << 12;
    g_WorldMapFadeLevel = 0x78;
    *(s32 *)(p + 0x58) = angleZ << 12;
    *(s32 *)(p + 0x40) = angleZ << 12;
    return 1;
}
#endif













// Best: 80.07% (round 459), 1676 bytes / 419 instructions against retail's 1672 / 418.
// Structure decoded: command-1 switch (12 cases, jtbl_8007041C) sets the camera and the
// slot's unk50/unk54/unk5C/unk58, then the state switch (jtbl_8007044C) eases those with
// WorldMapApproachValue, then the rotation/height helpers and the shake tail. Both tables
// land at retail's rodata offsets, so no table shift is owed.
// Round 459 closed round 445's open question with a cc1 PROBE (no build change): compiling
// this body's own build/src/world_map/main/misc7.c.i with the unit cc1 plus
// -fno-schedule-insns -fno-schedule-insns2 gives EXACTLY retail's statement order in the
// five big arms (sw unk50, sw unk38, lh ViewRotationY, load-delay nop, sll, sw unk54, sw
// unk3C, CameraHeight sw, lh ViewRotationZ, nop, sll, ...), so sched2 - not the C wording -
// hoists that lh above the stores. Two shapes then moved the SCHEDULED stream toward retail:
// (1) a `do { } while (0);` after each pair of unk50/unk38 stores, 75.62 -> 77.56 (1684 bytes);
// (2) the CameraHeight store written BETWEEN the unk58 and unk40 statements instead of before
//     unk58, 77.56 -> 80.07 (1676 bytes, one instruction off retail).
// Residual: (a) exactly one instruction - retail puts the CameraHeight lui+sw pair in the
// ViewRotationZ load delay slot, this build emits `nop` there and stores after the sll;
// (b) the s0/s1 role swap (retail pSlot=$s1, scroll pointer=$s0; here the reverse), which
// poisons every diff row and is unchanged by where the pointer is formed (three positions
// measured, see below).
// Measured worse this round: case-11 scroll target written as plain g_WorldMapScrollTargetX
// with no pointer local 72.21 / 1668 (cse rematerialises, no third saved register); a s32
// angle local shared by unk58/unk40 79.97 / 1676; a barrier between unk58 and the
// CameraHeight store 77.14 / 1728; a barrier after unk40 in cases 5/7/9 77.16 / 1744;
// -O1 54.04, -O3 75.62 on the round-430 body. Preset screen on THIS body: gcc-2.6.0 80.25,
// gcc-2.7.2-cdk rejects the unit's flags. 2.6.0 still breaks three functions already matched
// here (WorldMapInitSlotAtScrollPosition 95.00, WorldMapBeginSlotAnimFrame 95.26,
// WorldMapUpdateSlotColorFade 96.81), so the unit is not a 2.6.0 unit.
// Round 430/445 findings kept: forming pScrollTargetX once between the WorldMapBuildPathFrame call and
// the state switch gives retail's prologue/epilogue; forming it inside case 11 or at the top of
// the function loses the third saved register (72.21 / 74.10). Load-bearing spellings, do not
// simplify: the ViewRotationY/Z stores must be volatile (else gcc folds the later `<< 12` to an
// immediate, 383 instructions); the `do { } while (0);` after unk3C stops gcc cross-jumping the
// two rotation quadruples of all five arms; `s32 shake`, not s16; `s16 request = pSlot->command
// - 1; switch (request)` is this unit's lhu/addiu/sll/sra idiom. Permuter (4 min, on the older
// body): NONE.
// Round 553 redo: re-measured 80.07% / 1676 bytes / 419 insns against retail's 1672 / 418 - the
// note above is accurate, not stale. The s0/s1 mirror is an ALLOCATOR LOCK-IN, read off cc1's
// own -dg/-dl for this body: ';; 6 regs to allocate: 73 245 281 266 78 77' with dispositions
// 73 in 16 (s0) / 78 in 17 (s1) / 77 in 18 (s2), i.e. 73 = pSlot is the TOP allocno (used 117
// times across 346 insns - it references every emitted '(s1)' operand, so any body emitting
// these 418 instructions ranks it first) and it therefore takes s0. Retail has pSlot in s1 with
// pScrollTargetX (s0) handed out AFTER it, so an allocno that does not survive to the final code
// had to occupy s0 in a block where pSlot is live: a local-alloc lock-in, not something this
// instruction stream pins. Every other g_WorldMapSlots user in the overlay takes s0, so this
// function is the overlay's exception. Measured dead this round, each preserving the instruction
// stream: pScrollTargetX declared before pSlot 80.07 / 1676 (identical); do { } while (0) after
// the pScrollTargetX assignment 79.63 / 1680 / 420 insns; -fno-schedule-insns2 (whole unit, cc1
// plus maspsx by hand) 426 instructions and a different prologue save order, so the round-459
// 'exact statement order when unscheduled' reading is NOT a usable preset - do not re-measure it.
// What is left after mapping s0<->s1: sched2's constant hoists in cases 5/7/9/10 and the
// CameraHeight store retail puts in the ViewRotationZ lh delay slot.
// Round 623 redo: re-measured live, 80.07% / 1676 bytes / 419 insns (retail 1672 / 418); this body is still the best known and the note above is accurate.
// NEW this round, the mechanism behind the s0/s1 mirror is located: retail's $s0 is a local_alloc pseudo whose three uses (lw / sw / move into a0) sit in case 11's block across two jals, i.e. retail's source formed the scroll-target pointer INSIDE case 11 and local_alloc took $s0 for it, which then forces pSlot to $s1 and the 0x1F800000 constant to $s2. Assigning pScrollTargetX inside case 11 measures 76.56% / 1680 bytes / 420 insns both at the arm head and immediately before its first use, and the generated .s shows why: gcc rematerialises all three uses (lw $4,sym, sw $2,sym, la $4,sym) instead of holding a saved register, so local_alloc never takes $s0 and pSlot keeps it. A C pointer local assigned from &global is rematerialisable to this cc1; retail's $s0 must come from a pseudo it could not rematerialise. So the s0/s1 swap is not reachable by moving the assignment, and every other residual (which block each per-arm constant is materialised in, which register holds it) follows from the mirrored pseudo numbers.
// Preset screen this round: cdk 76.32, gcc-2.6.0 80.25, -O3 fails to compile - the unit preset is right.
// The 4-byte size gap is one instruction: retail's sched2 fills the case 5/7/9 ViewRotationY load delay slot with the Z constant's lui (mine emits nop there and materialises that constant at the arm end), so the size gap and the sched residue are the same fact.
// Round 634: the round-623 conclusion is WRONG in one word - what cc1 folded was the SCALAR alias, not
// the block scope. `s32 *p = &g_WorldMapScrollTargetX;` folds; an ARRAY-typed alias of the same object
// does not: `extern s32 g_WorldMapScrollTargetWords[] __asm__("g_WorldMapScrollTargetX");` with
// `case 11: { s32 *pScrollTargetX = g_WorldMapScrollTargetWords; ... }` (block-scoped, so local_alloc
// takes it before global_alloc) reproduces retail's whole callee-saved map - $s1 pSlot, $s0 the
// scroll-target address, $s2 the 0x1F800000 base - and 81.29% / 1680 bytes / 420 insns (retail 1672 /
// 418) with the differing lines down from 422 to 259. cc1_probe on this unit: scalar alias -> `$a0`
// (folded, no saved register), array alias and `&g_Triple.x` -> `la $16` ($s0).
// WHAT IS LEFT (one residual, five copies): the rotation arms (5/7/9/10, plus 1's camera block)
// materialise their 3-4 constants at the arm END where retail hoists them to the arm HEAD - retail keeps
// ScrollTargetX's constant in $a1 and CameraHeight's in $a0 live across the whole rotation block and
// materialises the Z constant's `lui` in the ViewRotationY load delay slot (that lui is the missing
// instruction). Measured and REJECTED this round: moving the scroll-target/pos store group to the head
// of cases 5/7/9/10 gives 75.27% / 1556 bytes / 389 insns - gcc cross-jumps the arms and 29
// instructions vanish, so the site of the store group is not the knob on its own.
// Best: 83.15%, 1604 bytes / 401 instructions against retail's 1672 / 418 - a NEW best this round (up from 81.29 / 1680 / 420).
// The find: the twenty empty do-while barriers that the old body carried inside the rotation arms (four per arm, cases 1/5/7/9/10) were REMOVED. They split each arm into several basic blocks, and jump.c then cross-jumped the arms' store groups into one shared tail reached by cases 5, 7, 9 AND 10 (its region even held the angle stores and the CameraHeight store), which is more merging than retail has. Without them the boundaries come out as retail's own: cases 7 and 10 share exactly one tail (retail .L80082C40) and the per-arm X/Y/pos store groups stay inline.
// Measured this round on this body (all 1604 bytes / 401 insns, i.e. no structural change): one reused s32 angle local for both angle stores 83.12; the CameraHeight store moved above the unk58 store (retail's own scheduled order, kept) 83.15.
// Residual (17 instructions SHORT, one cause): retail keeps THREE separate copies of the angle-store region - cases 1, 5 and 9 each end with their own lui/lh/sll/sw pair set - while this body still shares one 8-instruction tail among cases 1, 5 and 9, so those three arms lose two of their three copies. Retail's arm 1 also has a nop in the g_WorldMapViewRotationY load delay slot where arms 5/9 fill it with the Z constant's lui, i.e. retail reuses ONE register for both angles per arm.
// Still true from earlier rounds: the s16 request = command - 1 idiom, s32 shake, and the volatile ViewRotationY/Z stores are load-bearing; the array alias g_WorldMapScrollTargetWords is what keeps the scroll pointer in $s0 (round 634).
// Round 643: the 3-way merge IS breakable - ONE `do { } while (0);` per arm, placed between the
// Y-angle store pair and the CameraHeight/Z-angle group, in cases 1 and 9 only, splits it into retail's
// three separate copies (case 1 inline, case 5 -> its own tail, case 9 -> its own tail, cases 7/10 still
// sharing one exactly like retail's .L80082C40). That body measures 82.29% / 1648 bytes / 412 insns
// against retail's 1672 / 418, i.e. only 6 instructions short instead of 17, but 315 differing lines
// (vs 312) because the per-arm tails then land in worse registers and order. So structure and score
// trade against each other on this function; the 83.15 body above is kept as the best, and the next
// round should start from the two-barrier body and attack the per-arm tails' constant placement
// (retail hoists each arm's X constant to the arm head and puts the Z constant's lui in the
// ViewRotationY load delay slot) rather than the merge count, which is now retail's.
// Round 662 re-measured live: 83.15% / 1604 bytes / 401 insns against retail's 1672 / 418, the same
// two residuals. Two new measured shapes, both dead: (1) hoisting each arm's constants into
// source locals declared at the arm head (`s32 posX = 0x1379000; s32 height = 0x320000;` in
// cases 1/5/7/9/10, used for the double store and for unk5C+CameraHeight) is BYTE-IDENTICAL to
// the literal spelling - sched2 already materialises those lui/ori at the arm head, so the
// register each constant gets is allocation-side, not source-side; (2) round 643's two-barrier
// body reproduced exactly (82.29 / 1648 / 412, 315 lines) and adding those locals on top of it is
// WORSE (82.00 / 1644 / 411): retail's block count alone does not buy the register map back.
// Park, best stays the 83.15 body.
// Round 677 re-measured live: 83.15% / 1604 bytes / 401 insns against retail's 1672 / 418, 312
// differing lines - the note below is accurate, this is still the best-scoring body.
// NEW THIS ROUND, and the first body whose BLOCK STRUCTURE is retail's: a do-while barrier after
// the unk3C store in cases 1, 5 AND 9 (round 643 used 1 and 9 only) leaves FOUR separate copies of
// the angle-store region - case 1 inline, case 5 own tail, case 9 own tail, cases 7/10 sharing one,
// exactly retail's .L80082C40 - and measures 82.50% / 1664 bytes / 416 insns against retail's
// 1672 / 418, i.e. only TWO instructions short instead of 17, with 313 differing lines. So the copy
// count is reachable and the remaining gap there is per-arm register allocation plus one merge: case
// 1 sinks its own command/state/unk5C stores below the ViewRotationY lh (retail has all three at the
// arm top) and every rotation arm jumps to a shared command/state tail that in retail is cases
// 2/4/6/8/11 only. A NEXT LANE SHOULD UN-PARK THE THREE-BARRIER BODY, not this one, if it attacks
// the arm tails - this body scores higher only because objdiff's fuzzy percentage is not monotone in
// structure (82.50 with retail's block count against 83.15 with one shared tail).
// Also measured dead this round on the three-barrier body: a fourth barrier after case 1's unk5C
// store, 82.28% / 1664 / 416 - it costs the same delta twice.
// The existing explanation of this 83.15 body follows.
//
// Round 691 re-measured live: 83.15% / 1604 bytes / 401 insns (retail 1672 / 418), 312 differing
// lines - the best body, no barriers.
// Re-ran round 677's lead (one do-while after the unk3C store in cases 1, 5 AND 9): reproduced
// exactly, 82.50% / 1664 bytes / 416 insns, 313 lines - retail's arm-copy count, two instructions
// short. Attacking its arm tails (the point of the lead) measured dead: a further barrier after the
// CameraHeight store in cases 5 and 9 is 80.82% / 1632 / 408, i.e. that one splits the block that
// held the slot's 0x58/0x40 pair and merges MORE (the pair already lands in a shared tail with the
// angle's sll in the j delay slot, while retail keeps that pair inline and instead shares the
// SCROLL-TARGET Z pair across 5/9/7/10 - the two shares are mirror images, so the difference is
// which pair jump.c found a matching block for, not a statement). Nothing beat 83.15; park stays.
// Round 700 (lane): re-measured live 83.15% / 1604 bytes / 401 insns (retail 1672 / 418). -O3 is byte-identical
// (83.15), so the remaining delta is not a scheduling-level question. NEW FACT for the next lane: in this 401 body the
// command/state pair merge is ALREADY retail's exact set - cases 2/4/6/8/11 share one `sh command/sh state` block and
// cases 0/1/3/5/7/9/10 write their pair inline, exactly like retail - so round 677's "every rotation arm jumps to a
// shared command/state tail" applies only to the 416-insn barrier body and is not worth chasing here. The ONE wrong
// merge left is the rotation ANGLE tail: gcc shares a single 6-insn `sll/sll/sw 84/sw 60/sw 88/sw 64` block across cases
// 1, 5 and 9, while retail has three inline copies (each differing only in the scroll-target Z constant - `lui v1,0x4b2`
// / `0x6d8` / `0x1dd` - interleaved between the ViewRotationZ lh and its sll); cases 7->10 are already retail's merge
// (survivor is the last-emitted copy, i.e. case 10's). Closing those 3 copies is the whole 17-insn gap and would give
// retail's 418 insns / 1672 bytes.
// Round 720: NEW LEVER - the arm-head store group of the five rotation arms (cases 1/5/7/9/10: command/state/unk5C, plus case 5's shakeAmount) is written through volatile casts, and that is what pins it to the arm top in source order. sched2 had sunk that group below the camera stores (and case 1's below the ViewRotationY lh), which misaligned every arm-head diff row. 83.15 -> 88.88 percent / 1616 bytes / 404 insns (retail 1672 / 418), differing lines 312 -> 299. Kept as best percent.
// Barrier variants measured on top of the volatile heads, all rejected on percent but informative: a do-while after the volatile Z-rotation store pins retail's Z-store-above-unk50/38 position (84.87 / 1624 / 406); adding one after the unk3C store in cases 1, 5 AND 9 gives 83.95 / 1680 / 420 insns and 273 differing lines, the best STRUCTURE seen (2 instructions over retail, case 1's whole angle block within one delay slot and the store positions) - percentage and structure still trade on this function. Volatile READS of the two angle globals (to pin the unk50/unk38 pair above the lh) is dead: 77.96 / 1796 / 449.
// Remaining residual on this body: case 1's angle block - retail keeps the unk50/unk38 pair above the ViewRotationY lh, the CameraHeight store in the Z lh delay slot and the nop in the Y lh slot; this build hoists the pair below the lh, CameraHeight above the Z lh and the nop into the Z slot - and the angle tail is still ONE shared copy where retail owes three (cases 1/5/9).
// Best: 89.43%, 1640 bytes / 410 insns against retail's 1672 / 418 (round 741; up from
// 88.88 / 1616 / 404). NEW: ONE do-while barrier in case 1 only, placed after its unk3C
// store, splits that arm's angle tail off the shared one and buys the 6 insns and +0.55.
// Barriers in cases 1+5 (86.89 / 1656 / 414) and 1+9 (88.24 / 1656 / 414) are WORSE, and
// 1+5+9 is 83.95 (round 720), so objdiff's percent prefers exactly one split even though
// retail has three copies.
// Also measured dead this round: a volatile store cast on case 1's LAST angle store
// (*(volatile s32 *)&pSlot->unk40) is BYTE-IDENTICAL to the plain store (88.88 / 1616 /
// 404), i.e. a volatile MEM does not make that copy rtx-distinct for jump.c, so the
// round-570 'give one copy a pointer local' handle has no equivalent here (all five arms
// store through the same pSlot, which coalesces).
// Residual: the angle tail (sll Y / sll Z / sw 54 / sw 3C / sw 58 / sw 40) is still ONE
// copy shared by cases 1/5/9 where retail keeps three inline copies; cases 7/10's share
// already is retail's .L80082C40. Earlier rounds' measurements stand (see above).
// Round 749 re-measured live: 89.43% / 1640 bytes / 410 insns vs retail 1672 / 418, compiles.
// New fact for the next lane - the residual is NOT spread evenly: of the 177 differing diff rows,
// 144 are inside the FIRST switch (11 arms, ~13 rows each) and only 30 are in the second (state)
// switch, 3 at the tail. So the second switch is essentially done and the first switch's per-arm
// scheduled slots are the whole gap. Case 0/1 example: retail keeps 'sh zero,ViewRotationZ' and
// 'sh <const>,ViewRotationY' adjacent at the arm top and the CameraHeight lui/sw in the ViewRotationZ
// lh delay slot; this build sinks the Z store below the ViewRotationY lh/sll/sw pair and the
// CameraHeight pair below the Z lh, and it hoists case 1's shared 'lui 0x3e' into case 0's j delay slot.
// Prior measurements (all still standing): do-while barrier in case 1 only = this body (89.43);
// barrier in 1+5 86.89 / 414, 1+9 88.24 / 414, 1+5+9 83.95 / 420 (best STRUCTURE, worst percent);
// volatile store cast on case 1's last angle store = byte-identical; all five pArg/0xFFF80000-local
// shapes identical; permuter 1887 iters NONE; presets cdk 87.51 / 2.6.0 87.15 / -O3 identical.
// Best: 89.52%, 1644 bytes / 411 insns against retail's 1672 / 418, 306 differing lines (up
// from 89.43 / 1640 / 410). NEW this round: a case-1-only `s16 angleZ` local read from
// g_WorldMapViewRotationZ between the Y-angle pair and the two Z `<< 12` stores, with the
// CameraHeight store placed between that load and its two uses - it materialises retail's
// CameraHeight-in-the-Z-load-delay-slot shape and buys one instruction. Measured worse with the
// same idiom repeated: case 5+9 as well 86.45 / 1664 / 416 / 327 lines (2 insns SHORT of retail,
// the closest STRUCTURE so far but the worst percent), 1+5+9 83.75 / 1628 / 407, all five arms
// 83.19 / 1652 / 413. Case 1's angleZ WITHOUT the do-while barrier is 88.22 / 1624 / 406 with the
// fewest differing lines ever seen here (299) - percentage and line count still disagree.
// Residual unchanged: the Z-angle tail is ONE shared copy across cases 5/9 where retail keeps two
// inline copies, and each arm's constants land in the wrong block slot. All earlier measurements
// (barrier sets 1 / 1+5 / 1+9 / 1+5+9, volatile head stores, array-alias scroll pointer, presets
// cdk 87.51 / 2.6.0 87.15 / -O3 identical, permuter NONE) stand - this function has been worked
// for many rounds and is parked at 89.52 percent.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc7", func_800828DC);
#else
s32 func_800828DC(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    u8 *pScratch = (u8 *)0x1F800000;
    s16 request;
    s16 angleZ;
    s32 shake;

    request = pSlot->command - 1;
    switch (request) {
    case 0:
        pSlot->command = 0;
        pSlot->state = 1;
        pSlot->unk50 = pSlot->unk38;
        pSlot->unk54 = pSlot->unk3C;
        pSlot->unk58 = pSlot->unk40;
        break;
    case 1:
        *(volatile s16 *)&pSlot->command = 0;
        *(volatile s16 *)&pSlot->state = 0;
        *(volatile s32 *)&pSlot->unk5C = 0x3E0000;
        g_WorldMapCameraRot = -0x20;
        *(volatile s16 *)&g_WorldMapViewRotationY = 0xD70;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pSlot->unk50 = 0xFFFE0000;
        pSlot->unk38 = 0xFFFE0000;
        pSlot->unk54 = g_WorldMapViewRotationY << 12;
        pSlot->unk3C = g_WorldMapViewRotationY << 12;
        do { } while (0); // splits case 1's angle tail off the shared one
        angleZ = g_WorldMapViewRotationZ;
        g_WorldMapCameraHeight = 0x3E0000;
        pSlot->unk58 = angleZ << 12;
        pSlot->unk40 = angleZ << 12;
        break;
    case 2:
        pSlot->command = 0;
        pSlot->state = 2;
        break;
    case 3:
        pSlot->command = 0;
        pSlot->state = 3;
        g_WorldMapScrollTargetX = 0x07499000;
        g_WorldMapScrollTargetY = 0xFFE74000;
        g_WorldMapScrollTargetZ = 0x0408A000;
        break;
    case 4:
        pSlot->command = 0;
        pSlot->state = 4;
        break;
    case 5:
        *(volatile s16 *)&pSlot->state = 5;
        *(volatile s32 *)&pSlot->shakeAmount = 0x1000;
        *(volatile s16 *)&pSlot->command = 0;
        *(volatile s32 *)&pSlot->unk5C = 0x320000;
        g_WorldMapCameraRot = 0x40;
        *(volatile s16 *)&g_WorldMapViewRotationY = 0xD40;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pSlot->unk50 = 0x40000;
        pSlot->unk38 = 0x40000;
        pSlot->unk54 = g_WorldMapViewRotationY << 12;
        pSlot->unk3C = g_WorldMapViewRotationY << 12;
        g_WorldMapCameraHeight = 0x320000;
        pSlot->unk58 = g_WorldMapViewRotationZ << 12;
        pSlot->unk40 = g_WorldMapViewRotationZ << 12;
        g_WorldMapScrollTargetX = 0x01379000;
        pSlot->pos.x = 0x01379000;
        g_WorldMapScrollTargetY = 0xFFEE0000;
        pSlot->pos.y = 0xFFEE0000;
        g_WorldMapScrollTargetZ = 0x04B2A000;
        pSlot->pos.z = 0x04B2A000;
        break;
    case 6:
        pSlot->command = 0;
        pSlot->state = 6;
        break;
    case 7:
        *(volatile s16 *)&pSlot->state = 7;
        *(volatile s16 *)&pSlot->command = 0;
        *(volatile s32 *)&pSlot->unk5C = 0x100000;
        g_WorldMapCameraRot = -0x90;
        *(volatile s16 *)&g_WorldMapViewRotationY = -0x510;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pSlot->unk50 = 0xFFF70000;
        pSlot->unk38 = 0xFFF70000;
        pSlot->unk54 = g_WorldMapViewRotationY << 12;
        pSlot->unk3C = g_WorldMapViewRotationY << 12;
        g_WorldMapCameraHeight = 0x100000;
        pSlot->unk58 = g_WorldMapViewRotationZ << 12;
        pSlot->unk40 = g_WorldMapViewRotationZ << 12;
        g_WorldMapScrollTargetX = 0x07529000;
        pSlot->pos.x = 0x07529000;
        g_WorldMapScrollTargetY = 0xFFE74000;
        pSlot->pos.y = 0xFFE74000;
        g_WorldMapScrollTargetZ = 0x02A3A000;
        pSlot->pos.z = 0x02A3A000;
        break;
    case 8:
        pSlot->command = 0;
        pSlot->state = 8;
        break;
    case 9:
        *(volatile s16 *)&pSlot->state = 9;
        *(volatile s16 *)&pSlot->command = 0;
        *(volatile s32 *)&pSlot->unk5C = 0x320000;
        g_WorldMapCameraRot = -0x160;
        *(volatile s16 *)&g_WorldMapViewRotationY = 0xDE0;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pSlot->unk50 = 0xFFEA0000;
        pSlot->unk38 = 0xFFEA0000;
        pSlot->unk54 = g_WorldMapViewRotationY << 12;
        pSlot->unk3C = g_WorldMapViewRotationY << 12;
        g_WorldMapCameraHeight = 0x320000;
        pSlot->unk58 = g_WorldMapViewRotationZ << 12;
        pSlot->unk40 = g_WorldMapViewRotationZ << 12;
        g_WorldMapScrollTargetX = 0x02659000;
        pSlot->pos.x = 0x02659000;
        g_WorldMapScrollTargetY = 0xFFEF0000;
        pSlot->pos.y = 0xFFEF0000;
        g_WorldMapScrollTargetZ = 0x06D8A000;
        pSlot->pos.z = 0x06D8A000;
        break;
    case 10:
        *(volatile s16 *)&pSlot->state = 10;
        *(volatile s16 *)&pSlot->command = 0;
        *(volatile s32 *)&pSlot->unk5C = 0x290000;
        g_WorldMapCameraRot = -0x1A0;
        *(volatile s16 *)&g_WorldMapViewRotationY = 0x160;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pSlot->unk50 = 0xFFE60000;
        pSlot->unk38 = 0xFFE60000;
        pSlot->unk54 = g_WorldMapViewRotationY << 12;
        pSlot->unk3C = g_WorldMapViewRotationY << 12;
        g_WorldMapCameraHeight = 0x290000;
        pSlot->unk58 = g_WorldMapViewRotationZ << 12;
        pSlot->unk40 = g_WorldMapViewRotationZ << 12;
        g_WorldMapScrollTargetX = 0x04BA9000;
        pSlot->pos.x = 0x04BA9000;
        g_WorldMapScrollTargetY = 0xFFD78000;
        pSlot->pos.y = 0xFFD78000;
        g_WorldMapScrollTargetZ = 0x01DDA000;
        pSlot->pos.z = 0x01DDA000;
        break;
    case 11:
        pSlot->command = 0;
        pSlot->state = 11;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      (u16 *)&g_WorldMapCameraRot);
    }
    switch (pSlot->state) {
    case 1:
        pSlot->unk50 = WorldMapApproachValue(pSlot->unk50, 0xFFFE0000, 0x5D17);
        pSlot->unk54 = WorldMapApproachValue(pSlot->unk54, 0x580000, 0x10000);
        break;
    case 2:
        pSlot->unk50 = WorldMapApproachValue(pSlot->unk50, 0xFFE10000, 0xFFFF0000);
        pSlot->unk54 = WorldMapApproachValue(pSlot->unk54, 0x01290000, 0x10000);
        pSlot->unk5C = WorldMapApproachValue(pSlot->unk5C, 0x490000, 0x10000);
        break;
    case 3:
        pSlot->unk50 = WorldMapApproachValue(pSlot->unk50, 0xFFFF0000, 0x10000);
        pSlot->unk54 = WorldMapApproachValue(pSlot->unk54, 0x01290000, 0x10000);
        pSlot->unk5C = WorldMapApproachValue(pSlot->unk5C, 0x2B0000, 0xFFFF0000);
        break;
    case 4:
        pSlot->shakeAmount = pSlot->shakeAmount + 0x200;
        if (pSlot->shakeAmount > 0x8000) {
            pSlot->shakeAmount = 0x8000;
            pSlot->state = 0;
        }
        break;
    case 6:
        pSlot->unk54 = WorldMapApproachValue(pSlot->unk54, 0xF40000, 0x4000);
        break;
    case 8:
        pSlot->unk50 = WorldMapApproachValue(pSlot->unk50, 0x50000, 0x2000);
        pSlot->unk54 = WorldMapApproachValue(pSlot->unk54, 0x10000, 0x8000);
        break;
    case 11: {
        s32 *pScrollTargetX = g_WorldMapScrollTargetWords;

        pSlot->unk50 = WorldMapApproachValue(pSlot->unk50, 0xFFF80000, 0x2400);
        pSlot->unk54 = WorldMapApproachValue(pSlot->unk54, 0x2C0000, 0x2C00);
        pSlot->unk5C = WorldMapApproachValue(pSlot->unk5C, 0x100000, -0x3200);
        *pScrollTargetX = WorldMapApproachValue(*pScrollTargetX, 0x04CD9000, 0x2600);
        g_WorldMapScrollTargetY = WorldMapApproachValue(g_WorldMapScrollTargetY, 0xFFEA4000, 0x2580);
        g_WorldMapScrollTargetZ = WorldMapApproachValue(g_WorldMapScrollTargetZ, 0x01C8A000, -0x2A00);
        WorldMapWrapPosition(pScrollTargetX);
        break;
    }
    case 0:
    default:
        break;
    }
    WorldMapApproachViewRotation(pSlot, (s32 *)pScratch);
    WorldMapApproachHeight(pSlot, (s32 *)pScratch);
    WorldMapApproachScrollTarget(pSlot, (s32 *)pScratch);
    shake = rand() % (pSlot->shakeAmount >> 12) - (pSlot->shakeAmount >> 13);
    *(s16 *)(pScratch + 0xA2) = shake;
    D_8009BD42[0] = D_8009BD42[0] + shake;
    D_8009BD4A = D_8009BD4A + *(volatile u16 *)(pScratch + 0xA2);
    return 1;
}
#endif
























