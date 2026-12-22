#include "common.h"
#include "main/game.h"
#include "system/memory.h"
#include "psyq/libgte.h"
#include "psyq/libcd.h"
#include "psyq/libgpu.h"

#define WORLD_MAP_TILE_PRIM_BUFFER_SIZE 0x10000
#define WORLD_MAP_TILE_PRIM_STRIDE 0x20
#define WORLD_MAP_TILE_PRIM_COUNT (WORLD_MAP_TILE_PRIM_BUFFER_SIZE / WORLD_MAP_TILE_PRIM_STRIDE)

// g_WorldMapSlots: WorldMapAllocSlotPool allocates this many Misc15Slot entries and
// every walk of the pool in this file stops here.
#define WORLD_MAP_SLOT_POOL_COUNT 64

// CD read path. Same define as include/system/archive.h, whose header this unit does
// not include; duplicated so the name is used, not the literal.
#define CD_SECTOR_SIZE 0x800
// A chunk starting this many sectors past the expected one is fetched with a fresh
// Setloc instead of being read through.
#define WORLD_MAP_CD_SEEK_GAP 19

// A tile cell's file size; g_WorldMapTileCellPointers is indexed by tile id, so it
// holds WORLD_MAP_TILE_CELL_COUNT entries.
#define WORLD_MAP_TILE_SECTOR_SIZE 0x710 // same define as world_map/main/misc16.c, no shared header
#define WORLD_MAP_TILE_CELL_COUNT 0x100

// g_WorldMapGridTileIds is a WORLD_MAP_GRID_WIDTH square grid.
#define WORLD_MAP_GRID_WIDTH 9

// The states the enter/update handlers of misc4.c and misc10.c hand back as the slot's next
// state (same defines as those files): state 0 runs the enter handler once, 1 runs the update
// handler every frame, 2 counts stateTimer down and falls back to 1 (WorldMapSetSlotWaitFrames
// arms it), 3 does nothing further.
#define WORLD_MAP_SLOT_STATE_ENTER 0
#define WORLD_MAP_SLOT_STATE_UPDATE 1
#define WORLD_MAP_SLOT_STATE_WAIT 2
#define WORLD_MAP_SLOT_STATE_IDLE 3

// The CD request queues hold sixteen entries; the queue head indexes them and wraps at the end.
#define WORLD_MAP_LOAD_QUEUE_MASK 0xF

// The grid scroll words keep the position masked to this, the 23 bits below the 0x800000
// coordinate wrap misc16.c defines.
#define WORLD_MAP_COORD_MASK 0x7FFFFF

// WorldMapLoadClutAndTpageIds scales the clut block it pulls out of VRAM into an image of
// WORLD_MAP_CLUT_COUNT rows, a row per clut; each func_800931D8 call takes half of the rows.
#define WORLD_MAP_CLUT_COUNT 64
#define WORLD_MAP_CLUT_BLOCK_SIZE 0x400
#define WORLD_MAP_CLUT_IMAGE_SIZE 0x8000
#define WORLD_MAP_CLUT_TRANSFER_ROW_COUNT (WORLD_MAP_CLUT_COUNT / 2)

typedef struct {
    /* 0x00 */ s16 state;
    /* 0x02 */ s16 stateTimer;
    /* 0x04 */ s16 command;
    /* 0x06 */ u8 unk6[0x12];
    /* 0x18 */ s32 (*pEnterHandler)(s32); // called once in state 0; its return is the next state
    /* 0x1C */ s32 (*pUpdateHandler)(s32); // called every frame in state 1; NULL while the slot is free
    /* 0x20 */ u16 handlerState; // the state machine of the pEnter/pUpdate handler pair; the map modes declare these two words as their own state/stateTimer
    /* 0x22 */ u16 handlerStateTimer;
    /* 0x24 */ u8 unk24[0x28];
    /* 0x4C */ s32 pSprite;
    /* 0x50 */ u8 unk50[0x30];
} Misc15Slot; // Size: 0x80

typedef struct {
    /* 0x0 */ s32 sector;
    /* 0x4 */ u32 size;
    /* 0x8 */ u8 *dest;
    /* 0xC */ u8 payload[0x18]; // CD read destination, streamed by WorldMapCdReadyCallback
} Misc15CdRequest; // Size: 0x24

// One entry of a request's payload: the cursor walks these 0xC bytes at a time
// until it reaches the entry whose sector is 0.
typedef struct {
    /* 0x0 */ s32 sector;
    /* 0x4 */ u32 size;
    /* 0x8 */ u8 *dest;
} Misc15CdChunk; // Size: 0xC

typedef struct {
    /* 0x0 */ u32 unk0[4];
} Misc15Block16; // Size: 0x10

// g_WorldMapPathFrame: the path position, the point the camera looks at (only
// targetY is ever written, targetX/targetZ stay 0) and the frame's up axis.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 pad6;
    /* 0x8 */ s16 targetX;
    /* 0xA */ s16 targetY;
    /* 0xC */ s16 targetZ;
    /* 0xE */ s16 padE;
    /* 0x10 */ VECTOR upAxis; // (0,-0x1000,0) rotated by the frame's pitch/roll
} Misc15Frame; // Size: 0x20


extern Misc15Slot *g_WorldMapSlots;
extern void *g_WorldMapTileCellPointers[];
extern MATRIX g_WorldMapIdentityMatrix;
extern MATRIX g_WorldMapGridMatrix;
extern u32 D_8009C580[];
extern s32 g_WorldMapGridAngle;
extern s32 g_WorldMapGridShadePhase;
extern u8 *g_WorldMapTilePrimBuffer;
extern u8 *g_WorldMapTilePrimBufferCopy;
extern s32 g_WorldMapLoadQueueHead;
extern s32 g_WorldMapCdReadRetryTimer;
extern s32 g_WorldMapCdReadState;
extern Misc15CdRequest *g_WorldMapCdRequestQueue[16];
extern void *g_WorldMapFileLoadRequestQueue[16];
extern void WorldMapBuildTileIdGrid(s32);
extern void WorldMapSubmitGridImageLoads(void);

