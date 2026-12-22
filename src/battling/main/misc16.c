#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"
#include "system/memory.h"


// Half of the 4096-step angle space; the effect work's view rotation is flipped with it.
#define BATTLE_ANGLE_HALF_TURN 0x800 // same define as battle/misc3.c and battle/misc17.c; battle actor.h is not includable here
// Palette entries g_BattleEffectClut holds.
#define BATTLE_EFFECT_CLUT_ENTRY_COUNT 0x100

typedef struct BattleEffect BattleEffect;

struct BattleEffect {
    /* 0x00 */ s16 gravity;
    /* 0x02 */ s16 halveHeightLimit;
    /* 0x04 */ u16 unk4;
    /* 0x06 */ s16 unk6;
    /* 0x08 */ u16 unk8;
    /* 0x0A */ s16 count;
    /* 0x0C */ s16 entrySize;
    /* 0x0E */ u16 padE;
    /* 0x10 */ u8* pEntries;
    /* 0x14 */ u16 x;
    /* 0x16 */ u16 y;
    /* 0x18 */ u16 z;
    /* 0x1A */ u16 pad1A;
    /* 0x1C */ u16 centerX;
    /* 0x1E */ u16 centerY;
    /* 0x20 */ u16 centerZ;
    /* 0x22 */ u16 pad22;
    /* 0x24 */ s16 rangeX;
    /* 0x26 */ s16 rangeY;
    /* 0x28 */ s16 rangeZ;
    /* 0x2A */ s16 pad2A;
    /* 0x2C */ u16 halfRangeX;
    /* 0x2E */ u16 halfRangeY;
    /* 0x30 */ u16 halfRangeZ;
    /* 0x32 */ u16 pad32;
    /* 0x34 */ u16 rotX;
    /* 0x36 */ u16 rotY;
    /* 0x38 */ u16 rotZ;
    /* 0x3A */ u16 pad3A;
    /* 0x3C */ u16 extraRotX;
    /* 0x3E */ u16 extraRotY;
    /* 0x40 */ u16 extraRotZ;
    /* 0x42 */ u16 pad42;
    /* 0x44 */ s16 angleRange;
    /* 0x46 */ s16 unk46;
    /* 0x48 */ s16 depthBase;
    /* 0x4A */ s16 depthRange;
    /* 0x4C */ u8 pad4C[2];
    /* 0x4E */ s16 updateKind;
    /* 0x50 */ s32 pResetEntry;
    /* 0x54 */ s32 pDrawEntry;
    /* 0x58 */ void (*pInitEntry)(u8*, BattleEffect*);
    /* 0x5C */ s32 pComputeSpawnPosition;
    /* 0x60 */ s32 pHalveEntryCountIfBelow;
    /* 0x64 */ s16 unk64;
    /* 0x66 */ s16 kindIndex;
    /* 0x68 */ s16 unk68;
    /* 0x6A */ s16 entryLife;
    /* 0x6C */ u8 pad6C[8];
    /* 0x74 */ u8 r;
    /* 0x75 */ u8 g;
    /* 0x76 */ u8 b;
}; // Size: 0x77 (known extent)

extern s32 g_BattleEffectWork;
extern s32 g_BattleEffectSpawnTimer;
extern s32 g_BattleEffectGrid;
extern s32 g_BattleEffectGridNext;
extern s32 g_BattleEffectImage;

extern u8 g_BattleDrawBufferIndex;

extern u16 g_BattleEffectClut[];

extern SVECTOR* g_BattleTrailVertScratch;
extern SVECTOR* g_BattleScratchViewOrigin;

extern VECTOR g_BattleViewOrigin;
extern VECTOR g_BattleViewOriginY;

extern s32 rand(void);
extern void AddPrimTile16(u8* pLink, u32 addr);

BattleEffect* BattleEffectCreateWorkKind(s32 arg0, s32 arg1);
void BattleEffectUpdateEntries(BattleEffect* pWork, u8* pArg1, MATRIX* pMat);
void BattleEffectSpawnEntries(BattleEffect* pWork, MATRIX* pMat, s32 count);

void BattleEffectNoop(void) {
}

