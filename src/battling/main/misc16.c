#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"
#include "system/memory.h"
#include "battling/effect.h"
#include "battling/model.h"
#include "psyq/rand.h"
#include "battling/heap.h"


// Palette entries g_BattleEffectClut holds.
#define BATTLE_EFFECT_CLUT_ENTRY_COUNT 0x100


extern BattleEffect* g_BattleEffectWork;
extern s32 g_BattleEffectSpawnTimer;
extern s32 g_BattleEffectGrid;
extern s32 g_BattleEffectGridNext;

extern u8 g_BattleDrawBufferIndex;

extern u16 g_BattleEffectClut[];


extern VECTOR g_BattleViewOrigin;


BattleEffect* BattleEffectCreateWorkKind(s32 arg0, s32 arg1);
void BattleEffectUpdateEntries(BattleEffect* pWork, u8* pArg1, MATRIX* pMat);
void BattleEffectSpawnEntries(BattleEffect* pWork, MATRIX* pMat, s32 count);

void BattleEffectNoop(void) {
}

typedef struct {
    /* 0x0 */ void (*pInitEntry)(BattleEffectEntry*, BattleEffect*);
    /* 0x4 */ void (*pResetEntry)(BattleEffectEntry*);
    /* 0x8 */ void (*pDrawEntry)(BattleEffectEntry*, u8*);
    /* 0xC */ s32 entrySize;
} BattleEffectKind; // Size: 0x10
// .data
// One per primitive an effect can be made of.
BattleEffectKind g_BattleEffectKindTable[5] = {
    {
        (void (*)(BattleEffectEntry*, BattleEffect*))BattleInitQuad4Prim,
        (void (*)(BattleEffectEntry*))BattleResetQuad4Verts,
        (void (*)(BattleEffectEntry*, u8*))BattleAddQuad4Prim,
        sizeof(BattleEffectQuadTrail),
    },
    {
        (void (*)(BattleEffectEntry*, BattleEffect*))BattleInitTri3Prim,
        (void (*)(BattleEffectEntry*))BattleResetTri3Verts,
        (void (*)(BattleEffectEntry*, u8*))BattleAddTri3Prim,
        sizeof(BattleEffectTriTrail),
    },
    {
        (void (*)(BattleEffectEntry*, BattleEffect*))BattleInitLine2Prim,
        (void (*)(BattleEffectEntry*))BattleResetLine2Verts,
        (void (*)(BattleEffectEntry*, u8*))BattleAddLine2Prim,
        sizeof(BattleEffectLineTrail),
    },
    {
        (void (*)(BattleEffectEntry*, BattleEffect*))BattleInitSpritePrim,
        (void (*)(BattleEffectEntry*))BattleNoOpVertexShift,
        (void (*)(BattleEffectEntry*, u8*))BattleAddSpritePrim,
        sizeof(BattleEffectSprite),
    },
    {
        (void (*)(BattleEffectEntry*, BattleEffect*))BattleEffectInitDotEntry,
        (void (*)(BattleEffectEntry*))BattleEffectNoop,
        (void (*)(BattleEffectEntry*, u8*))BattleEffectAddDotPrim,
        sizeof(BattleEffectDot),
    },
};
// One per spawn shape.
void (*g_BattleEffectSpawnPositionTable[6])(BattleEffect*, BattleEffectEntry*) = {
    (void (*)(BattleEffect*, BattleEffectEntry*))BattleEffectComputeCenterPosition,
    (void (*)(BattleEffect*, BattleEffectEntry*))BattleEffectComputeRandomFlatPosition,
    (void (*)(BattleEffect*, BattleEffectEntry*))BattleEffectComputeRandomRotatedPosition,
    (void (*)(BattleEffect*, BattleEffectEntry*))BattleEffectComputeRandomEllipsePosition,
    (void (*)(BattleEffect*, BattleEffectEntry*))BattleEffectComputeAngledEllipsePosition,
    (void (*)(BattleEffect*, BattleEffectEntry*))BattleEffectComputeRandomBoxPosition,
};
void (*g_BattleEffectHalveEntryCountFn[1])(BattleEffect*) = {BattleEffectHalveEntryCountIfBelow};