extern void WorldMapClearSlotPool(void);
extern CdlLOC g_WorldMapCdReadLocation;
extern u8 *g_WorldMapCdRequestCursor;
extern s32 g_WorldMapCdExpectedSector;
extern s32 g_WorldMapCdCurrentSector;
extern s32 g_WorldMapCdReadSectorsLeft;
extern s32 g_WorldMapCdReadBytesLeft;
extern u8 *g_WorldMapCdReadDest;
extern s32 D_8009BE48;
extern s32 D_8009CCB0;
extern s32 g_WorldMapCdReadErrorCount;
extern s32 g_WorldMapCdRetryCount;
extern void WorldMapCdReadCallback(s32 mode, u8 *pResult);
extern void WorldMapCdReadyCallback(s32 mode, u8 *pResult);
extern s32 g_WorldMapCdSectorBuffer;
extern s32 D_8009BCD0;
extern s32 D_8009BCD4;
extern u8 *g_WorldMapCdSectorRemainder;
extern u32 ArchiveGetDebugTable(void);
extern s32 WorldMapStepCdReadState(void);
extern void WorldMapReadFileEntries(void *p);
extern s32 g_WorldMapScrollX;
extern s32 g_WorldMapScrollY;
extern s32 g_WorldMapScrollZ;
extern s16 g_WorldMapGridOrigin;
extern s16 D_8009C83A;
extern s16 g_WorldMapGridTileRowOrigin;

s32 WorldMapUpdateLoadQueue(void) {
    s32 result = 0;
    u32 first;
    u32 second;

    first = ArchiveGetDebugTable();
    second = ArchiveGetDebugTable();
    if ((first == 0) | (second == 0xFFFFFFFF)) {
        result = WorldMapStepCdReadState();
        if (result == 0) {
            if (g_WorldMapCdRequestQueue[g_WorldMapLoadQueueHead] != NULL) {
                WorldMapStartCdRead(g_WorldMapCdRequestQueue[g_WorldMapLoadQueueHead]);
            }
        }
    } else {
        if (g_WorldMapFileLoadRequestQueue[g_WorldMapLoadQueueHead] != NULL) {
            WorldMapReadFileEntries(g_WorldMapFileLoadRequestQueue[g_WorldMapLoadQueueHead]);
            g_WorldMapFileLoadRequestQueue[g_WorldMapLoadQueueHead] = NULL;
            g_WorldMapLoadQueueHead = (g_WorldMapLoadQueueHead + 1) & WORLD_MAP_LOAD_QUEUE_MASK;
        }
    }
    return result;
}
s32 WorldMapStepCdReadState(void) {
    switch (g_WorldMapCdReadState) {
    case 0:
        return 0;
    case 4:
        if (--g_WorldMapCdReadRetryTimer == 0) {
            g_WorldMapCdReadState++;
        }
        return 1;
    case 1:
    case 2:
    case 3:
        return 1;
    case 5:
        g_WorldMapCdReadState = 0;
        g_WorldMapCdRequestQueue[g_WorldMapLoadQueueHead] = NULL;
        g_WorldMapLoadQueueHead = (g_WorldMapLoadQueueHead + 1) & WORLD_MAP_LOAD_QUEUE_MASK;
        return 2;
    }
    return 3;
}
void WorldMapStartCdRead(Misc15CdRequest *p) {
    CdlLOC *pLoc;
    s32 lba;
    u32 size;

    lba = p->sector;
    g_WorldMapCdReadState = 1;
    pLoc = &g_WorldMapCdReadLocation;
    /* retail keeps this dead store: the volatile store blocks gcc's elimination */
    *(u8 *volatile *)&g_WorldMapCdRequestCursor = (u8 *)p;
    g_WorldMapCdRequestCursor = p->payload;
    size = p->size;
    D_8009BE48 = 0;
    D_8009CCB0 = 0;
    g_WorldMapCdReadErrorCount = 0;
    g_WorldMapCdRetryCount = 0;
    g_WorldMapCdExpectedSector = lba;
    g_WorldMapCdCurrentSector = lba;
    g_WorldMapCdReadSectorsLeft = (size + (CD_SECTOR_SIZE - 1)) >> 11;
    g_WorldMapCdReadBytesLeft = p->size;
    g_WorldMapCdReadDest = p->dest;
    CdIntToPos(lba, pLoc);
    CdSyncCallback(WorldMapCdReadCallback);
    CdControlF(CdlSetloc, (u8 *)pLoc);
}

