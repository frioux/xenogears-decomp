#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/model.h"

// .bss/.sdata of the overlay (supplied by splat's asm segments)
extern u8 g_BattleDrawBufferIndex;
extern u32 g_BattleDrawBufferColor[];
extern s32 g_BattleBackColorEnabled;
extern s32 g_BattleTimerStartCount;
extern u32 g_BattleCurrentOrderingTable;
extern s32 g_GfxOTDepthShift;
extern s32 g_ModelRenderTestFlags;
extern s32 g_BattlePendingDisplayWork;
extern s32 g_BattleDebugSavedSp;
extern s32 g_BattleDebugSavedArg;
extern s32 g_BattleEntryColorChanged;
extern u8 *g_BattleRootOrderingTable;
extern RECT *g_BattleDrawSlot;

extern void func_80030A30(s32 index, void *pLight);
extern u32 GetGp(void);
extern void func_8008BB3C(void *pCtx);

typedef struct {
    /* 0x00 */ u32 unk0;
    /* 0x04 */ u32 color; // the draw-buffer colour word BattleSetEntryColor copies into every entry
    /* 0x08 */ u8 unk8[4];
    /* 0x0C */ s16 unkC;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ s16 unk10;
    /* 0x12 */ u16 pad12;
} Misc14Entry; // Size: 0x14

void BattleEnableBackColor(void) {
    g_BattleBackColorEnabled = 1;
}

void BattleDisableBackColor(void) {
    g_BattleBackColorEnabled = 0;
}

extern void ModelRenderPacket(void *pPart, void *pPacket, u_long *pOT, s32 flags);

// One drawn model part (the record src/battling/main/misc13.c declares as
// Misc13ModelPart): the part's flags and colours, the packet area to fill for
// each draw buffer, and the model part itself.
typedef struct {
    /* 0x00 */ u32 flags;
    /* 0x04 */ s32 renderMode;
    /* 0x08 */ u8* pPacket[2]; // packet area, one per draw buffer
    /* 0x10 */ s32 unk10;
    /* 0x14 */ ModelPart* pModelPart;
    /* 0x18 */ u8 r;
    /* 0x19 */ u8 g;
    /* 0x1A */ u8 b;
    /* 0x1B */ u8 pad1B;
    /* 0x1C */ s32 unk1C;
} Misc14ModelPart; // Size: 0x20

void BattleRenderActorModel(Misc14ModelPart *pPart) {
    g_ModelRenderTestFlags = 0;
    if (g_BattleBackColorEnabled != 0) {
        if (pPart->flags & 0x10) {
            gte_SetBackColor(pPart->r, pPart->g, pPart->b);
        } else {
            gte_SetBackColor(0x40, 0x40, 0x40);
        }
    }
    ModelRenderPacket(pPart->pModelPart, pPart->pPacket[g_BattleDrawBufferIndex], (u_long *)g_BattleCurrentOrderingTable, pPart->renderMode);
}

// The colour word BattleSetColorIfChanged copies in one move; the fourth byte
// of the destination word is the prim code and is written separately.
typedef struct {
    u8 b[4];
} Misc14Quad; // Size: 0x4

void BattleSetColorIfChanged(u8 *pSrc) {
    u8 *pDst = (u8 *)&g_BattleDrawBufferColor[g_BattleDrawBufferIndex];

    if (pSrc[0] == pDst[0] && pSrc[1] == pDst[1] && pSrc[2] == pDst[2]) {
        g_BattleEntryColorChanged = 0;
    } else {
        g_BattleEntryColorChanged = 1;
        *(Misc14Quad *)pDst = *(Misc14Quad *)pSrc;
        pDst[3] = 0x20;
    }
}

// The block a node composes its placement into, named by the node's 0x8C
// pointer: the rotation matrix the node builds at 0x4C and the two it is
// multiplied into, 0x6C first.
typedef struct {
    /* 0x00 */ u8 pad00[0x0C];
    /* 0x0C */ MATRIX localMatrix;
    /* 0x2C */ u8 pad2C[0x20];
    /* 0x4C */ MATRIX rotMatrix;
    /* 0x6C */ MATRIX worldMatrix;
} Misc14ModelMatrices; // Size: 0x8C