typedef struct {
    /* 0x0 */ void (*pInitEntry)(u8*, BattleEffect*);
    /* 0x4 */ s32 pResetEntry;
    /* 0x8 */ s32 pDrawEntry;
    /* 0xC */ s32 entrySize;
} BattleEffectKind; // Size: 0x10

extern BattleEffectKind g_BattleEffectKindTable[];
extern s32 g_BattleEffectSpawnPositionTable[];
extern s32 g_BattleEffectHalveEntryCountFn[];

typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
} BattleLongVector; // Size: 0xC

void BattleEffectInitDotEntry(u8* pEntry, BattleEffect* pWork) {
    pEntry[0x13] = 2;
    pEntry[0x17] = 0x6A;
    pEntry[0x14] = pWork->r;
    pEntry[0x15] = pWork->g;
    pEntry[0x16] = pWork->b;
    *(BattleLongVector*)(pEntry + 0x1C) = *(BattleLongVector*)(pEntry + 0x10);
}
void BattleEffectAddDotPrim(u8* pEntry, u8* pOt) {
    s32 unused[2];
    u8* pPrim;
    s32 otz;

    pPrim = pEntry + 0x10 + g_BattleDrawBufferIndex * 0xC;
    otz = RotTransPers((SVECTOR*)pEntry, (long*)(pPrim + 8), (long*)unused, (long*)unused);
    otz = otz >> 2;
    AddPrimTile16(pOt + otz * 4, (u32)pPrim);
}
void BattleEffectComputeCenterPosition(u8* pWork, u8* pEntry) {
    *(SVECTOR*)pEntry = *(SVECTOR*)(pWork + 0x1C);
}
void BattleEffectComputeRandomRotatedPosition(BattleEffect* pWork, s16* pOut) {
    SVECTOR vec;
    VECTOR rotated;

    vec.vx = rand() % pWork->rangeX - pWork->halfRangeX;
    vec.vy = rand() % pWork->rangeY - pWork->halfRangeY;
    vec.vz = rand() % pWork->rangeZ - pWork->halfRangeZ;
    ApplyRotMatrix(&vec, &rotated);
    pOut[0] = pWork->centerX + rotated.vx;
    pOut[1] = pWork->centerY + rotated.vy;
    pOut[2] = pWork->centerZ + rotated.vz;
}

void BattleEffectComputeRandomBoxPosition(BattleEffect* pWork, s16* pOut) {
    pOut[0] = pWork->centerX + rand() % pWork->rangeX - pWork->halfRangeX;
    pOut[1] = pWork->centerY + rand() % pWork->rangeY - pWork->halfRangeY;
    pOut[2] = pWork->centerZ + rand() % pWork->rangeZ - pWork->halfRangeZ;
}