void WorldMapCdReadCallback(s32 mode, u8 *pResult) {
    CdlLOC *pLoc;

    if (mode == CdlComplete) {
        switch (g_WorldMapCdReadState) {
        case 1:
            g_WorldMapCdReadState = 2;
            D_8009BCD4 = 0;
            D_8009BCD0 = 0;
            g_WorldMapCdSectorBuffer = 0;
            CdReadyCallback(WorldMapCdReadyCallback);
            CdControlF(CdlReadS, NULL);
            break;
        case 3:
            if (g_WorldMapCdCurrentSector == 0) {
                g_WorldMapCdReadState = 4;
                g_WorldMapCdReadRetryTimer = 1;
                CdSyncCallback(NULL);
            }
            break;
        case 10:
            if (pResult[0] & CdlStatShellOpen) {
                CdControlF(CdlNop, NULL);
            } else {
                CdControlF(CdlGetTN, NULL);
                g_WorldMapCdReadState = 11;
            }
            break;
        case 11:
            g_WorldMapCdReadState = 12;
            CdControlF(CdlPause, NULL);
            break;
        case 12:
            pLoc = &g_WorldMapCdReadLocation;
            g_WorldMapCdReadState = 1;
            CdIntToPos(g_WorldMapCdExpectedSector, pLoc);
            CdControlF(CdlSetloc, (u8 *)pLoc);
            break;
        }
    } else {
        if (pResult[0] & CdlStatShellOpen) {
            g_WorldMapCdReadState = 10;
            g_WorldMapCdReadErrorCount++;
            CdControlF(CdlNop, NULL);
        } else {
            g_WorldMapCdReadState = 11;
            CdControlF(CdlGetTN, NULL);
        }
    }
}
void WorldMapCdReadyCallback(s32 mode, u8 *pResult) {
    CdlLOC *pLoc;
    Misc15CdChunk *pChunk;
    CdlLOC *pSectorLoc;
    s32 sector;
    s32 nextSector;

    if (mode == CdlDataReady) {
        pSectorLoc = (CdlLOC *)&g_WorldMapCdSectorBuffer;
        CdGetSector(pSectorLoc, 3);
        sector = CdPosToInt(pSectorLoc);
        if (sector == g_WorldMapCdExpectedSector) {
            if (g_WorldMapCdCurrentSector == sector) {
                if (g_WorldMapCdReadBytesLeft < CD_SECTOR_SIZE) {
                    CdGetSector(g_WorldMapCdReadDest, g_WorldMapCdReadBytesLeft / 4);
                    CdGetSector(g_WorldMapCdSectorRemainder, (CD_SECTOR_SIZE - g_WorldMapCdReadBytesLeft) / 4);
                } else {
                    CdGetSector(g_WorldMapCdReadDest, CD_SECTOR_SIZE / 4);
                    g_WorldMapCdReadBytesLeft -= CD_SECTOR_SIZE;
                }
                if (--g_WorldMapCdReadSectorsLeft != 0) {
                    g_WorldMapCdCurrentSector++;
                    g_WorldMapCdReadDest += CD_SECTOR_SIZE;
                } else {
                    pChunk = (Misc15CdChunk *)g_WorldMapCdRequestCursor;
                    nextSector = pChunk->sector;
                    g_WorldMapCdCurrentSector = nextSector;
                    g_WorldMapCdReadSectorsLeft = (pChunk->size + (CD_SECTOR_SIZE - 1)) >> 11;
                    g_WorldMapCdRequestCursor = (u8 *)(pChunk + 1);
                    g_WorldMapCdReadBytesLeft = pChunk->size;
                    g_WorldMapCdReadDest = pChunk->dest;
                    if (nextSector == 0) {
                        g_WorldMapCdReadState = 3;
                        CdReadyCallback(NULL);
                        CdControlF(CdlPause, NULL);
                    } else if (nextSector - g_WorldMapCdExpectedSector >= WORLD_MAP_CD_SEEK_GAP) {
                        g_WorldMapCdExpectedSector = nextSector;
                        g_WorldMapCdReadState = 1;
                        pLoc = &g_WorldMapCdReadLocation;
                        CdIntToPos(nextSector, pLoc);
                        CdControlF(CdlSetloc, (u8 *)pLoc);
                        return;
                    }
                }
            }
            g_WorldMapCdExpectedSector++;
            return;
        }
        g_WorldMapCdRetryCount++;
        CdReadyCallback(NULL);
        if (pResult[0] & CdlStatShellOpen) {
            g_WorldMapCdReadState = 10;
            g_WorldMapCdReadErrorCount++;
            CdControlF(CdlNop, NULL);
        } else {
            g_WorldMapCdReadState = 11;
            CdControlF(CdlGetTN, NULL);
        }
    } else {
        g_WorldMapCdRetryCount++;
        CdReadyCallback(NULL);
        if (pResult[0] & CdlStatShellOpen) {
            g_WorldMapCdReadState = 10;
            g_WorldMapCdReadErrorCount++;
            CdControlF(CdlNop, NULL);
        } else {
            g_WorldMapCdReadState = 11;
            CdControlF(CdlGetTN, NULL);
        }
    }
}

// 12.4 fixed point world map position (the three words at g_WorldMapCameraTarget).
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
} WorldMapPos; // Size: 0xC

extern SVECTOR D_1F8000A0;

#define WORLD_MAP_ROT_VECTOR ((SVECTOR *)0x1F8000A0)

// 99.98% (344 bytes / 86 insns = retail's exact size and count): the only difference is
// the ENCODING of the first store, `D_1F8000A0.vx` (a relocation the linker resolves to
// 0x1F8000A0) where retail's object holds the literal. Spelling that store with
// WORLD_MAP_ROT_VECTOR like its neighbours makes cse keep the whole address in $s3 and
// form it in the prologue instead of retail's `lui $at,0x1F80` + late `ori $s3` (96.91%),
// so it stays the one symbol store. Everything else is instruction-identical.
void WorldMapBuildPathFrame(Misc15Frame *pOut, WorldMapPos *pTarget, s32 height, u16 *pAngles) {
    MATRIX *pMtx;
    s16 *pScratch;

    pScratch = (s16 *)0x1F8000A0;
    pMtx = (MATRIX *)0x1F8000F0;
    pOut->targetX = 0;
    pOut->targetY = pTarget->y >> 12;
    pOut->targetZ = 0;
    D_1F8000A0.vx = pAngles[0];
    WORLD_MAP_ROT_VECTOR->vy = pAngles[1];
    WORLD_MAP_ROT_VECTOR->vz = 0;
    RotMatrixYXZ(WORLD_MAP_ROT_VECTOR, pMtx);
    *(s32 *)0x1F800000 = 0;
    *(s32 *)0x1F800004 = 0;
    *(s32 *)0x1F800008 = -(height >> 12);
    ApplyMatrixLV(pMtx, (VECTOR *)0x1F800000, (VECTOR *)0x1F800010);
    pOut->x = ((VECTOR *)0x1F800010)->vx;
    pOut->y = pOut->targetY + ((VECTOR *)0x1F800010)->vy;
    pOut->z = ((VECTOR *)0x1F800010)->vz;
    pScratch[0] = 0;
    WORLD_MAP_ROT_VECTOR->vy = pAngles[1];
    WORLD_MAP_ROT_VECTOR->vz = pAngles[2];
    RotMatrixYXZ(WORLD_MAP_ROT_VECTOR, pMtx);
    pScratch[0] = 0;
    WORLD_MAP_ROT_VECTOR->vy = -0x1000;
    WORLD_MAP_ROT_VECTOR->vz = 0;
    ApplyMatrix(pMtx, WORLD_MAP_ROT_VECTOR, &pOut->upAxis);
}