// A model node (the record src/battling/main/misc13.c declares as Misc13Node):
// a state tag, a payload whose type depends on the state, the matrices this
// unit composes every frame, the block they are composed into and two children.
typedef struct Misc14ModelNode {
    /* 0x00 */ s32 state;
    /* 0x04 */ void* pData;
    /* 0x08 */ void (*pUpdate)(void);
    /* 0x0C */ MATRIX localMatrix;
    /* 0x2C */ SVECTOR sourcePos;
    /* 0x34 */ VECTOR position;
    /* 0x44 */ SVECTOR rotation;
    /* 0x4C */ MATRIX rotMatrix;
    /* 0x6C */ MATRIX worldMatrix;
    /* 0x8C */ Misc14ModelMatrices* pMatrices;
    /* 0x90 */ struct Misc14ModelNode* pChildA;
    /* 0x94 */ struct Misc14ModelNode* pChildB;
} Misc14ModelNode; // Size: 0x9C

// The render record a state-5 payload points at (the record
// src/battling/main/misc15.c declares as RenderRecord): the vertex area and
// source data the shadow pass runs from, then one buffer of 0x14-byte entries
// per draw buffer, whose word at +0x4 carries the colour they are drawn with.
typedef struct {
    /* 0x00 */ undefined16 unk0;
    /* 0x02 */ s16 entryCount; // entries in each of the buffers at 0x10
    /* 0x04 */ u8 pad04[0x4];
    /* 0x08 */ u8* pVerts;
    /* 0x0C */ void* pData;
    /* 0x10 */ Misc14Entry* pEntries[2]; // one entry buffer per draw buffer
} Misc14RenderRecord; // Size: 0x18

typedef struct {
    /* 0x00 */ s32 type;
    /* 0x04 */ Misc14ModelMatrices* pMatrices;
    /* 0x08 */ u32 pad08;
    /* 0x0C */ Misc14RenderRecord* pRender;
} Misc14State5Data; // Size: 0x10

void BattleSetEntryColor(Misc14ModelNode *pNode) {
    s32 index = g_BattleDrawBufferIndex;
    Misc14RenderRecord *pRender = ((Misc14State5Data *)pNode->pData)->pRender;
    s32 count = pRender->entryCount;
    Misc14Entry *pEntry = pRender->pEntries[index];
    u32 value = g_BattleDrawBufferColor[index];

    while (--count != -1) {
        pEntry->color = value;
        pEntry++;
    }
}

extern s32 g_BattleMultiplyNodeMatrices;
// The three words the node's translation is offset by; src/battling/main/misc16.c
// declares them the same way (one global per word, read through .vx).
extern VECTOR g_BattleViewOrigin;
extern VECTOR g_BattleViewOriginY;
extern VECTOR g_BattleViewOriginZ;
extern void func_80030B14(MATRIX* pMatrix);
extern void func_800731F8(MATRIX* pMatrix, SVECTOR* pVector);
extern void BattleProjectShadowVerts(void* pSource, u8* pVerts);

void BattleUpdateNodeTree(Misc14ModelNode* pNode) {
    if (pNode->pUpdate != NULL) {
        pNode->pUpdate();
    }
    switch (pNode->state) {
    case 2:
        RotMatrix(&pNode->rotation, &pNode->localMatrix);
        if (g_BattleMultiplyNodeMatrices != 0) {
            MulMatrix0(&pNode->pMatrices->localMatrix, &pNode->localMatrix, &pNode->worldMatrix);
        } else {
            pNode->worldMatrix = pNode->localMatrix;
        }
        func_800731F8(&pNode->localMatrix, (SVECTOR*)((u8*)pNode->pData + 0x10));
        pNode->rotMatrix = pNode->localMatrix;
        pNode->rotMatrix.t[2] = 0;
        pNode->rotMatrix.t[1] = 0;
        pNode->rotMatrix.t[0] = 0;
        pNode->localMatrix.t[0] = pNode->position.vx - g_BattleViewOrigin.vx;
        pNode->localMatrix.t[1] = pNode->position.vy - g_BattleViewOriginY.vx;
        pNode->localMatrix.t[2] = pNode->position.vz - g_BattleViewOriginZ.vx;
        CompMatrix(&pNode->pMatrices->localMatrix, &pNode->localMatrix, &pNode->localMatrix);
        break;
    case 0:
    case 1:
        if (pNode->pMatrices != NULL) {
            pNode->position.vx = pNode->sourcePos.vx;
            pNode->position.vy = pNode->sourcePos.vy;
            pNode->position.vz = pNode->sourcePos.vz;
            RotMatrix(&pNode->rotation, &pNode->localMatrix);
            TransMatrix(&pNode->localMatrix, &pNode->position);
            MulMatrix0(&pNode->pMatrices->worldMatrix, &pNode->localMatrix, &pNode->worldMatrix);
            CompMatrix(&pNode->pMatrices->rotMatrix, &pNode->localMatrix, &pNode->rotMatrix);
            CompMatrix(&pNode->pMatrices->localMatrix, &pNode->localMatrix, &pNode->localMatrix);
        }
        if (pNode->state == 1 && (*(u32*)pNode->pData & 1) == 0) {
            func_80030B14(&pNode->worldMatrix);
            gte_SetRotMatrix_gpr(&pNode->localMatrix);
            BattleRenderActorModel(pNode->pData);
        }
        break;
    case 5:
        if (((Misc14State5Data*)pNode->pData)->type == 1) {
            pNode->localMatrix = ((Misc14State5Data*)pNode->pData)->pMatrices->rotMatrix;
            gte_SetRotMatrix_gpr(&pNode->localMatrix);
            if (g_BattleEntryColorChanged != 0) {
                BattleSetEntryColor(pNode);
            }
            BattleProjectShadowVerts(((Misc14State5Data*)pNode->pData)->pRender->pData,
                                     ((Misc14State5Data*)pNode->pData)->pRender->pVerts);
        }
        break;
    }
    if (pNode->pChildB != NULL) {
        BattleUpdateNodeTree(pNode->pChildB);
    }
    if (pNode->pChildA != NULL) {
        BattleUpdateNodeTree(pNode->pChildA);
    }
}

