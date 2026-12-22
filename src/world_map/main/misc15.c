#include "common.h"
#include "main/game.h"
#include "system/memory.h"
#include "psyq/libgte.h"
#include "psyq/libcd.h"
#include "psyq/libgpu.h"
#include "world_map/world_map.h"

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
// WORLD_MAP_CLUT_COUNT rows, a row per clut; each WorldMapBuildFadedCluts call takes half of the rows.
#define WORLD_MAP_CLUT_COUNT 64
#define WORLD_MAP_CLUT_BLOCK_SIZE 0x400
#define WORLD_MAP_CLUT_IMAGE_SIZE 0x8000
#define WORLD_MAP_CLUT_TRANSFER_ROW_COUNT (WORLD_MAP_CLUT_COUNT / 2)

typedef struct {
    /* 0x00 */ s16 state;
    /* 0x02 */ s16 stateTimer;
    /* 0x04 */ s16 command;
    /* 0x06 */ u8 pad6[0x12];
    /* 0x18 */ s32 (*pEnterHandler)(s32); // called once in state 0; its return is the next state
    /* 0x1C */ s32 (*pUpdateHandler)(s32); // called every frame in state 1; NULL while the slot is free
    /* 0x20 */ u16 handlerState; // the state machine of the pEnter/pUpdate handler pair; the map modes declare these two words as their own state/stateTimer
    /* 0x22 */ u16 handlerStateTimer;
    /* 0x24 */ u8 pad24[0x28];
    /* 0x4C */ s32 pSprite;
    /* 0x50 */ u8 pad50[0x30];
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
    /* 0x0 */ u32 pad0[4];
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
extern u32 g_WorldMapTileCellPointersLast[];
extern s32 g_WorldMapWaveAngle;
extern s32 g_WorldMapWavePhase;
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
    g_WorldMapCdRequestCursor = (u8 *)p;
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


extern MATRIX g_WorldMapViewMatrix;

// Scratchpad work area of the look-at builder: the view axes, all length 0x1000.
#define LOOK_AT_DELTA ((VECTOR *)0x1F800000)
#define LOOK_AT_AXIS_X ((VECTOR *)0x1F800010)
#define LOOK_AT_AXIS_Y ((VECTOR *)0x1F800020)
#define LOOK_AT_AXIS_Z ((VECTOR *)0x1F800030)
#define LOOK_AT_EYE ((SVECTOR *)0x1F800040)
#define LOOK_AT_ROTATION ((MATRIX *)0x1F800048)

// Builds g_WorldMapViewMatrix so the camera at p->eye looks at p->at.
void WorldMapBuildViewMatrix(WorldMapPathFrame *p) {
    LOOK_AT_DELTA->vx = -p->eye.vx + p->at.vx;
    LOOK_AT_DELTA->vy = -p->eye.vy + p->at.vy;
    LOOK_AT_DELTA->vz = -p->eye.vz + p->at.vz;
    VectorNormal(LOOK_AT_DELTA, LOOK_AT_AXIS_Z);
    OuterProduct12(LOOK_AT_AXIS_Z, &p->up, LOOK_AT_DELTA);
    VectorNormal(LOOK_AT_DELTA, LOOK_AT_AXIS_X);
    OuterProduct12(LOOK_AT_AXIS_Z, LOOK_AT_AXIS_X, LOOK_AT_DELTA);
    VectorNormal(LOOK_AT_DELTA, LOOK_AT_AXIS_Y);
    g_WorldMapViewMatrix.m[0][0] = LOOK_AT_AXIS_X->vx;
    g_WorldMapViewMatrix.m[0][1] = LOOK_AT_AXIS_X->vy;
    g_WorldMapViewMatrix.m[0][2] = LOOK_AT_AXIS_X->vz;
    g_WorldMapViewMatrix.m[1][0] = LOOK_AT_AXIS_Y->vx;
    g_WorldMapViewMatrix.m[1][1] = LOOK_AT_AXIS_Y->vy;
    g_WorldMapViewMatrix.m[1][2] = LOOK_AT_AXIS_Y->vz;
    g_WorldMapViewMatrix.m[2][0] = LOOK_AT_AXIS_Z->vx;
    g_WorldMapViewMatrix.m[2][1] = LOOK_AT_AXIS_Z->vy;
    g_WorldMapViewMatrix.m[2][2] = LOOK_AT_AXIS_Z->vz;
    LOOK_AT_EYE->vx = -p->eye.vx;
    LOOK_AT_EYE->vy = -p->eye.vy;
    LOOK_AT_EYE->vz = -p->eye.vz;
    *LOOK_AT_ROTATION = g_WorldMapViewMatrix;
    ApplyMatrix(LOOK_AT_ROTATION, LOOK_AT_EYE, LOOK_AT_DELTA);
    TransMatrix(&g_WorldMapViewMatrix, LOOK_AT_DELTA);
}










void WorldMapBuildRotationMatrix(Misc15Rot *p) {
    MATRIX *pMtx = (MATRIX *)0x1F8000F0;

    *pMtx = g_WorldMapIdentityMatrix;
    *(MATRIX *)0x1F800110 = *pMtx;
    *(MATRIX *)0x1F800130 = *pMtx;
    RotMatrixX(-g_WorldMapCameraRot->vx, pMtx);
    RotMatrixY(-g_WorldMapCameraRot->vy, (MATRIX *)0x1F800110);
    RotMatrixZ(-g_WorldMapCameraRot->vz, (MATRIX *)0x1F800130);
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
extern void WorldMapBuildFadedCluts(u8 *pSrc, u8 *pDst, s32 count, u8 *pFactors);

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
    WorldMapBuildFadedCluts(pData, pDst, WORLD_MAP_CLUT_TRANSFER_ROW_COUNT, pFactors);
    WorldMapBuildFadedCluts(pData + WORLD_MAP_CLUT_BLOCK_SIZE / 2, pDst + WORLD_MAP_CLUT_IMAGE_SIZE / 2,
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


void WorldMapSetGridPosition(VECTOR *p) {
    u32 *pEnd;
    s32 i;

    g_WorldMapGridMatrix = g_WorldMapIdentityMatrix;
    i = 0xFF;
    pEnd = g_WorldMapTileCellPointersLast;
    for (; i >= 0; i--) {
        *pEnd-- = 0;
    }
    g_WorldMapScroll.vx = p->vx & WORLD_MAP_COORD_MASK;
    g_WorldMapScroll.vy = 0;
    g_WorldMapScroll.vz = p->vz & WORLD_MAP_COORD_MASK;
    g_WorldMapWaveAngle = 0;
    g_WorldMapWavePhase = 0x400;
    g_WorldMapGridOrigin.vx = 2;
    g_WorldMapGridOrigin.vy = 0;
    g_WorldMapGridOrigin.vz = 2;
    WorldMapBuildTileIdGrid((s32)p);
    WorldMapSubmitGridImageLoads();
}

void WorldMapRefreshGrid(s32 pPosition) {
    u32 *pEnd;
    s32 i;

    g_WorldMapGridMatrix = g_WorldMapIdentityMatrix;
    i = 0xFF;
    pEnd = g_WorldMapTileCellPointersLast;
    for (; i >= 0; i--) {
        *pEnd-- = 0;
    }
    g_WorldMapWaveAngle = 0;
    g_WorldMapWavePhase = 0x400;
    WorldMapBuildTileIdGrid(pPosition);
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