typedef struct {
    /* 0x0 */ s16 rotX;
    /* 0x2 */ s16 rotY;
    /* 0x4 */ s16 rotZ;
} Misc15Rot; // Size: 0x6

void WorldMapExtractRotationFromMatrix(MATRIX *pMtx, Misc15Rot *pRot) {
    u16 *pAngles = (u16 *)pMtx;

    if ((pAngles[6] | pAngles[8]) == 0) {
        return;
    }
    pRot->rotY = ratan2((s16)pAngles[6], (s16)pAngles[8]) & WORLD_MAP_ANGLE_MASK;
    *(MATRIX *)0x1F8000F0 = *pMtx;
    *(MATRIX *)0x1F800110 = g_WorldMapIdentityMatrix;
    RotMatrixY(pRot->rotY, (MATRIX *)0x1F800110);
    MulMatrix0((MATRIX *)0x1F8000F0, (MATRIX *)0x1F800110, (MATRIX *)0x1F800130);
    pRot->rotX = ratan2(*(s16 *)0x1F80013A, *(s16 *)0x1F800138);
    *(MATRIX *)0x1F800110 = g_WorldMapIdentityMatrix;
    RotMatrixX(pRot->rotX, (MATRIX *)0x1F800110);
    MulMatrix0((MATRIX *)0x1F800130, (MATRIX *)0x1F800110, (MATRIX *)0x1F8000F0);
    pRot->rotZ = -ratan2(*(s16 *)0x1F8000F6, *(s16 *)0x1F8000F8);
}


extern s16 g_WorldMapCameraRot;
extern s16 g_WorldMapViewRotationY;
extern s16 g_WorldMapViewRotationZ;
extern MATRIX g_WorldMapViewMatrix;
extern s16 D_8009C80A;
extern s16 D_8009C80C;
extern s16 D_8009C80E;
extern s16 D_8009C810;
extern s16 D_8009C812;
extern s16 D_8009C814;
extern s16 D_8009C816;
extern s16 D_8009C818;