void BattleSetModelLights(Misc14ModelNode **pNodes) {
    func_80030A30(0, pNodes[0]->pData);
    func_80030A30(1, pNodes[1]->pData);
    func_80030A30(2, pNodes[2]->pData);
}

// The per-frame display work of one battle actor group (the pointer the group
// carries at +0x284): a double-buffered ordering table and prim area, the two
// draw modes set up for it, and the prim queued when its 0x10 flag is set.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ u_long* pOt[2];     // ordering table, one per draw buffer
    /* 0x0C */ u_long* pPrim[2];   // prim area, one per draw buffer
    /* 0x14 */ s16 count;          // ordering table length in words
    /* 0x16 */ u8 flags;
    /* 0x17 */ u8 depthShift;
    /* 0x18 */ DR_MODE drawModes[2][2]; // [half][draw buffer]
    /* 0x48 */ u8 prim48[2][0x10];
} Misc14DisplayWork; // Size: 0x68

extern s32 g_BattlePendingDisplayWork;

void BattleClearOrderingTable(Misc14DisplayWork *pWork) {
    s32 n = pWork->count;

    ClearOTagR(pWork->pOt[g_BattleDrawBufferIndex], n);
    g_BattleCurrentOrderingTable = (u32)pWork->pOt[g_BattleDrawBufferIndex];
    g_GfxOTDepthShift = pWork->depthShift;
}

void BattleSetOrderingTableTarget(s32 arg0) {
    g_BattlePendingDisplayWork = arg0;
}

void BattleCaptureTimerCount(void) {
    g_BattleTimerStartCount = GetRCnt(0xF2000001);
}

// The word an ordered prim starts with, as this walk reads it: the low 24 bits
// are the address of the next prim and byte 3 is the prim's code, zero on the
// terminator the walk stops at.
typedef struct {
    /* 0x0 */ u8 unk0[3];
    /* 0x3 */ u8 code;
} Misc14PrimCode; // Size: 0x4

void BattleCompactOrderingTable(s32 arg0) {
    Misc14DisplayWork *pWork = (Misc14DisplayWork *)g_BattlePendingDisplayWork;
    s32 timeout;
    s32 start;
    s32 diff;
    s32 i;
    u32 *pPrim;
    u32 *pNext;

    if (pWork == NULL) {
        return;
    }
    start = g_BattleTimerStartCount;
    g_BattlePendingDisplayWork = 0;
    if (arg0 != 0) {
        timeout = ((arg0 << 4) - arg0) << 4;
    } else {
        timeout = 0xC0;
    }
    i = pWork->count - 1;
    if (i < 4) {
        return;
    }
    do {
        diff = GetRCnt(0xF2000001) - start;
        if (diff < 0) {
            diff += 0x10000;
        }
        if (timeout < diff) {
            break;
        }
        pPrim = (u32 *)pWork->pOt[g_BattleDrawBufferIndex][i];
        pNext = (u32 *)((*pPrim & 0xFFFFFF) + 0x80000000);
        if (((Misc14PrimCode *)pNext)->code == 0) {
            do {
                if (i < 5) {
                    break;
                }
                pNext = (u32 *)((*pNext & 0xFFFFFF) + 0x80000000);
                i--;
            } while (((Misc14PrimCode *)pNext)->code == 0);
            *pPrim = (*pPrim & 0xFF000000) | ((u32)pNext & 0xFFFFFF);
        }
        i--;
    } while (i >= 4);
}