void BattleEffectComputeRandomFlatPosition(BattleEffect* pWork, s16* pOut) {
    SVECTOR vec;
    VECTOR rotated;

    vec.vx = rand() % pWork->rangeX - pWork->halfRangeX;
    vec.vy = 0;
    vec.vz = rand() % pWork->rangeZ - pWork->halfRangeZ;
    ApplyRotMatrix(&vec, &rotated);
    pOut[0] = pWork->centerX + rotated.vx;
    pOut[1] = pWork->centerY + rotated.vy;
    pOut[2] = pWork->centerZ + rotated.vz;
}
void BattleEffectComputeRandomEllipsePosition(BattleEffect* pWork, s16* pOut) {
    s32 angle;
    s32 rnd;
    SVECTOR vec;
    VECTOR rotated;

    angle = rand();
    rnd = rand();
    vec.vx = rcos(angle) * (rnd % pWork->rangeX) >> 13;
    vec.vy = 0;
    vec.vz = rsin(angle) * (rnd % pWork->rangeZ) >> 13;
    ApplyRotMatrix(&vec, &rotated);
    pOut[0] = pWork->centerX + rotated.vx;
    pOut[1] = pWork->centerY + rotated.vy;
    pOut[2] = pWork->centerZ + rotated.vz;
}
void BattleEffectComputeAngledEllipsePosition(BattleEffect* pWork, s16* pOut, s32 angle) {
    SVECTOR vec;
    VECTOR rotated;
    s32 rotAngle; // retail reads the incoming s2 without ever setting it

    vec.vx = rcos(rotAngle) * pWork->rangeX >> 12;
    vec.vy = rand() % pWork->rangeY - pWork->rangeY / 2;
    vec.vz = rsin(rotAngle) * pWork->rangeZ >> 12;
    ApplyRotMatrix(&vec, &rotated);
    pOut[0] = pWork->centerX + rotated.vx;
    pOut[1] = pWork->centerY + rotated.vy;
    pOut[2] = pWork->centerZ + rotated.vz;
}
BattleEffect* BattleEffectCreateWorkKind(s32 kindIndex, s32 spawnShape) {
    BattleEffect* pWork;
    BattleEffectKind* pKind;

    HeapSetCurrentContentType(0x15);
    pWork = (BattleEffect*)HeapAlloc(0x7C, 0);
    pWork->rangeX = 0x1000;
    pWork->rangeY = 0x1000;
    pWork->rangeZ = 0x1000;
    pWork->angleRange = 1;
    pWork->updateKind = spawnShape;
    pWork->halveHeightLimit = 0;
    pWork->unk4 = 0;
    pWork->unk6 = 0;
    pWork->x = 0;
    pWork->y = 0;
    pWork->z = 0;
    pWork->rotX = 0;
    pWork->rotY = 0;
    pWork->rotZ = 0;
    pWork->extraRotX = 0;
    pWork->extraRotY = 0;
    pWork->extraRotZ = 0;
    pWork->gravity = 0;
    pWork->unk46 = 0;
    pWork->depthBase = 0x100;
    pWork->depthRange = 0x100;
    pWork->halfRangeX = (s16)pWork->rangeX / 2;
    pWork->halfRangeY = (s16)pWork->rangeY / 2;
    pWork->halfRangeZ = (s16)pWork->rangeZ / 2;
    pWork->pComputeSpawnPosition = g_BattleEffectSpawnPositionTable[(s16)spawnShape];
    pWork->pHalveEntryCountIfBelow = g_BattleEffectHalveEntryCountFn[0];
    pWork->pEntries = NULL;
    pWork->kindIndex = kindIndex;
    pWork->unk64 = 0;
    pWork->entryLife = 100;
    pWork->r = 0xFF;
    pWork->g = 0xFF;
    pWork->b = 0xFF;
    pWork->unk68 = 0;
    pKind = &g_BattleEffectKindTable[pWork->kindIndex];
    pWork->entrySize = pKind->entrySize;
    pWork->pResetEntry = pKind->pResetEntry;
    pWork->pDrawEntry = pKind->pDrawEntry;
    pWork->pInitEntry = pKind->pInitEntry;
    return pWork;
}
/* Header every battle-effect entry starts with. An entry is pWork->entrySize bytes
   long (the kind table's size), so the walk keeps a byte cursor and casts; indexing
   it (pEntries + i * entrySize) makes gcc emit a mult loop (36%).  The first
   eight bytes are also the SVECTOR the particle code transforms. */
typedef struct {
    /* 0x00 */ s16 x;
    /* 0x02 */ s16 y;
    /* 0x04 */ s16 z;
    /* 0x06 */ s16 life;
    /* 0x08 */ s16 vx;
    /* 0x0A */ s16 vy;
    /* 0x0C */ s16 vz;
} BattleEffectParticle; // Size: 0xE (known extent)

void BattleEffectClearEntrySlots(BattleEffect* pWork) {
    u8* pEntry;
    s32 i;

    pEntry = pWork->pEntries;
    for (i = 0; i < pWork->count; i++) {
        ((BattleEffectParticle*)pEntry)->life = 0;
        pEntry += pWork->entrySize;
    }
}