// Best: 96.17% (508 bytes / 127 insns = retail exact size and count).
// THE FIX THAT GOT HERE: an empty do { } while (0); BETWEEN the nine halfword stores
// and the three SVECTOR negates is a scheduling boundary that stops sched1 hoisting
// the negates into the nine matrix loads (83.39 -> 96.17, 504 -> 508 bytes = retail
// size). Two other barrier positions are worse: before the fill 82.24, before the fill
// plus after the stores 95.69.
// RESIDUAL (single allocator/emission decision): retail forms the 0x1F800048 that
// ApplyMatrix needs as its first argument BEFORE the nine loads (lui a0,0x1F80 /
// ori a0,a0,0x48 at the top of the fill block), so a0 is live across the fill and the
// nine load temps run v0,v1,a1..t3; here that pair is emitted after the stores, a0 is
// free during the fill and takes the second load, and the run is v0,a0,a1..t2,v1
// (t3 free instead). Everything else is exact: all nine lw before all nine sh, the
// three lhu/negu/sh with literal %lo(0x1F800040) stores, the two 0x1F800048 forms
// (arg + copy base), the 9-word *pScratch = *pMtx copy, both jal delay slots.
// ROUND 664 - MECHANISM, and it is not a source axis: the a0 pair is reload's
// rematerialisation of the call's constant ARGUMENT, and it lands at the HEAD of the basic
// block that contains the ApplyMatrix jal, not where the source assigns it. A barrier right
// after `pScratch = (MATRIX *)0x1F800048;` (before the fill) does NOT move it - 95.69 /
// 508 / 127, and it drags the `la $s1` of g_WorldMapViewMatrix ABOVE the nine loads, where
// retail forms it after them. With NO barrier at all the pair lands EXACTLY where retail has
// it, right after the third jal VectorNormal: 85.87% / 504 bytes / 126 insns, but sched2 then
// hoists the negate group into the loads (takes a1 for 0x1F800040, drops to eight load temps,
// loses a load-delay nop). Writing the negates AFTER the copy in the no-barrier body is
// 58.92 / 504 / 126 - the copy and the negates are then both scheduled up front. So retail's
// single-region block holds BOTH the a0 hoist and the negate order, and the block layout that
// buys one loses the other: the negate pin needs the barrier, the a0 hoist needs no barrier.
// Also differing and tied to the same choice: each of the three input lh pairs is
// emitted targetX-then-x here and x-then-targetX in retail.
// Measured, no better (this round): both 0x1F800048 uses written as literal casts
// instead of the pScratch local - byte-identical to the local form (96.17, same 22
// differing lines), i.e. cc1 still places the call-argument constant after the copy.
// Also measured, no better (round 643): with the nine loads written in RETAIL's order
// (0x10,0x14,0x18 / 0x20,0x24,0x28 / 0x30,0x34,0x38) the register run is
// v0,v1,a0,a1,a2,a3,t0,t1,t2 - i.e. retail's mapping with a0 inserted at the third
// load - so the statement order of the loads IS retail's and the whole residual is the
// single a0 ownership decision of the 0x1F800048 call argument (95.39, 40 differing
// lines; this body's odd m8-first order exists only to push a0 to the second load for
// a better objdiff number). Copy via a literal cast + a pScratch local for the call
// argument is again byte-identical to the two-literal form (95.39): cp folds the
// constant and reload rematerialises it at the call. Wrapping the whole tail in a
// do { } while (0) makes loop.c hoist every invariant la into the preheader: 83.00,
// 126 insns. No source spelling gives a0 a live range that starts before the loads.
// Earlier rounds: pScratch = (MATRIX *)0x1F800048 assigned before the fill and used
// twice (copy propagation puts the la back after the stores); the negates moved before
// the fill 86.74; m0 = 0x1F800040 so the negates go through a typed pointer 96.06/96.17;
// a VECTOR *pVec for the 0x1F800020 frame (same); -O3 and gcc-2.7.2-cdk 39.61; two
// 4-minute permuter runs (base 465 -> 380 -> 365, their load-order and temp-copy edits
// are in this body).
// ROUND 683 - the source-ordering axis is closed for good: writing the three negates as
// `*(volatile s16 *)0x1F800040 = -(u16)p->x;` (etc.) and dropping the barrier does NOT pin
// them - volatile makes sched1 hoist the whole negate group above the nine loads and it
// takes v1/a2/t6 for the three %lo bases: 69.35% / 516 bytes / 129 insns (vs 508 / 127).
// So round 664's two ends are the only two and this body is the better one: un-park at
// 96.17% / 508 / 127 (retail's exact size and count). The residual is retail's
// `lui a0,0x1F80 / ori a0,a0,0x48` hoisted 68 instructions before the ApplyMatrix jal (a0
// live across the nine loads), which needs that jal's block to start after the third
// VectorNormal; the same body also fixes the three input `lh` pairs' order.
// ROUND 692 - re-measured live at 96.17% / 508 / 127 and the lever file agrees this is a
// park: levers.md `a-constant-call-argument-cannot-be-given-an-early-live-range` (round
// 643) and its round-681 addendum name this exact function and close the multi-ref escape.
// Two more measured dead this round: (1) the realistic nine-load order (m0..m8 address
// order) with NO barrier is 83.39% / 504 / 126 (the a0 pair lands right and sched2 hoists
// the negate group into the loads, taking t4/t5 as temps); (2) forcing retail's input `lh`
// order with a source temp (`d = p->x; pDelta->vx = p->targetX - d;` x3) is byte-identical
// at 96.17 - cc1/cp emits p->targetX first regardless, so that 6-line residue is not
// source-reachable either.
// ROUND 701 (redo lane, re-measured live at 96.17% / 508 / 127): three more probes, all dead.
// (1) `-(p->x - p->targetX)` x3 gets normalised back to `targetX - x` before expand - byte-identical,
// so the six `lh` rows are out of reach by operand order too, not just by the temp spelling of 692.
// (2) A barrier BETWEEN the nine loads and the nine stores - the position that would put the
// ApplyMatrix `la` at the head of a block starting with the loads, i.e. retail's placement - is
// byte-identical: gcc drops the empty do-while there, so the blocks stay fused and the `la` still
// lands after the stores. The barrier only takes effect at the stores/negates seam.
// (3) gcc-2.6.0 screens the body at 85.87 (the collapsed no-barrier shape), so it is not a preset.
// ROUND 720 (sixth redo lane): un-parked and re-measured live at 96.17% / 508 bytes / 127 insns
// (retail's exact size and count; the 22 differing rows are the three input `lh` pairs and the
// `lui a0,0x1F80 / ori a0,a0,0x48` placed at the second block's head instead of the first). Body
// checked for UB before re-parking: every one of m0..m8 and both pointer locals is assigned before
// its first read on every path, so the percentage is not an uninitialised-local accident.
// ROUND 744 (seventh redo lane): re-measured live at 96.17% / 508 bytes / 127 insns again. One new
// probe, the only barrier position the notes had not combined: barrier before the fill WITH pMtx
// still assigned above it is exactly round 664 (a) - 95.69 / 508 / 127, la g_WorldMapViewMatrix at
// the fill block's head, the a0 pair still at the negates seam. Independent confirmation of WHY
// this is structural: the constant's `li` pair is emitted where the value is USED, and the only
// uses are the copy and the call, both in the block after the stores - a value used only there
// cannot be live across the nine loads. levers.md
// `a-constant-call-argument-cannot-be-given-an-early-live-range` names this function; park it.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc15", func_80097244);
#else
void func_80097244(Misc15Frame *p) {
    MATRIX *pMtx;
    MATRIX *pScratch;
    VECTOR *pVec;
    s32 m0;
    s32 m1;
    s32 m2;
    s32 m3;
    s32 m4;
    s32 m5;
    s32 m6;
    s32 m7;
    s32 m8;

    ((VECTOR *)0x1F800000)->vx = p->targetX - p->x;
    ((VECTOR *)0x1F800000)->vy = p->targetY - p->y;
    ((VECTOR *)0x1F800000)->vz = p->targetZ - p->z;
    VectorNormal((VECTOR *)0x1F800000, (VECTOR *)0x1F800030);
    OuterProduct12((VECTOR *)0x1F800030, &p->upAxis, (VECTOR *)0x1F800000);
    VectorNormal((VECTOR *)0x1F800000, (VECTOR *)0x1F800010);
    OuterProduct12((VECTOR *)0x1F800030, (VECTOR *)0x1F800010, (VECTOR *)0x1F800000);
    pVec = (VECTOR *)0x1F800020;
    VectorNormal((VECTOR *)0x1F800000, pVec);
    pScratch = (MATRIX *)0x1F800048;
    pMtx = &g_WorldMapViewMatrix;
    m0 = ((VECTOR *)0x1F800010)->vx;
    m1 = ((VECTOR *)0x1F800010)->vy;
    m8 = pVec->vz;
    m2 = ((VECTOR *)0x1F800010)->vz;
    m3 = pVec->vx;
    m4 = pVec->vy;
    m5 = m8;
    m6 = ((VECTOR *)0x1F800030)->vx;
    m7 = ((VECTOR *)0x1F800030)->vy;
    m8 = ((VECTOR *)0x1F800030)->vz;
    pMtx->m[0][0] = m0;
    D_8009C80A = m1;
    D_8009C80C = m2;
    D_8009C80E = m3;
    D_8009C810 = m4;
    D_8009C812 = m5;
    D_8009C814 = m6;
    D_8009C816 = m7;
    D_8009C818 = m8;
    m0 = 0x1F800040;
    do {
    } while (0);
    ((SVECTOR *)m0)->vx = -(u16)p->x;
    ((SVECTOR *)m0)->vy = -(u16)p->y;
    ((SVECTOR *)m0)->vz = -(u16)p->z;
    *pScratch = *pMtx;
    ApplyMatrix(pScratch, (SVECTOR *)m0, (VECTOR *)0x1F800000);
    TransMatrix(pMtx, (VECTOR *)0x1F800000);
}
#endif