extern void func_8004546C(DR_MODE *pDrmode, RECT *pRect);

void BattleAttachActorPrims(Misc14DisplayWork *pWork) {
    BattleSetOrderingTableTarget((s32)pWork);
    AddPrims(g_BattleRootOrderingTable, pWork->pPrim[g_BattleDrawBufferIndex], pWork->pOt[g_BattleDrawBufferIndex]);
    if ((pWork->flags & 4) == 0) {
        SetDrawArea(&pWork->drawModes[0][g_BattleDrawBufferIndex], g_BattleDrawSlot);
    }
    if ((pWork->flags & 8) == 0) {
        func_8004546C(&pWork->drawModes[1][g_BattleDrawBufferIndex], g_BattleDrawSlot + 1);
    }
    if (pWork->flags & 0x10) {
        AddPrim(g_BattleRootOrderingTable, pWork->prim48[g_BattleDrawBufferIndex]);
    }
    AddPrim(g_BattleRootOrderingTable, &pWork->drawModes[1][g_BattleDrawBufferIndex]);
    AddPrim(g_BattleRootOrderingTable, &pWork->drawModes[0][g_BattleDrawBufferIndex]);
}

typedef struct {
    /* 0x00 */ u32 pPartList;  // count word followed by the 0x10-byte part descriptors
    /* 0x04 */ u32 pModelData; // base of the 0x38-byte model part records the descriptors index
    /* 0x08 */ u32 pPointerList;
    /* 0x0C */ u32 pImage;
    /* 0x10 */ u32 pScript;      // installed as the actor's pScript (func_80084C88)
    /* 0x14 */ u32 pPartTimings; // installed as the actor's pPartTimings
    /* 0x18 */ u32 pActions;     // installed as the actor's pActions
    /* 0x1C */ u32 pSelf;
    /* 0x20 */ u32 unk20;
    /* 0x24 */ u32 unk24;
} Misc14Reloc; // Size: 0x28

extern void BattleLoadImageWithTpageClut(void *pImg);

Misc14Reloc *BattleRelocateBlockPointers(Misc14Reloc *pData) {
    s32 delta = (s32)pData - (s32)pData->pSelf;
    u32 *pSlot;
    u32 i;

    pData->pSelf = (u32)pData;
    pData->pPartList += delta;
    pData->pModelData += delta;
    pData->pScript += delta;
    pData->pPartTimings += delta;
    pData->pActions += delta;
    pData->unk20 += delta;
    pData->unk24 += delta;
    if (pData->pImage != 0) {
        pData->pImage += delta;
        BattleLoadImageWithTpageClut((void *)pData->pImage);
    }
    if (pData->pPointerList != 0) {
        pData->pPointerList += delta;
        for (i = 1; i < ((u32 *)pData->pPointerList)[0] + 1; i++) {
            pSlot = (u32 *)(i * 4 + pData->pPointerList);
            if (*pSlot != 0) {
                *pSlot += delta;
            }
        }
    }
    return pData;
}

void BattleLoadRelocatedArchiveEntry(s32 entryIndex) {
    void *pBuffer;

    HeapSetCurrentContentType(0xA);
    pBuffer = HeapAlloc(ArchiveDecodeSize(entryIndex), 0);
    ArchiveReadFileToBuffer(entryIndex, pBuffer, 0, 0);
    ArchiveCdDataSync(0);
    BattleRelocateBlockPointers(pBuffer);
}

// One spec in the block that follows a Misc14AnimCfg header: the channel of a
// node a value is driven into (3..5 its rotation x/y/z, 6..8 its source
// position x/y/z), which node of the entry list it is, and the value.
typedef struct {
    /* 0x0 */ u8 channel;
    /* 0x1 */ u8 nodeIndex;
    /* 0x2 */ u16 value;
} Misc14AnimSpec; // Size: 0x4