void BattleEffectAllocEntries(BattleEffect* pWork, s32 count) {
    u8* pEntry;
    void (*pInitEntry)(u8*, BattleEffect*);
    s32 i;

    if (pWork->pEntries != NULL) {
        HeapDelayedFree(pWork->pEntries, 3);
    }
    pWork->count = count;
    HeapSetCurrentContentType(0x14);
    pEntry = (pWork->pEntries = HeapAlloc(pWork->entrySize * pWork->count, 0));
    pInitEntry = pWork->pInitEntry;
    for (i = 0; i < pWork->count; i++) {
        pInitEntry(pEntry, pWork);
        ((BattleEffectParticle*)pEntry)->life = 0;
        pEntry += pWork->entrySize;
    }
}
// Spawns up to count effect entries in the free slots: each gets a random direction inside
// the work's angle and depth ranges, turned into the effect's frame, then the two callbacks.
void BattleEffectSpawnEntries(BattleEffect* pWork, MATRIX* pMat, s32 count) {
    SVECTOR vec;
    SVECTOR dir;
    MATRIX rotBase;
    MATRIX mat;
    MATRIX rotExtra;
    void (*pResetEntry)(u8*);
    void (*pComputeSpawnPosition)(BattleEffect*, u8*);
    s32 remaining;
    s32 i;
    s32 angle;
    s32 rnd;
    s32 scale;
    u8* pEntry;

    pResetEntry = (void (*)(u8*))pWork->pResetEntry;
    pComputeSpawnPosition = (void (*)(BattleEffect*, u8*))pWork->pComputeSpawnPosition;
    mat = *pMat;
    pWork->centerX = pWork->x + pMat->t[0];
    pWork->centerY = pWork->y + pMat->t[1];
    pWork->centerZ = pWork->z + pMat->t[2];
    RotMatrix((SVECTOR*)&pWork->rotX, &rotBase);
    MulMatrix(&mat, &rotBase);
    RotMatrix((SVECTOR*)&pWork->extraRotX, &rotExtra);
    MulMatrix(&rotExtra, &mat);
    SetRotMatrix(&rotExtra);
    pEntry = pWork->pEntries;
    remaining = count;
    for (i = 0; i < pWork->count; i++) {
        if (*(s16*)(pEntry + 6) == 0) {
            remaining--;
            if (remaining == -1) {
                break;
            }
            angle = rand() % pWork->angleRange;
            rnd = rand();
            vec.vy = -rsin(angle);
            scale = rcos(angle);
            vec.vx = rcos(rnd) * scale >> 12;
            vec.vz = rsin(rnd) * scale >> 12;
            rnd = pWork->depthBase + rand() % pWork->depthRange;
            gte_ldv0(&vec);
            gte_mvmva(1, 0, 0, 3, 0);
            gte_stsv_t4(&dir);
            gte_lddp(rnd);
            gte_ldsv_t4(&dir);
            gte_nop();
            gte_nop();
            gte_gpf12_b();
            gte_stsv_t4((SVECTOR*)(pEntry + 8));
        }
        pEntry += pWork->entrySize;
    }
    SetRotMatrix(&mat);
    pEntry = pWork->pEntries;
    remaining = count;
    for (i = 0; i < pWork->count; i++) {
        if (*(s16*)(pEntry + 6) == 0) {
            remaining--;
            if (remaining == -1) {
                break;
            }
            pComputeSpawnPosition(pWork, pEntry);
            *(s16*)(pEntry + 6) = pWork->entryLife;
            pResetEntry(pEntry);
        }
        pEntry += pWork->entrySize;
    }
}
void BattleEffectHalveEntryCountIfBelow(BattleEffect* pWork) {
    s32 limit;

    if (pWork->count > 0) {
        limit = pWork->halveHeightLimit;
        if (BattleGetFloorHeightAtPosition(pWork, 0) < limit) {
            pWork->count = -pWork->count / 2;
        }
    }
}
void BattleEffectHalveEntryCount(BattleEffect* pWork) {
    s32 count;

    if (pWork->halveHeightLimit > 0) {
        count = -pWork->count / 2;
        pWork->count = count;
        count = (s16)count;
        if (count < 0) {
            count = -count;
        }
        if (count < 8) {
            pWork->unk6 = 0;
        }
    }
}
void BattleEffectUpdateEntries(BattleEffect* pWork, u8* pOt, MATRIX* pMat) {
    u8 pad[0x28]; // unused; reproduces the original's 0x28 bytes behind the frame
    s32 i;
    s32 bounceVy;
    u8* pCursor;
    BattleEffectParticle* pEntry;
    void (*pDrawEntry)(u8*, u8*);

    g_BattleTrailVertScratch = (SVECTOR*)0x1F800000;
    g_BattleScratchViewOrigin = (SVECTOR*)0x1F800030;
    g_BattleScratchViewOrigin->vx = g_BattleViewOrigin.vx;
    g_BattleScratchViewOrigin->vy = g_BattleViewOriginY.vx;
    g_BattleScratchViewOrigin->vz = g_BattleViewOrigin.vz;
    pCursor = pWork->pEntries;
    pDrawEntry = (void (*)(u8*, u8*))pWork->pDrawEntry;
    for (i = 0; i < pWork->count; i++) {
        pEntry = (BattleEffectParticle*)pCursor;
        if (pEntry->life != 0) {
            pEntry->life = pEntry->life - 1;
            pEntry->vy += pWork->gravity;
            pEntry->x += pEntry->vx;
            pEntry->y += pEntry->vy;
            pEntry->z += pEntry->vz;
            if (pEntry->y > 0) {
                bounceVy = -pEntry->vy * 2 / 3;
                pEntry->vy = bounceVy;
                bounceVy = (s16)bounceVy;
                if (bounceVy < 0) {
                    bounceVy = -bounceVy;
                }
                if (bounceVy < 4) {
                    pEntry->life = 0;
                }
            }
            pDrawEntry(pCursor, pOt);
        }
        pCursor += pWork->entrySize;
    }
    (void)pad;
}
/* One model part, as far as the effect code needs it: parts are placed by the
   matrix they carry at 0x4C. */