void WorldMapBuildRotationMatrix(Misc15Rot *p) {
    MATRIX *pMtx = (MATRIX *)0x1F8000F0;

    *pMtx = g_WorldMapIdentityMatrix;
    *(MATRIX *)0x1F800110 = *pMtx;
    *(MATRIX *)0x1F800130 = *pMtx;
    RotMatrixX(-g_WorldMapCameraRot, pMtx);
    RotMatrixY(-g_WorldMapViewRotationY, (MATRIX *)0x1F800110);
    RotMatrixZ(-g_WorldMapViewRotationZ, (MATRIX *)0x1F800130);
    MulMatrix0(pMtx, (MATRIX *)0x1F800110, (MATRIX *)0x1F800150);
    MulMatrix0((MATRIX *)0x1F800130, (MATRIX *)0x1F800150, &g_WorldMapViewMatrix);
    ((SVECTOR *)0x1F8000A0)->vx = -(u16)p->rotX;
    ((SVECTOR *)0x1F8000A0)->vy = -(u16)p->rotY;
    ((SVECTOR *)0x1F8000A0)->vz = -(u16)p->rotZ;
    *pMtx = g_WorldMapViewMatrix;
    ApplyMatrix(pMtx, (SVECTOR *)0x1F8000A0, (VECTOR *)0x1F800000);
    TransMatrix(&g_WorldMapViewMatrix, (VECTOR *)0x1F800000);
}

void WorldMapAllocSlotPool(void) {
    g_WorldMapSlots = HeapAlloc(WORLD_MAP_SLOT_POOL_COUNT * sizeof(Misc15Slot), 0);
    WorldMapClearSlotPool();
}

void WorldMapFreeSlotPool(void) {
    HeapFree(g_WorldMapSlots);
}

void WorldMapClearSlotPool(void) {
    s32 i;

    for (i = 0; i < WORLD_MAP_SLOT_POOL_COUNT; i++) {
        g_WorldMapSlots[i].pSprite = 0;
        g_WorldMapSlots[i].pEnterHandler = 0;
        g_WorldMapSlots[i].pUpdateHandler = 0;
    }
}

void WorldMapSetSlotEnterHandler(s32 (*pHandler)(s32), s32 index) {
    g_WorldMapSlots[index].state = WORLD_MAP_SLOT_STATE_ENTER;
    g_WorldMapSlots[index].pEnterHandler = pHandler;
}

void WorldMapAddSlot(s32 (*pEnterHandler)(s32), s32 (*pUpdateHandler)(s32)) {
    s32 i;

    for (i = 0; i < WORLD_MAP_SLOT_POOL_COUNT; i++) {
        if (g_WorldMapSlots[i].pUpdateHandler == 0) {
            g_WorldMapSlots[i].state = WORLD_MAP_SLOT_STATE_ENTER;
            g_WorldMapSlots[i].stateTimer = 0;
            g_WorldMapSlots[i].command = 0;
            g_WorldMapSlots[i].pEnterHandler = pEnterHandler;
            g_WorldMapSlots[i].pUpdateHandler = pUpdateHandler;
            g_WorldMapSlots[i].handlerState = 0;
            g_WorldMapSlots[i].handlerStateTimer = 0;
            break;
        }
    }
}

s32 WorldMapStartSlot(s32 index, s16 value) {
    Misc15Slot *pSlot = &g_WorldMapSlots[index];

    if (pSlot->command != 0) {
        return 0;
    }
    pSlot->state = WORLD_MAP_SLOT_STATE_UPDATE;
    pSlot->command = value;
    return 1;
}

void WorldMapSetSlotState3(s32 index) {
    Misc15Slot *pSlot = &g_WorldMapSlots[index];

    pSlot->state = WORLD_MAP_SLOT_STATE_IDLE;
}

void WorldMapSetSlotState4(s32 index) {
    Misc15Slot *pSlot = &g_WorldMapSlots[index];

    pSlot->state = 4;
}