// The animation a part plays (the record src/battling/main/misc15.c drives with
// func_8008B730): the per-part channel config, the entry list and the tracks.
typedef struct {
    /* 0x0 */ s16 length;
    /* 0x2 */ s16 unk2;
    /* 0x4 */ s16 entryCount;
    /* 0x6 */ s16 trackCount;
    /* 0x8 */ Misc14AnimSpec specs[1]; // entryCount entry specs, then trackCount track specs
} Misc14AnimCfg; // Size: 0xC

typedef struct {
    /* 0x0 */ u16 *pValue;
    /* 0x4 */ u16 target;
    /* 0x6 */ s16 isAngle;
} Misc14AnimEntry; // Size: 0x8

typedef struct {
    /* 0x00 */ u8 *pScriptStart;
    /* 0x04 */ u8 *pScript;
    /* 0x08 */ u16 *pValue;
    /* 0x0C */ u16 wait;
    /* 0x0E */ u16 value;
    /* 0x10 */ u16 step;
    /* 0x12 */ s16 isAngle;
} Misc14AnimTrack; // Size: 0x14

typedef struct {
    /* 0x00 */ Misc14AnimCfg *pConfig;
    /* 0x04 */ Misc14AnimEntry *pEntries;
    /* 0x08 */ Misc14AnimTrack *pTracks;
    /* 0x0C */ u32 unkC;
    /* 0x10 */ u16 unk10;
    /* 0x12 */ s16 position;
} Misc14Anim; // Size: 0x14

void BattleResetPartAnim(Misc14Anim *pAnim) {
    Misc14AnimTrack *pTrack = pAnim->pTracks;
    s32 i;

    pAnim->unk10 = 0;
    pAnim->position = 0;
    for (i = 0; i < pAnim->pConfig->trackCount; i++) {
        pTrack->wait = 0;
        pTrack->value = 0;
        pTrack->pScript = pTrack->pScriptStart;
        pTrack->step = 0;
        pTrack++;
    }
}
// The 0x10-byte part descriptor table Misc14Reloc::pPartList points at: which
// node the part is appended to, which model part record it uses, and the angles
// it is placed with. -1 in either index means "the root node" and "no model
// part".
typedef struct {
    /* 0x0 */ s16 parent;
    /* 0x2 */ s16 modelIndex;
    /* 0x4 */ u16 rotation[3];
    /* 0xA */ u16 position[3];
} Misc14PartDesc; // Size: 0x10

// Misc14Reloc::pPartList: a count word and that many part descriptors.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ Misc14PartDesc descs[1];
} Misc14PartSet; // Size: 0x14

// Misc14Reloc::pPointerList: a count word and that many script pointers, each
// of which func_8008B13C decodes into one animation entry of the list.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ void *pScripts[1];
} Misc14ScriptTable; // Size: 0x8

// The entry list a model node owns: the node table built from the part
// descriptors, the animation entries built from the script table, and the
// descriptor table itself.
typedef struct {
    /* 0x00 */ u16 nodeCount;
    /* 0x02 */ s16 animCount;
    /* 0x04 */ Misc14ModelNode **pNodes;
    /* 0x08 */ Misc14Anim *pEntries;
    /* 0x0C */ s32 unk0C;
    /* 0x10 */ s16 scaleX;
    /* 0x12 */ s16 scaleY;
    /* 0x14 */ s16 scaleZ;
    /* 0x16 */ u16 pad16;
    /* 0x18 */ Misc14PartDesc *pPartDescs;
} Misc14EntryList; // Size: 0x1C