typedef struct {
    /* 0x00 */ u8 pad00[0x4C];
    /* 0x4C */ MATRIX matrix;
} BattleEffectPart; // Size: 0x6C

typedef struct {
    /* 0x0 */ u8 pad0[0x4];
    /* 0x4 */ BattleEffectPart** pParts;
} BattleEffectPartTable; // Size: 0x8

/* An object the effect is attached to: the model whose part table +0x4 holds. */
typedef struct {
    /* 0x0 */ u8 pad0[0x4];
    /* 0x4 */ BattleEffectPartTable* pModel;
} BattleEffectObject; // Size: 0x8

void BattleEffectCopyObjectMatrix(BattleEffectObject* pObject, s16 index, MATRIX* pMat) {
    MATRIX unused; // reproduces the original 0x20 byte stack frame

    *pMat = pObject->pModel->pParts[index]->matrix;
    (void)unused;
}
void BattleEffectCreateWork(void) {
    s16 initValue;
    BattleEffect* pWork;

    pWork = BattleEffectCreateWorkKind(1, NULL);
    pWork->r = 0xFF;
    pWork->g = 0xA0;
    pWork->b = 0x70;
    BattleEffectAllocEntries(pWork, 0x100);
    initValue = (pWork->gravity = 4);
    pWork->depthRange = pWork->angleRange = 0x60;
    pWork->depthBase = initValue;
    pWork->unk68 = 0;
    pWork->entryLife = 32;
    g_BattleEffectWork = (s32)pWork;
}
void BattleEffectSetSpawnTimer(s32 ticks) {
    g_BattleEffectSpawnTimer = ticks;
}