void WorldMapSetSlotWaitFrames(s32 index, u16 value) {
    Misc15Slot *pSlot = &g_WorldMapSlots[index];

    pSlot->state = WORLD_MAP_SLOT_STATE_WAIT;
    pSlot->stateTimer = value;
}

extern void SpriteDestroy(void *p);

void WorldMapUpdateSlots(void) {
    Misc15Slot *pSlot;
    s32 i;

    for (i = 0, pSlot = g_WorldMapSlots; i < WORLD_MAP_SLOT_POOL_COUNT; i++, pSlot++) {
        if (pSlot->pUpdateHandler == 0) {
            continue;
        }
        switch (pSlot->state) {
        case WORLD_MAP_SLOT_STATE_ENTER:
            pSlot->state = pSlot->pEnterHandler(i);
            break;
        case WORLD_MAP_SLOT_STATE_UPDATE:
            pSlot->state = pSlot->pUpdateHandler(i);
            break;
        case WORLD_MAP_SLOT_STATE_WAIT:
            if (--pSlot->stateTimer <= 0) {
                pSlot->state = WORLD_MAP_SLOT_STATE_UPDATE;
            }
            break;
        case WORLD_MAP_SLOT_STATE_IDLE:
            break;
        case 4:
            if (pSlot->pSprite != 0) {
                SpriteDestroy((void *)pSlot->pSprite);
            }
            break;
        }
    }
}

// Resets both tile prim buffers for the whole runtime: they are allocated once
// here and only ever read afterwards.
extern u8 *g_WorldMapTilePrimBufferSlots[] __asm__("g_WorldMapTilePrimBuffer");
void WorldMapInitTilePrimBuffers(void) {
    u8 **ppBuffer;
    u8 *pBuffer;
    u8 *pSlot;
    Misc15Block16 *pSrc;
    Misc15Block16 *pDst;
    mem_addr primBufferEnd;
    s32 i;

    ppBuffer = g_WorldMapTilePrimBufferSlots;
    *ppBuffer = HeapAlloc(WORLD_MAP_TILE_PRIM_BUFFER_SIZE, 1);
    g_WorldMapTilePrimBufferCopy = HeapAlloc(WORLD_MAP_TILE_PRIM_BUFFER_SIZE, 1);
    pBuffer = *ppBuffer;
    pSlot = pBuffer;
    i = 0;
    do {
        i++;
        pSlot[3] = 7;
        pSlot[7] = 0x24;
        pSlot[4] = 0x80;
        pSlot[5] = 0x80;
        pSlot[6] = 0x80;
        pSlot += WORLD_MAP_TILE_PRIM_STRIDE;
    } while (i < WORLD_MAP_TILE_PRIM_COUNT);
    pSrc = (Misc15Block16 *)g_WorldMapTilePrimBuffer;
    pDst = (Misc15Block16 *)g_WorldMapTilePrimBufferCopy;
    // The end address is built in place: retail keeps the constant and the sum in
    // one register ($t0), which only an add onto the constant's own variable gives.
    primBufferEnd = WORLD_MAP_TILE_PRIM_BUFFER_SIZE;
    primBufferEnd += (mem_addr)pSrc;
    do {
        *pDst++ = *pSrc++;
    } while ((mem_addr)pSrc != primBufferEnd);
}

extern void *LZSSHeapDecompress(void *pCompressedData, int flags);
extern void ModelLoadTextureBlock(void *pBlock);
extern void func_800931D8(u8 *pSrc, u8 *pDst, s32 count, u8 *pFactors);

extern u8 *g_WorldMapTexturePackData;
extern u8 g_WorldMapColorFactors[];
extern u16 g_WorldMapTileClutIds[];
extern u16 g_WorldMapTpageIds[];
extern u16 g_WorldMapTpageIds2[];

void WorldMapLoadClutAndTpageIds(void) {
    RECT rect;
    u8 *pData;
    u8 *pDst;
    u8 *pFactors;
    s32 i;
    s32 x;
    s32 y;
    u16 *pClut;
    u16 *pClut2;
    u16 *pClut3;

    pData = LZSSHeapDecompress(g_WorldMapTexturePackData, 1);
    ModelLoadTextureBlock(pData);
    DrawSync(0);
    HeapFree(pData);
    HeapFree(g_WorldMapTexturePackData);
    i = 0;
    pClut = g_WorldMapTileClutIds;
    pData = HeapAlloc(WORLD_MAP_CLUT_BLOCK_SIZE, 1);
    pDst = HeapAlloc(WORLD_MAP_CLUT_IMAGE_SIZE, 1);
    rect.x = 0;
    rect.y = 0x1E0;
    rect.w = 0x100;
    rect.h = 2;
    StoreImage(&rect, (u_long *)pData);
    DrawSync(0);
    pFactors = g_WorldMapColorFactors;
    func_800931D8(pData, pDst, WORLD_MAP_CLUT_TRANSFER_ROW_COUNT, pFactors);
    func_800931D8(pData + WORLD_MAP_CLUT_BLOCK_SIZE / 2, pDst + WORLD_MAP_CLUT_IMAGE_SIZE / 2,
                  WORLD_MAP_CLUT_TRANSFER_ROW_COUNT, pFactors);
    rect.x = 0;
    rect.y = 0x1B0;
    rect.w = 0x100;
    rect.h = WORLD_MAP_CLUT_COUNT;
    LoadImage(&rect, (u_long *)pDst);
    DrawSync(0);
    for (; i < WORLD_MAP_CLUT_COUNT; i++, pClut++) {
        *pClut = GetClut(rect.x, rect.y);
        rect.y++;
    }
    x = 0x200;
    y = 0;
    i = 0;
    pClut2 = g_WorldMapTpageIds;
    for (; i < 4; x += 0x80, i++, pClut2++) {
        *pClut2 = GetTPage(1, 0, x, y);
    }
    x = 0x180;
    y = 0x100;
    i = 4;
    pClut3 = g_WorldMapTpageIds2;
    for (; i < 7; x += 0x80, i++, pClut3++) {
        *pClut3 = GetTPage(1, 0, x, y);
    }
    HeapFree(pDst);
    HeapFree(pData);
}