// Parked: 97.55% fuzzy, 588 bytes against retail's 592 (147 / 148 insns). Residual: retail keeps the
// script parameter in $t1 (copied to $s0 = pCfg, then $t1 is pSpec) and copies $s0 to $s1 after
// HeapAlloc as the script base of the second loop; ours keeps the parameter itself in $s1.
// Tried: a separate base local at each point before loop 2, the parameter reused as the spec cursor,
// indexed pEntry[i]/pTrack[i], one local reused for the node's entry list and then the base (closest
// shape, 588 bytes, $s1 copied too early), and static inline helpers for the track loop / whole body.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", func_8008B13C);
#else
void func_8008B13C(u8 *pScript, Misc14Anim *pAnim, Misc14ModelNode *pNode) {
    Misc14AnimCfg *pCfg = (Misc14AnimCfg *)pScript;
    Misc14ModelNode **pNodes = ((Misc14EntryList *)pNode->pData)->pNodes;
    Misc14AnimSpec *pSpec;
    Misc14AnimEntry *pEntry;
    Misc14AnimTrack *pTrack;
    Misc14ModelNode *pPart;
    u32 i;

    pAnim->pConfig = pCfg;
    HeapSetCurrentContentType(0x10);
    pEntry = HeapAlloc(pCfg->entryCount * sizeof(Misc14AnimEntry) + pCfg->trackCount * sizeof(Misc14AnimTrack), 0);
    pAnim->pEntries = pEntry;
    pTrack = pEntry + pCfg->entryCount;
    pAnim->pTracks = pTrack;
    pSpec = pCfg->specs;
    for (i = 0; i < pCfg->entryCount; i++) {
        pPart = pNodes[pSpec->nodeIndex];
        pEntry->target = pSpec->value;
        switch (pSpec->channel & 0x7F) {
        case 3:
            pEntry->pValue = (u16 *)&pPart->rotation.vx;
            pEntry->isAngle = 1;
            break;
        case 4:
            pEntry->pValue = (u16 *)&pPart->rotation.vy;
            pEntry->isAngle = 1;
            break;
        case 5:
            pEntry->pValue = (u16 *)&pPart->rotation.vz;
            pEntry->isAngle = 1;
            break;
        case 6:
            pEntry->pValue = (u16 *)&pPart->sourcePos.vx;
            pEntry->isAngle = 0;
            break;
        case 7:
            pEntry->pValue = (u16 *)&pPart->sourcePos.vy;
            pEntry->isAngle = 0;
            break;
        case 8:
            pEntry->pValue = (u16 *)&pPart->sourcePos.vz;
            pEntry->isAngle = 0;
            break;
        }
        pEntry++;
        pSpec++;
    }
    for (i = 0; i < pCfg->trackCount; i++) {
        pPart = pNodes[pSpec->nodeIndex];
        pTrack->pScript = (u8 *)(pSpec->value + (u32)pScript);
        pTrack->pScriptStart = (u8 *)(pSpec->value + (u32)pScript);
        switch (pSpec->channel & 0x7F) {
        case 3:
            pTrack->pValue = (u16 *)&pPart->rotation.vx;
            pTrack->isAngle = 1;
            break;
        case 4:
            pTrack->pValue = (u16 *)&pPart->rotation.vy;
            pTrack->isAngle = 1;
            break;
        case 5:
            pTrack->pValue = (u16 *)&pPart->rotation.vz;
            pTrack->isAngle = 1;
            break;
        case 6:
            pTrack->pValue = (u16 *)&pPart->sourcePos.vx;
            pTrack->isAngle = 0;
            break;
        case 7:
            pTrack->pValue = (u16 *)&pPart->sourcePos.vy;
            pTrack->isAngle = 0;
            break;
        case 8:
            pTrack->pValue = (u16 *)&pPart->sourcePos.vz;
            pTrack->isAngle = 0;
            break;
        }
        pTrack++;
        pSpec++;
    }
    BattleResetPartAnim(pAnim);
}
#endif











extern u32 ModelResolvePointers(void *pModel);
extern Misc14ModelNode *BattleCreateObject(void);
extern void BattleAppendListEntry(Misc14ModelNode *pList, Misc14ModelNode *pNode);
extern void BattleSetNodeModelPart(Misc14ModelNode *pNode, Misc14ModelPart *pData);
extern void BattleSetNodeEntryList(Misc14ModelNode *pNode, Misc14EntryList *pData);
extern Misc14EntryList *BattleCreateEntryList(void);
extern Misc14ModelPart *BattleCreateModelPart(void);
extern void BattleAttachModelPart(Misc14ModelPart *pPart, ModelPart *pModelPart);
extern void func_8008B13C(u8 *pScript, Misc14Anim *pAnim, Misc14ModelNode *pNode);