void BattleEffectUpdate(u8* pOt, u8* pObject, MATRIX* pMat, BattleLongVector* pPos) {
    MATRIX matRotation;
    MATRIX matPart;
    BattleEffect* pWork;

    pWork = (BattleEffect*)g_BattleEffectWork;
    if (g_BattleEffectSpawnTimer >= 16) {
        BattleEffectCopyObjectMatrix((BattleEffectObject*)pObject, 0x27, &matPart);
        MatrixNormal(&matPart, &matRotation);
        matRotation.t[2] = 0;
        matRotation.t[1] = 0;
        matRotation.t[0] = 0;
        pWork->x = pPos->x;
        pWork->y = pPos->y;
        pWork->z = pPos->z;
        pWork->extraRotX = 0;
        pWork->extraRotY = 0;
        pWork->extraRotZ = 0;
        pWork->rotX = 0;
        pWork->rotY = 0;
        pWork->rotZ = BATTLE_ANGLE_HALF_TURN;
        BattleEffectSpawnEntries(pWork, &matRotation, g_BattleEffectSpawnTimer >> 4);
        g_BattleEffectSpawnTimer -= 4;
    }
    gte_SetTransRotMatrix_gpr(pMat);
    BattleEffectUpdateEntries(pWork, pOt, pMat);
}
/* Hand-written assembly: IR1-IR3 go through $t0-$t2, one into the jr delay slot, with $v0/$v1/$a3 free. */
INCLUDE_ASM("asm/battling/nonmatchings/main/misc16", BattleEffectRotateVectorByDepth);
/* Takes a point and an ordering table: links a 3-word primitive into the table by GTE depth and
   stores the GTE screen position in it, but never projects the point. Nothing calls it.
   Retail's code is not compiler output: the GTE sequence at 0x8008DEC4 is
   lwc2 $0/lwc2 $1 then two nops and straight to swc2 $14 - there is no RTPS
   command word in the disc bytes (disc/battling.bin 0x1E3DC and 0x1E3E0 are
   literally 00000000) - and $v0 = (g_BattleDrawBufferIndex << 4) + 0x10 at
   0x8008DEB4 is overwritten by sp+0x10 before it is used, so pObj ends up as
   pArg0 + (the stack address of the local vector).  A source line can produce
   neither, so no C body reproduces these bytes.  Left as INCLUDE_ASM. */
INCLUDE_ASM("asm/battling/nonmatchings/main/misc16", BattleEffectAddPointPrim);

void BattleEffectClearResourcePointers(void) {
    g_BattleEffectImage = 0;
    g_BattleEffectGrid = 0;
    g_BattleEffectGridNext = 0;
}

void BattleEffectInitResources(void) {
    s32 i;
    RECT rect;
    s16* pCell;
    s16* pNextCell;

    if (g_BattleEffectImage == 0) {
        g_BattleEffectImage = (s32)HeapAlloc(0x1500, 1);
        g_BattleEffectGrid = (s32)HeapAlloc(0x2BC0, 1);
        g_BattleEffectGridNext = (s32)HeapAlloc(0x2BC0, 1);
    }
    pCell = (s16*)(g_BattleEffectGrid + 0x2AE0);
    pNextCell = (s16*)(g_BattleEffectGridNext + 0x2AE0);
    for (i = 0x1570; i != -1; i--) {
        *pNextCell = 0;
        *pCell = 0;
        pCell--;
        pNextCell--;
    }
    for (i = 0; i < 0x1500; i++) {
        ((u8*)g_BattleEffectImage)[i] = 0;
    }
    for (i = 0; i < BATTLE_EFFECT_CLUT_ENTRY_COUNT; i++) {
        g_BattleEffectClut[i] |= 0x8000;
    }
    rect.x = 0;
    rect.y = 0x1FD;
    rect.w = 0xFF;
    rect.h = 1;
    LoadImage(&rect, (u_long*)g_BattleEffectClut);
}
void BattleEffectFreeResources(void) {
    if (g_BattleEffectImage != 0) {
        HeapDelayedFree((u8*)g_BattleEffectImage, 2);
        HeapDelayedFree((u8*)g_BattleEffectGrid, 2);
        HeapDelayedFree((u8*)g_BattleEffectGridNext, 2);
        g_BattleEffectImage = 0;
        g_BattleEffectGrid = 0;
        g_BattleEffectGridNext = 0;
    }
}
void BattleEffectCopyBuffers(void) {
    s32* pSrc;
    s32* pWordDst;
    u8* pByteDst;
    s32 cell;
    s32 i;

    pByteDst = (u8*)g_BattleEffectImage;
    pWordDst = (s32*)g_BattleEffectGrid;
    pSrc = (s32*)g_BattleEffectGridNext;
    for (i = 0xA7F; i != -1; i--) {
        cell = *pSrc++;
        *pWordDst++ = cell;
        *pByteDst++ = cell;
        *pByteDst++ = cell >> 16;
    }
}