void BattleEffectInitDotEntry(BattleEffectDot* pDot, BattleEffect* pWork) {
    setlen(&pDot->prim[0], 2);
    pDot->prim[0].code = 0x6A;
    pDot->prim[0].r0 = pWork->r;
    pDot->prim[0].g0 = pWork->g;
    pDot->prim[0].b0 = pWork->b;
    pDot->prim[1] = pDot->prim[0];
}
void BattleEffectAddDotPrim(BattleEffectDot* pDot, u8* pOt) {
    s32 unused[2];
    TILE_1* pPrim;
    s32 otz;

    pPrim = &pDot->prim[g_BattleDrawBufferIndex];
    otz = RotTransPers((SVECTOR*)&pDot->entry.x, (long*)&pPrim->x0, (long*)unused, (long*)unused);
    otz = otz >> 2;
    AddPrimTile16(pOt + otz * 4, pPrim);
}
void BattleEffectComputeCenterPosition(BattleEffect* pWork, BattleEffectEntry* pEntry) {
    *(SVECTOR*)&pEntry->x = pWork->center;
}
void BattleEffectComputeRandomRotatedPosition(BattleEffect* pWork, BattleEffectEntry* pEntry) {
    SVECTOR vec;
    VECTOR rotated;

    vec.vx = rand() % pWork->range.vx - pWork->halfRange.vx;
    vec.vy = rand() % pWork->range.vy - pWork->halfRange.vy;
    vec.vz = rand() % pWork->range.vz - pWork->halfRange.vz;
    ApplyRotMatrix(&vec, &rotated);
    pEntry->x = pWork->center.vx + rotated.vx;
    pEntry->y = pWork->center.vy + rotated.vy;
    pEntry->z = pWork->center.vz + rotated.vz;
}

void BattleEffectComputeRandomBoxPosition(BattleEffect* pWork, BattleEffectEntry* pEntry) {
    pEntry->x = pWork->center.vx + rand() % pWork->range.vx - pWork->halfRange.vx;
    pEntry->y = pWork->center.vy + rand() % pWork->range.vy - pWork->halfRange.vy;
    pEntry->z = pWork->center.vz + rand() % pWork->range.vz - pWork->halfRange.vz;
}