Misc14ModelNode *func_8008B38C(Misc14Reloc *pBlock) {
    Misc14ModelNode *pNode;
    void *pData = pBlock->pModelData;
    Misc14PartSet *pParts = (Misc14PartSet *)pBlock->pPartList;
    Misc14ScriptTable *pScripts = (Misc14ScriptTable *)pBlock->pPointerList;
    u32 count = pParts->count;
    Misc14PartDesc *pDesc = pParts->descs;
    Misc14EntryList *pList;
    Misc14ModelNode **pNodes;
    Misc14ModelNode *pPart;
    Misc14ModelPart *pModelPart;
    Misc14Anim *pAnim;
    u32 i;

    ModelResolvePointers(pData);
    HeapSetCurrentContentType(0x12);
    pNodes = HeapAlloc(count * 4, 0);
    pList = BattleCreateEntryList();
    pNode = BattleCreateObject();
    BattleSetNodeEntryList(pNode, pList);
    pList->pNodes = pNodes;
    pList->nodeCount = count;
    pList->pPartDescs = pDesc;
    for (i = 0; i < count; i++) {
        pPart = BattleCreateObject();
        pNodes[i] = pPart;
        if (pDesc[i].modelIndex != -1) {
            pModelPart = BattleCreateModelPart();
            BattleSetNodeModelPart(pPart, pModelPart);
            BattleAttachModelPart(pModelPart, &((ModelFileHeader *)pData)->modelParts[pDesc[i].modelIndex]);
        }
        if (pDesc[i].parent == -1) {
            BattleAppendListEntry(pNode, pPart);
        } else {
            BattleAppendListEntry(pNodes[pDesc[i].parent], pPart);
        }
        pPart->rotation.vx = pDesc[i].rotation[0];
        pPart->rotation.vy = pDesc[i].rotation[1];
        pPart->rotation.vz = pDesc[i].rotation[2];
        pPart->sourcePos.vx = pDesc[i].position[0];
        pPart->sourcePos.vy = pDesc[i].position[1];
        pPart->sourcePos.vz = pDesc[i].position[2];
    }
    if (pScripts != NULL) {
        // pData, the model file above, carries the script table from here on.
        pData = pScripts;
        HeapSetCurrentContentType(0x11);
        pAnim = HeapAlloc(((Misc14ScriptTable *)pData)->count * sizeof(Misc14Anim), 0);
        pList->pEntries = pAnim;
        pList->animCount = ((Misc14ScriptTable *)pData)->count;
        for (i = 0; i < ((Misc14ScriptTable *)pData)->count; i++) {
            if (((Misc14ScriptTable *)pData)->pScripts[i] != NULL) {
                func_8008B13C(((Misc14ScriptTable *)pData)->pScripts[i], &pAnim[i], pNode);
            } else {
                pAnim[i].pConfig = NULL;
            }
        }
    }
    return pNode;
}


















extern s32 func_8008B730(Misc14Anim *pAnim, s32 arg1, s32 arg2);

void BattleSetAnimPosition(void *pA, s32 arg1) {
    func_8008B730(pA, arg1, 1);
}

s16 BattleInterpolateAngle(s32 arg0, s32 arg1, s32 arg2) {
    s32 value;
    s32 diff;

    arg0 &= 0xFFF;
    diff = (arg0 - arg1) & 0xFFF;
    if (diff != 0) {
        if (diff < 0x800) {
            value = arg0 - diff / arg2;
        } else {
            value = arg0 + (0x1000 - diff) / arg2;
        }
    } else {
        value = arg0;
    }
    return value;
}

// Steps the 12-bit angle arg0 toward arg1 by arg2, taking the direction from the
// signed delta and randomising the exact half-turn tie; a step that would pass the
// target clamps to it. The two step bodies are shared by both dispatches (retail
// inlines the step compute at all four sites), so the arms are jumped to rather
// than repeated: gcc 2.7.2 cross-jumps only one of two duplicated arm pairs.
s16 BattleStepAngleToward(s32 arg0, s32 arg1, s32 arg2) {
    s32 diff;
    s16 ang = arg1;
    s16 var;

    var = arg0;
    diff = (arg0 - arg1) & 0xFFF;
    if (diff != 0) {
        if (diff == 0x800) {
            if (rand() & 1) {
                goto minus;
            }
            goto plus;
        }
        if (diff < 0x800) {
            goto minus;
        }
        goto plus;
    minus:
        var -= arg2;
        if (((var - ang) & 0xFFF) > 0x800) {
            var = ang;
        }
        goto done;
    plus:
        var += arg2;
        if (((var - ang) & 0xFFF) < 0x800) {
            var = ang;
        }
    done:;
    }
    return var;
}