// The volatile stores pin the statement order. Any plain spelling lets sched2
// hoist the C838/C83C/0x400 stores above the two loads and split the 0x7FFFFF
// mask into a lui at the top plus an ori 8 insns later (63.31%); the volatile
// read of p[2] is what keeps that load out of the sh group, where a plain load
// is hoisted a block early and needs a nop (91.77%).
void WorldMapSetGridPosition(s32 *p) {
    u32 *pEnd;
    s32 i;
    s32 x;
    s32 z;

    g_WorldMapGridMatrix = g_WorldMapIdentityMatrix;
    i = 0xFF;
    pEnd = D_8009C580;
    for (; i >= 0; i--) {
        *pEnd-- = 0;
    }
    x = p[0];
    *(volatile s32 *)&g_WorldMapScrollY = 0;
    *(volatile s32 *)&g_WorldMapGridAngle = 0;
    *(volatile s32 *)&g_WorldMapGridShadePhase = 0x400;
    *(volatile s32 *)&g_WorldMapScrollX = x & WORLD_MAP_COORD_MASK;
    z = *(volatile s32 *)&p[2];
    *(volatile s16 *)&g_WorldMapGridOrigin = 2;
    *(volatile s16 *)&D_8009C83A = 0;
    *(volatile s16 *)&g_WorldMapGridTileRowOrigin = 2;
    g_WorldMapScrollZ = z & WORLD_MAP_COORD_MASK;
    WorldMapBuildTileIdGrid((s32)p);
    WorldMapSubmitGridImageLoads();
}

void WorldMapRefreshGrid(s32 arg0) {
    u32 *pEnd;
    s32 i;

    g_WorldMapGridMatrix = g_WorldMapIdentityMatrix;
    i = 0xFF;
    pEnd = D_8009C580;
    for (; i >= 0; i--) {
        *pEnd-- = 0;
    }
    g_WorldMapGridAngle = 0;
    g_WorldMapGridShadePhase = 0x400;
    WorldMapBuildTileIdGrid(arg0);
    WorldMapSubmitGridImageLoads();
}

void WorldMapFreeGridImages(void) {
    s32 i;

    for (i = 0; i < WORLD_MAP_TILE_CELL_COUNT; i++) {
        if (g_WorldMapTileCellPointers[i] != NULL) {
            HeapFree(g_WorldMapTileCellPointers[i]);
        }
    }
}

extern s32 g_WorldMapGridImageFileIndex;
extern s16 g_WorldMapGridTileIds[];
extern s32 ArchiveDecodeSector(s32 entryIndex);
extern u8 *ArchiveGetFilePath(s32 entryIndex);
extern s32 WorldMapAddCdRequest(s32 x, s32 y, s32 z);
extern s32 WorldMapAddFileLoadRequest(s32 x, s32 y, s32 z, s32 w);
extern s32 WorldMapSubmitCdRequests(void);
extern s32 WorldMapSubmitFileLoads(void);

void WorldMapSubmitGridImageLoads(void) {
    u32 first;
    u32 second;
    s32 i;
    s32 j;
    s16 id;
    u8 *pSector;
    u8 *pPath;

    first = ArchiveGetDebugTable();
    second = ArchiveGetDebugTable();
    if ((first == 0) | (second == 0xFFFFFFFF)) {
        pSector = (u8 *)ArchiveDecodeSector(g_WorldMapGridImageFileIndex);
        for (i = 3; i < 6; i++) {
            for (j = 3; j < 6; j++) {
                id = g_WorldMapGridTileIds[i * WORLD_MAP_GRID_WIDTH + j];
                if (g_WorldMapTileCellPointers[id] == NULL) {
                    g_WorldMapTileCellPointers[id] = HeapAlloc(WORLD_MAP_TILE_SECTOR_SIZE, 0);
                    WorldMapAddCdRequest((s32)(pSector + id), WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                }
            }
        }
        WorldMapAddCdRequest(0, 0, 0);
        WorldMapSubmitCdRequests();
        for (i = 0; i < WORLD_MAP_GRID_WIDTH; i++) {
            for (j = 0; j < WORLD_MAP_GRID_WIDTH; j++) {
                id = g_WorldMapGridTileIds[i * WORLD_MAP_GRID_WIDTH + j];
                if (g_WorldMapTileCellPointers[id] == NULL) {
                    g_WorldMapTileCellPointers[id] = HeapAlloc(WORLD_MAP_TILE_SECTOR_SIZE, 0);
                    WorldMapAddCdRequest((s32)(pSector + id), WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                }
            }
        }
        WorldMapAddCdRequest(0, 0, 0);
        WorldMapSubmitCdRequests();
    } else {
        pPath = ArchiveGetFilePath(g_WorldMapGridImageFileIndex);
        for (i = 0; i < WORLD_MAP_GRID_WIDTH; i++) {
            for (j = 0; j < WORLD_MAP_GRID_WIDTH; j++) {
                id = g_WorldMapGridTileIds[i * WORLD_MAP_GRID_WIDTH + j];
                if (g_WorldMapTileCellPointers[id] == NULL) {
                    g_WorldMapTileCellPointers[id] = HeapAlloc(WORLD_MAP_TILE_SECTOR_SIZE, 0);
                    WorldMapAddFileLoadRequest((s32)pPath, id << 11, WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                }
            }
        }
        WorldMapAddFileLoadRequest(0, 0, 0, 0);
        WorldMapSubmitFileLoads();
    }
}