void BattleEffectComputeRandomFlatPosition(BattleEffect* pWork, BattleEffectEntry* pEntry) {
    SVECTOR vec;
    VECTOR rotated;

    vec.vx = rand() % pWork->range.vx - pWork->halfRange.vx;
    vec.vy = 0;
    vec.vz = rand() % pWork->range.vz - pWork->halfRange.vz;
    ApplyRotMatrix(&vec, &rotated);
    pEntry->x = pWork->center.vx + rotated.vx;
    pEntry->y = pWork->center.vy + rotated.vy;
    pEntry->z = pWork->center.vz + rotated.vz;
}
void BattleEffectComputeRandomEllipsePosition(BattleEffect* pWork, BattleEffectEntry* pEntry) {
    s32 angle;
    s32 rnd;
    SVECTOR vec;
    VECTOR rotated;

    angle = rand();
    rnd = rand();
    vec.vx = rcos(angle) * (rnd % pWork->range.vx) >> 13;
    vec.vy = 0;
    vec.vz = rsin(angle) * (rnd % pWork->range.vz) >> 13;
    ApplyRotMatrix(&vec, &rotated);
    pEntry->x = pWork->center.vx + rotated.vx;
    pEntry->y = pWork->center.vy + rotated.vy;
    pEntry->z = pWork->center.vz + rotated.vz;
}
void BattleEffectComputeAngledEllipsePosition(BattleEffect* pWork, BattleEffectEntry* pEntry, s32 angle) {
    SVECTOR vec;
    VECTOR rotated;
    s32 rotAngle; // retail reads the incoming s2 without ever setting it

    vec.vx = rcos(rotAngle) * pWork->range.vx >> 12;
    vec.vy = rand() % pWork->range.vy - pWork->range.vy / 2;
    vec.vz = rsin(rotAngle) * pWork->range.vz >> 12;
    ApplyRotMatrix(&vec, &rotated);
    pEntry->x = pWork->center.vx + rotated.vx;
    pEntry->y = pWork->center.vy + rotated.vy;
    pEntry->z = pWork->center.vz + rotated.vz;
}
BattleEffect* BattleEffectCreateWorkKind(s32 kindIndex, s32 spawnShape) {
    BattleEffect* pWork;
    BattleEffectKind* pKind;

    HeapSetCurrentContentType(BATTLE_HEAP_PT_SRC);
    pWork = HeapAlloc(sizeof(BattleEffect), 0);
    pWork->range.vx = 0x1000;
    pWork->range.vy = 0x1000;
    pWork->range.vz = 0x1000;
    pWork->angleRange = 1;
    pWork->updateKind = spawnShape;
    pWork->halveHeightLimit = 0;
    pWork->unk4 = 0;
    pWork->unk6 = 0;
    pWork->position.vx = 0;
    pWork->position.vy = 0;
    pWork->position.vz = 0;
    pWork->rotation.vx = 0;
    pWork->rotation.vy = 0;
    pWork->rotation.vz = 0;
    pWork->extraRotation.vx = 0;
    pWork->extraRotation.vy = 0;
    pWork->extraRotation.vz = 0;
    pWork->gravity = 0;
    pWork->unk46 = 0;
    pWork->depthBase = 0x100;
    pWork->depthRange = 0x100;
    pWork->halfRange.vx = pWork->range.vx / 2;
    pWork->halfRange.vy = pWork->range.vy / 2;
    pWork->halfRange.vz = pWork->range.vz / 2;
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

void BattleEffectClearEntrySlots(BattleEffect* pWork) {
    BattleEffectEntry* pEntry;
    s32 i;

    pEntry = pWork->pEntries;
    for (i = 0; i < pWork->count; i++) {
        pEntry->life = 0;
        pEntry = (BattleEffectEntry*)((u8*)pEntry + pWork->entrySize);
    }
}

void BattleEffectAllocEntries(BattleEffect* pWork, s32 count) {
    BattleEffectEntry* pEntry;
    void (*pInitEntry)(BattleEffectEntry*, BattleEffect*);
    s32 i;

    if (pWork->pEntries != NULL) {
        HeapDelayedFree(pWork->pEntries, 3);
    }
    pWork->count = count;
    HeapSetCurrentContentType(BATTLE_HEAP_PARTICLE);
    pEntry = (pWork->pEntries = HeapAlloc(pWork->entrySize * pWork->count, 0));
    pInitEntry = pWork->pInitEntry;
    for (i = 0; i < pWork->count; i++) {
        pInitEntry(pEntry, pWork);
        pEntry->life = 0;
        pEntry = (BattleEffectEntry*)((u8*)pEntry + pWork->entrySize);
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
    void (*pResetEntry)(BattleEffectEntry*);
    void (*pComputeSpawnPosition)(BattleEffect*, BattleEffectEntry*);
    s32 remaining;
    s32 i;
    s32 angle;
    s32 rnd;
    s32 scale;
    BattleEffectEntry* pEntry;

    pResetEntry = pWork->pResetEntry;
    pComputeSpawnPosition = pWork->pComputeSpawnPosition;
    mat = *pMat;
    pWork->center.vx = pWork->position.vx + pMat->t[0];
    pWork->center.vy = pWork->position.vy + pMat->t[1];
    pWork->center.vz = pWork->position.vz + pMat->t[2];
    RotMatrix(&pWork->rotation, &rotBase);
    MulMatrix(&mat, &rotBase);
    RotMatrix(&pWork->extraRotation, &rotExtra);
    MulMatrix(&rotExtra, &mat);
    SetRotMatrix(&rotExtra);
    pEntry = pWork->pEntries;
    remaining = count;
    for (i = 0; i < pWork->count; i++) {
        if (pEntry->life == 0) {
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
            gte_stsv_t4(&pEntry->velocity);
        }
        pEntry = (BattleEffectEntry*)((u8*)pEntry + pWork->entrySize);
    }
    SetRotMatrix(&mat);
    pEntry = pWork->pEntries;
    remaining = count;
    for (i = 0; i < pWork->count; i++) {
        if (pEntry->life == 0) {
            remaining--;
            if (remaining == -1) {
                break;
            }
            pComputeSpawnPosition(pWork, pEntry);
            pEntry->life = pWork->entryLife;
            pResetEntry(pEntry);
        }
        pEntry = (BattleEffectEntry*)((u8*)pEntry + pWork->entrySize);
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
    BattleEffectEntry* pEntry;
    void (*pDrawEntry)(BattleEffectEntry*, u8*);

    g_BattleTrailVertScratch = (SVECTOR*)0x1F800000;
    g_BattleScratchViewOrigin = (SVECTOR*)0x1F800030;
    g_BattleScratchViewOrigin->vx = g_BattleViewOrigin.vx;
    g_BattleScratchViewOrigin->vy = g_BattleViewOrigin.vy;
    g_BattleScratchViewOrigin->vz = g_BattleViewOrigin.vz;
    pEntry = pWork->pEntries;
    pDrawEntry = pWork->pDrawEntry;
    for (i = 0; i < pWork->count; i++) {
        if (pEntry->life != 0) {
            pEntry->life = pEntry->life - 1;
            pEntry->velocity.vy += pWork->gravity;
            pEntry->x += pEntry->velocity.vx;
            pEntry->y += pEntry->velocity.vy;
            pEntry->z += pEntry->velocity.vz;
            if (pEntry->y > 0) {
                bounceVy = -pEntry->velocity.vy * 2 / 3;
                pEntry->velocity.vy = bounceVy;
                bounceVy = (s16)bounceVy;
                if (bounceVy < 0) {
                    bounceVy = -bounceVy;
                }
                if (bounceVy < 4) {
                    pEntry->life = 0;
                }
            }
            pDrawEntry(pEntry, pOt);
        }
        pEntry = (BattleEffectEntry*)((u8*)pEntry + pWork->entrySize);
    }
    (void)pad;
}

void BattleEffectCopyObjectMatrix(BattleModelNode* pObject, s16 index, MATRIX* pMat) {
    MATRIX unused; // reproduces the original 0x20 byte stack frame

    *pMat = pObject->payload.pModel->pNodes[index]->rotMatrix;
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
    g_BattleEffectWork = pWork;
}
void BattleEffectSetSpawnTimer(s32 ticks) {
    g_BattleEffectSpawnTimer = ticks;
}

void BattleEffectUpdate(u8* pOt, BattleModelNode* pObject, MATRIX* pMat, VECTOR* pPos) {
    MATRIX matRotation;
    MATRIX matPart;
    BattleEffect* pWork;

    pWork = g_BattleEffectWork;
    if (g_BattleEffectSpawnTimer >= 16) {
        BattleEffectCopyObjectMatrix(pObject, 0x27, &matPart);
        MatrixNormal(&matPart, &matRotation);
        matRotation.t[2] = 0;
        matRotation.t[1] = 0;
        matRotation.t[0] = 0;
        pWork->position.vx = pPos->vx;
        pWork->position.vy = pPos->vy;
        pWork->position.vz = pPos->vz;
        pWork->extraRotation.vx = 0;
        pWork->extraRotation.vy = 0;
        pWork->extraRotation.vz = 0;
        pWork->rotation.vx = 0;
        pWork->rotation.vy = 0;
        pWork->rotation.vz = BATTLE_ANGLE_HALF_TURN;
        BattleEffectSpawnEntries(pWork, &matRotation, g_BattleEffectSpawnTimer >> 4);
        g_BattleEffectSpawnTimer -= 4;
    }
    gte_SetTransRotMatrix_gpr(pMat);
    BattleEffectUpdateEntries(pWork, pOt, pMat);
}
// Neither of the next two is called.
ASM_SOURCE("src/battling/main/misc16", BattleEffectRotateVectorByDepth);
ASM_SOURCE("src/battling/main/misc16", BattleEffectAddPointPrim);

void BattleEffectClearResourcePointers(void) {
    g_BattleEffectImage = NULL;
    g_BattleEffectGrid = 0;
    g_BattleEffectGridNext = 0;
}

void BattleEffectInitResources(void) {
    s32 i;
    RECT rect;
    s16* pCell;
    s16* pNextCell;

    if (g_BattleEffectImage == NULL) {
        g_BattleEffectImage = HeapAlloc(0x1500, 1);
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
    if (g_BattleEffectImage != NULL) {
        HeapDelayedFree(g_BattleEffectImage, 2);
        HeapDelayedFree((u8*)g_BattleEffectGrid, 2);
        HeapDelayedFree((u8*)g_BattleEffectGridNext, 2);
        g_BattleEffectImage = NULL;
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