s32 func_8008B730(Misc14Anim *pAnim, s32 arg1, s32 arg2) {
    Misc14AnimEntry *pEntry;
    Misc14AnimTrack *pTrack;
    u8 *pScript;
    s8 c;
    s32 i;
    s32 j;
    s32 pos;

    if (pAnim->pConfig == NULL) {
        return 1;
    }
    if (arg1 != 0) {
        pos = pAnim->position;
        if (pos + arg1 > pAnim->pConfig->length) {
            arg1 = pAnim->pConfig->length - pos;
        }
        pAnim->position += arg1;
        arg2 -= arg1;
        if (arg2 <= 0) {
            arg2 = 1;
        }
        pEntry = pAnim->pEntries;
        if (arg2 == 1) {
            i = 0;
            while (i < pAnim->pConfig->entryCount) {
                *(u16 *)pEntry->pValue = pEntry->target;
                i++;
                pEntry++;
            }
        } else {
            i = 0;
            while (i < pAnim->pConfig->entryCount) {
                u16 value = *pEntry->pValue;

                if (pEntry->isAngle != 0) {
                    *pEntry->pValue = BattleInterpolateAngle((s16)value, (s16)pEntry->target, arg2);
                } else {
                    *pEntry->pValue = value + ((s16)pEntry->target - (s16)value) / arg2;
                }
                i++;
                pEntry++;
            }
        }
        pTrack = pAnim->pTracks;
        i = 0;
        while (i < pAnim->pConfig->trackCount) {
            for (j = 0; j < arg1; j++) {
                if (pTrack->wait != 0) {
                    pTrack->wait--;
                } else {
                    pScript = pTrack->pScript;
                    pTrack->pScript = pScript + 1;
                    c = *(s8 *)pScript;
                    if (c & 0x80) {
                        s32 bits = c & 0x3F;

                        if (c & 0x40) {
                            pTrack->pScript = pScript + 2;
                            bits |= (s32)((u32)pScript[1] << 24) >> 18;
                            pTrack->step = bits;
                        } else {
                            pTrack->wait = bits;
                        }
                    } else {
                        pTrack->step = (s8)(c << 1) >> 1;
                    }
                }
                pTrack->value += pTrack->step;
            }
            if (arg2 == 1) {
                *pTrack->pValue = pTrack->value;
            } else {
                u16 value = *pTrack->pValue;

                if (pTrack->isAngle != 0) {
                    *pTrack->pValue = BattleInterpolateAngle((s16)value, (s16)pTrack->value, arg2);
                } else {
                    *pTrack->pValue = value + ((s16)pTrack->value - (s16)value) / arg2;
                }
            }
            i++;
            pTrack++;
        }
        if (pAnim->position == pAnim->pConfig->length && arg2 == 1) {
            return 1;
        }
        return 0;
    }
}



// A swapped-out execution context: the register file func_8008BB3C restores
// (word 0x1C $gp, 0x1D $sp, 0x1E $fp, 0x1F $ra) and the stack it runs on.
typedef struct {
    /* 0x00 */ u32 regs[0x20];
    /* 0x80 */ u32 stackBase;
} Misc14Work; // Size: 0x84

Misc14Work *BattleCreateWorkBlock(u32 arg0, u32 arg1, u32 arg2, s32 arg3) {
    Misc14Work *p;
    s32 i;
    u32 value;

    HeapSetCurrentContentType(3);
    p = HeapAlloc(0x84, 2);
    for (i = 0x1F; i >= 0; i--) {
        p->regs[i] = 0;
    }
    p->stackBase = arg2;
    p->regs[0x1C] = GetGp();
    value = p->stackBase + arg3 * 4;
    p->regs[0x1F] = arg0;
    p->regs[4] = arg1;
    p->regs[0x1D] = value;
    p->regs[0x1E] = value;
    func_8008BB3C(p);
    return p;
}

void BattleFreeWorkBuffer(void *pMem) {
    HeapFree(pMem);
}

// Parked: 94.29%, 28 / 28 bytes. Handwritten assembly, not cc1 output: retail loads each global with
// $t0/$t1 as both address and value (lui $t0 / lw $t0,%lo($t0)) and keeps $v0/$v1 free in a
// four-load leaf; it is half of the register save/restore pair around func_8008BB3C (handwritten).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", func_8008BB00);
#else
void func_8008BB00(Misc14Entry *pDst) {
    pDst->unk0 = g_BattleDebugSavedSp;
    pDst->color = g_BattleDebugSavedArg;
}
#endif













// Parked: 97.50%, 32 / 32 bytes. Handwritten assembly like func_8008BB00: the only residual is retail's
// $t0 where cc1 takes $v0, and it sits between func_8008BB00 and the handwritten func_8008BB3C.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", func_8008BB1C);
#else
void func_8008BB1C(Misc14Entry *pSrc) {
    u32 value;

    value = pSrc->unk0;
    g_BattleDebugSavedSp = value;
    value = pSrc->color;
    g_BattleDebugSavedArg = value;
}
#endif
















INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", func_8008BB3C);
