#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/model.h"

// .bss/.sdata of the overlay (supplied by splat's asm segments)
extern u8 g_BattleDrawBufferIndex;
extern u32 g_BattleShadowColor[];
extern s32 g_BattleBackColorEnabled;
extern s32 g_BattleTimerStartCount;
extern u32 g_BattleCurrentOrderingTable;
extern s32 g_GfxOTDepthShift;
extern s32 g_ModelRenderTestFlags;
extern s32 g_BattlePendingDisplayWork;
extern s32 g_BattleShadowColorChanged;
extern u8 *g_BattleRootOrderingTable;
extern DRAWENV *g_BattleDrawSlot; // misc12's draw buffer record, which starts with its DRAWENV

extern void ModelSetDirectionalLight(s32 index, void *pLight);
extern u32 GetGp(void);
extern void BattleResumeTask(void *pCtx);

typedef struct {
    /* 0x00 */ u32 tag;
    /* 0x04 */ u32 color; // the draw-buffer colour word BattleSetShadowPacketColor copies into every entry
    /* 0x08 */ u8 xy0[4];
    /* 0x0C */ s16 x1;
    /* 0x0E */ s16 y1;
    /* 0x10 */ s16 x2;
    /* 0x12 */ u16 y2;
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
    /* 0x10 */ s32 pPoseState;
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

// The colour word BattleSetShadowColor copies in one move; the fourth byte
// of the destination word is the prim code and is written separately.
typedef struct {
    u8 b[4];
} BattleColorWord; // Size: 0x4

void BattleSetShadowColor(u8 *pColor) {
    u8 *pDst = (u8 *)&g_BattleShadowColor[g_BattleDrawBufferIndex];

    if (pColor[0] == pDst[0] && pColor[1] == pDst[1] && pColor[2] == pDst[2]) {
        g_BattleShadowColorChanged = 0;
    } else {
        g_BattleShadowColorChanged = 1;
        *(BattleColorWord *)pDst = *(BattleColorWord *)pColor;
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

// A model node (also declared by src/battling/main/misc13.c):
// a state tag, a payload whose type depends on the state, the matrices this
// unit composes every frame, the block they are composed into and two children.
typedef struct BattleModelNode {
    /* 0x00 */ s32 state;
    /* 0x04 */ void* pData;
    /* 0x08 */ void (*pUpdate)(void);
    /* 0x0C */ MATRIX localMatrix;
    /* 0x2C */ SVECTOR sourcePos;
    /* 0x34 */ VECTOR position;
    /* 0x44 */ SVECTOR rotation;
    /* 0x4C */ MATRIX rotMatrix;
    /* 0x6C */ MATRIX worldMatrix;
    /* 0x8C */ Misc14ModelMatrices* pParent;
    /* 0x90 */ struct BattleModelNode* pNextSibling;
    /* 0x94 */ struct BattleModelNode* pFirstChild;
} BattleModelNode; // Size: 0x9C

// The render record a state-5 payload points at (the record
// src/battling/main/misc15.c declares as BattleShadowBuffers): the vertex area and
// source data the shadow pass runs from, then one buffer of 0x14-byte entries
// per draw buffer, whose word at +0x4 carries the colour they are drawn with.
typedef struct {
    /* 0x00 */ undefined16 vertexCount;
    /* 0x02 */ s16 polyCount; // entries in each of the buffers at 0x10
    /* 0x04 */ u8 pad04[0x4];
    /* 0x08 */ u8* pShadowVerts;
    /* 0x0C */ void* pData;
    /* 0x10 */ Misc14Entry* pPackets[2]; // one entry buffer per draw buffer
} BattleShadowBuffers; // Size: 0x18

typedef struct {
    /* 0x00 */ s32 sourceType;
    /* 0x04 */ Misc14ModelMatrices* pSourceNode;
    /* 0x08 */ u32 pad08;
    /* 0x0C */ BattleShadowBuffers* pBuffers;
} BattleShadowData; // Size: 0x10

void BattleSetShadowPacketColor(BattleModelNode *pNode) {
    s32 bufferIndex = g_BattleDrawBufferIndex;
    BattleShadowBuffers *pRender = ((BattleShadowData *)pNode->pData)->pBuffers;
    s32 count = pRender->polyCount;
    Misc14Entry *pPacket = pRender->pPackets[bufferIndex];
    u32 color = g_BattleShadowColor[bufferIndex];

    while (--count != -1) {
        pPacket->color = color;
        pPacket++;
    }
}

extern s32 g_BattleMultiplyNodeMatrices;
// The three words the node's translation is offset by; src/battling/main/misc16.c
// declares them the same way (one global per word, read through .vx).
extern VECTOR g_BattleViewOrigin;
extern VECTOR g_BattleViewOriginY;
extern void ModelSetLightMatrix(MATRIX* pMatrix);
extern void BattleScaleMatrixColumns(MATRIX* pMatrix, SVECTOR* pVector);
extern void BattleProjectShadowVerts(void* pSource, u8* pVerts);

void BattleUpdateNodeTree(BattleModelNode* pNode) {
    if (pNode->pUpdate != NULL) {
        pNode->pUpdate();
    }
    switch (pNode->state) {
    case 2:
        RotMatrix(&pNode->rotation, &pNode->localMatrix);
        if (g_BattleMultiplyNodeMatrices != 0) {
            MulMatrix0(&pNode->pParent->localMatrix, &pNode->localMatrix, &pNode->worldMatrix);
        } else {
            pNode->worldMatrix = pNode->localMatrix;
        }
        BattleScaleMatrixColumns(&pNode->localMatrix, (SVECTOR*)((u8*)pNode->pData + 0x10));
        pNode->rotMatrix = pNode->localMatrix;
        pNode->rotMatrix.t[2] = 0;
        pNode->rotMatrix.t[1] = 0;
        pNode->rotMatrix.t[0] = 0;
        pNode->localMatrix.t[0] = pNode->position.vx - g_BattleViewOrigin.vx;
        pNode->localMatrix.t[1] = pNode->position.vy - g_BattleViewOriginY.vx;
        pNode->localMatrix.t[2] = pNode->position.vz - g_BattleViewOrigin.vz;
        CompMatrix(&pNode->pParent->localMatrix, &pNode->localMatrix, &pNode->localMatrix);
        break;
    case 0:
    case 1:
        if (pNode->pParent != NULL) {
            pNode->position.vx = pNode->sourcePos.vx;
            pNode->position.vy = pNode->sourcePos.vy;
            pNode->position.vz = pNode->sourcePos.vz;
            RotMatrix(&pNode->rotation, &pNode->localMatrix);
            TransMatrix(&pNode->localMatrix, &pNode->position);
            MulMatrix0(&pNode->pParent->worldMatrix, &pNode->localMatrix, &pNode->worldMatrix);
            CompMatrix(&pNode->pParent->rotMatrix, &pNode->localMatrix, &pNode->rotMatrix);
            CompMatrix(&pNode->pParent->localMatrix, &pNode->localMatrix, &pNode->localMatrix);
        }
        if (pNode->state == 1 && (*(u32*)pNode->pData & 1) == 0) {
            ModelSetLightMatrix(&pNode->worldMatrix);
            gte_SetRotMatrix_gpr(&pNode->localMatrix);
            BattleRenderActorModel(pNode->pData);
        }
        break;
    case 5:
        if (((BattleShadowData*)pNode->pData)->sourceType == 1) {
            pNode->localMatrix = ((BattleShadowData*)pNode->pData)->pSourceNode->rotMatrix;
            gte_SetRotMatrix_gpr(&pNode->localMatrix);
            if (g_BattleShadowColorChanged != 0) {
                BattleSetShadowPacketColor(pNode);
            }
            BattleProjectShadowVerts(((BattleShadowData*)pNode->pData)->pBuffers->pData,
                                     ((BattleShadowData*)pNode->pData)->pBuffers->pShadowVerts);
        }
        break;
    }
    if (pNode->pFirstChild != NULL) {
        BattleUpdateNodeTree(pNode->pFirstChild);
    }
    if (pNode->pNextSibling != NULL) {
        BattleUpdateNodeTree(pNode->pNextSibling);
    }
}

void BattleSetModelLights(BattleModelNode **pNodes) {
    ModelSetDirectionalLight(0, pNodes[0]->pData);
    ModelSetDirectionalLight(1, pNodes[1]->pData);
    ModelSetDirectionalLight(2, pNodes[2]->pData);
}

// The per-frame display work of one battle actor group (the pointer the group
// carries at +0x284): a double-buffered ordering table and prim area, the
// draw area and offset packets set up for it, and the prim queued when its 0x10 flag is set.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ u_long* pOt[2];     // ordering table, one per draw buffer
    /* 0x0C */ u_long* pOtLast[2];   // prim area, one per draw buffer
    /* 0x14 */ s16 count;          // ordering table length in words
    /* 0x16 */ u8 flags;
    /* 0x17 */ u8 depthShift;
    /* 0x18 */ DR_AREA drawAreas[2];     // one per draw buffer
    /* 0x30 */ DR_OFFSET drawOffsets[2]; // one per draw buffer
    /* 0x48 */ u8 prim48[2][0x10];
} Misc14DisplayWork; // Size: 0x68

extern s32 g_BattlePendingDisplayWork;

void BattleClearOrderingTable(Misc14DisplayWork *pWork) {
    s32 n = pWork->count;

    ClearOTagR(pWork->pOt[g_BattleDrawBufferIndex], n);
    g_BattleCurrentOrderingTable = (u32)pWork->pOt[g_BattleDrawBufferIndex];
    g_GfxOTDepthShift = pWork->depthShift;
}

void BattleSetOrderingTableTarget(s32 pWork) {
    g_BattlePendingDisplayWork = pWork;
}

void BattleCaptureTimerCount(void) {
    g_BattleTimerStartCount = GetRCnt(0xF2000001);
}

// The word an ordered prim starts with, as this walk reads it: the low 24 bits
// are the address of the next prim and byte 3 is the prim's length, zero for an
// ordering table entry, which the walk skips.
typedef struct {
    /* 0x0 */ u8 tagAddr[3];
    /* 0x3 */ u8 len;
} BattlePrimTag; // Size: 0x4

void BattleCompactOrderingTable(s32 frameWait) {
    Misc14DisplayWork *pWork = (Misc14DisplayWork *)g_BattlePendingDisplayWork;
    s32 timeout;
    s32 start;
    s32 elapsed;
    s32 i;
    u32 *pPrim;
    u32 *pNext;

    if (pWork == NULL) {
        return;
    }
    start = g_BattleTimerStartCount;
    g_BattlePendingDisplayWork = 0;
    if (frameWait != 0) {
        timeout = ((frameWait << 4) - frameWait) << 4;
    } else {
        timeout = 0xC0;
    }
    i = pWork->count - 1;
    if (i < 4) {
        return;
    }
    do {
        elapsed = GetRCnt(0xF2000001) - start;
        if (elapsed < 0) {
            elapsed += 0x10000;
        }
        if (timeout < elapsed) {
            break;
        }
        pPrim = (u32 *)pWork->pOt[g_BattleDrawBufferIndex][i];
        pNext = (u32 *)((*pPrim & 0xFFFFFF) + 0x80000000);
        if (((BattlePrimTag *)pNext)->len == 0) {
            do {
                if (i < 5) {
                    break;
                }
                pNext = (u32 *)((*pNext & 0xFFFFFF) + 0x80000000);
                i--;
            } while (((BattlePrimTag *)pNext)->len == 0);
            *pPrim = (*pPrim & 0xFF000000) | ((u32)pNext & 0xFFFFFF);
        }
        i--;
    } while (i >= 4);
}

void BattleAttachActorPrims(Misc14DisplayWork *pWork) {
    BattleSetOrderingTableTarget((s32)pWork);
    AddPrims(g_BattleRootOrderingTable, pWork->pOtLast[g_BattleDrawBufferIndex], pWork->pOt[g_BattleDrawBufferIndex]);
    if ((pWork->flags & 4) == 0) {
        SetDrawArea(&pWork->drawAreas[g_BattleDrawBufferIndex], &g_BattleDrawSlot->clip);
    }
    if ((pWork->flags & 8) == 0) {
        SetDrawOffset(&pWork->drawOffsets[g_BattleDrawBufferIndex], (u_short*)g_BattleDrawSlot->ofs);
    }
    if (pWork->flags & 0x10) {
        AddPrim(g_BattleRootOrderingTable, pWork->prim48[g_BattleDrawBufferIndex]);
    }
    AddPrim(g_BattleRootOrderingTable, &pWork->drawOffsets[g_BattleDrawBufferIndex]);
    AddPrim(g_BattleRootOrderingTable, &pWork->drawAreas[g_BattleDrawBufferIndex]);
}

typedef struct {
    /* 0x00 */ u32 pPartList;  // count word followed by the 0x10-byte part descriptors
    /* 0x04 */ u32 pModelData; // base of the 0x38-byte model part records the descriptors index
    /* 0x08 */ u32 pPointerList;
    /* 0x0C */ u32 pImage;
    /* 0x10 */ u32 pScript;      // installed as the actor's pScript (BattleInitActor)
    /* 0x14 */ u32 pPartTimings; // installed as the actor's pPartTimings
    /* 0x18 */ u32 pActions;     // installed as the actor's pActions
    /* 0x1C */ u32 pSelf;
    /* 0x20 */ u32 unk20;
    /* 0x24 */ u32 unk24;
} BattleModelBlockHeader; // Size: 0x28

extern void BattleLoadImageWithTpageClut(void *pImg);

BattleModelBlockHeader *BattleRelocateBlockPointers(BattleModelBlockHeader *pData) {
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

// One spec in the block that follows a BattleAnimConfig header: the channel of a
// node a value is driven into (3..5 its rotation x/y/z, 6..8 its source
// position x/y/z), which node of the entry list it is, and the value.
typedef struct {
    /* 0x0 */ u8 channel;
    /* 0x1 */ u8 nodeIndex;
    /* 0x2 */ u16 value;
} BattleAnimSpec; // Size: 0x4

// The animation a part plays (the record src/battling/main/misc15.c drives with
// BattleStepPartAnim): the per-part channel config, the entry list and the tracks.
typedef struct {
    /* 0x0 */ s16 length;
    /* 0x2 */ s16 unk2;
    /* 0x4 */ s16 entryCount;
    /* 0x6 */ s16 trackCount;
    /* 0x8 */ BattleAnimSpec specs[1]; // entryCount entry specs, then trackCount track specs
} BattleAnimConfig; // Size: 0xC

typedef struct {
    /* 0x0 */ u16 *pValue;
    /* 0x4 */ u16 target;
    /* 0x6 */ s16 isAngle;
} BattleAnimKey; // Size: 0x8

typedef struct {
    /* 0x00 */ u8 *pScriptStart;
    /* 0x04 */ u8 *pScript;
    /* 0x08 */ u16 *pValue;
    /* 0x0C */ u16 wait;
    /* 0x0E */ u16 value;
    /* 0x10 */ u16 step;
    /* 0x12 */ s16 isAngle;
} BattleAnimTrack; // Size: 0x14

typedef struct {
    /* 0x00 */ BattleAnimConfig *pConfig;
    /* 0x04 */ BattleAnimKey *pEntries;
    /* 0x08 */ BattleAnimTrack *pTracks;
    /* 0x0C */ u32 unkC;
    /* 0x10 */ u16 unk10;
    /* 0x12 */ s16 position;
} Misc14Anim; // Size: 0x14

void BattleResetPartAnim(Misc14Anim *pAnim) {
    BattleAnimTrack *pTrack = pAnim->pTracks;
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
// The 0x10-byte part descriptor table BattleModelBlockHeader::pPartList points at: which
// node the part is appended to, which model part record it uses, and the angles
// it is placed with. -1 in either index means "the root node" and "no model
// part".
typedef struct {
    /* 0x0 */ s16 parent;
    /* 0x2 */ s16 modelIndex;
    /* 0x4 */ u16 rotation[3];
    /* 0xA */ u16 position[3];
} BattlePartDesc; // Size: 0x10

// BattleModelBlockHeader::pPartList: a count word and that many part descriptors.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ BattlePartDesc descs[1];
} BattlePartSet; // Size: 0x14

// BattleModelBlockHeader::pPointerList: a count word and that many script pointers, each
// of which BattleDecodePartAnim decodes into one animation entry of the list.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ void *pScripts[1];
} BattleScriptTable; // Size: 0x8

// The entry list a model node owns: the node table built from the part
// descriptors, the animation entries built from the script table, and the
// descriptor table itself.
typedef struct {
    /* 0x00 */ u16 nodeCount;
    /* 0x02 */ s16 animCount;
    /* 0x04 */ BattleModelNode **pNodes;
    /* 0x08 */ Misc14Anim *pEntries;
    /* 0x0C */ s32 unk0C;
    /* 0x10 */ s16 scaleX;
    /* 0x12 */ s16 scaleY;
    /* 0x14 */ s16 scaleZ;
    /* 0x16 */ u16 pad16;
    /* 0x18 */ BattlePartDesc *pPartDescs;
} Misc14EntryList; // Size: 0x1C

// PARKED: 592 bytes = retail. Only residual: retail's 'move s1,s0' (the script base loop 2 adds)
// sits after HeapAlloc returns; here it is before HeapSetCurrentContentType. Cause (sched1 dump):
// with 'base = pScript' the copy reads the parameter, which crosses no call, so it is pinned before
// the first call. With 'base = pCfg' nothing pins it: it sinks to the end of the block (the loop 1
// test), and combine then folds away 'move t1,a0'. Retail needs the block to end right after
// HeapAlloc's result, plus something that keeps the parameter copy. Lead: it matches with a dead
// 'if (pNode == NULL) { i = 1; }' before pNodes is read and the same on pEntry after HeapAlloc, in
// the order pNodes, pCfg, pAnim->pConfig = pCfg, base = pScript. ('if (0) { while (1); }' also
// serves for the first and an empty loop for the second, but neither serves for both.) With only
// the second, 3 lines remain at best. No source evidence for either check. Ruled out: labels at
// either or both places (unused, 'goto' to the next line, 'if (0) goto', a goto after return: the
// first jump pass deletes them), empty ifs, one do-while(0) around any span of the setup, inline
// helpers for the setup, either loop or the whole body, and a 55000-body random search over
// statement order and over which pointer (parameter, pCfg, base) each use reads. gcc 2.6.0 and
// 2.6.3 leave 3 lines too (3000 of the bodies).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", BattleDecodePartAnim);
#else
void BattleDecodePartAnim(BattleAnimSpec *pScript, Misc14Anim *pAnim, BattleModelNode *pNode) {
    u32 base = (u32)pScript;
    BattleAnimConfig *pCfg = (BattleAnimConfig *)pScript;
    BattleModelNode **pNodes = ((Misc14EntryList *)pNode->pData)->pNodes;
    BattleAnimKey *pEntry;
    BattleAnimTrack *pTrack;
    BattleModelNode *pPart;
    u32 i;

    pAnim->pConfig = pCfg;
    HeapSetCurrentContentType(0x10);
    pEntry = HeapAlloc(pCfg->entryCount * sizeof(BattleAnimKey) + pCfg->trackCount * sizeof(BattleAnimTrack), 0);
    pAnim->pEntries = pEntry;
    pTrack = (BattleAnimTrack *)(pEntry + pCfg->entryCount);
    pAnim->pTracks = pTrack;
    pScript = pCfg->specs;
    for (i = 0; i < pCfg->entryCount; i++) {
        pPart = pNodes[pScript->nodeIndex];
        pEntry->target = pScript->value;
        switch (pScript->channel & 0x7F) {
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
        pScript++;
    }
    for (i = 0; i < pCfg->trackCount; i++) {
        pPart = pNodes[pScript->nodeIndex];
        pTrack->pScript = (u8 *)(pScript->value + base);
        pTrack->pScriptStart = (u8 *)(pScript->value + base);
        switch (pScript->channel & 0x7F) {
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
        pScript++;
    }
    BattleResetPartAnim(pAnim);
}
#endif

extern u32 ModelResolvePointers(void *pModel);
extern BattleModelNode *BattleCreateObject(void);
extern void BattleAppendListEntry(BattleModelNode *pList, BattleModelNode *pNode);
extern void BattleSetNodeModelPart(BattleModelNode *pNode, Misc14ModelPart *pData);
extern void BattleSetNodeEntryList(BattleModelNode *pNode, Misc14EntryList *pData);
extern Misc14EntryList *BattleCreateEntryList(void);
extern Misc14ModelPart *BattleCreateModelPart(void);
extern void BattleAttachModelPart(Misc14ModelPart *pPart, ModelPart *pModelPart);
extern void BattleDecodePartAnim(BattleAnimSpec *pScript, Misc14Anim *pAnim, BattleModelNode *pNode);

BattleModelNode *BattleCreateModelTree(BattleModelBlockHeader *pBlock) {
    BattleModelNode *pRoot;
    void *pData = pBlock->pModelData;
    BattlePartSet *pParts = (BattlePartSet *)pBlock->pPartList;
    BattleScriptTable *pScripts = (BattleScriptTable *)pBlock->pPointerList;
    u32 count = pParts->count;
    BattlePartDesc *pDesc = pParts->descs;
    Misc14EntryList *pList;
    BattleModelNode **pNodes;
    BattleModelNode *pPart;
    Misc14ModelPart *pModelPart;
    Misc14Anim *pAnim;
    u32 i;

    ModelResolvePointers(pData);
    HeapSetCurrentContentType(0x12);
    pNodes = HeapAlloc(count * 4, 0);
    pList = BattleCreateEntryList();
    pRoot = BattleCreateObject();
    BattleSetNodeEntryList(pRoot, pList);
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
            BattleAppendListEntry(pRoot, pPart);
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
        pAnim = HeapAlloc(((BattleScriptTable *)pData)->count * sizeof(Misc14Anim), 0);
        pList->pEntries = pAnim;
        pList->animCount = ((BattleScriptTable *)pData)->count;
        for (i = 0; i < ((BattleScriptTable *)pData)->count; i++) {
            if (((BattleScriptTable *)pData)->pScripts[i] != NULL) {
                BattleDecodePartAnim(((BattleScriptTable *)pData)->pScripts[i], &pAnim[i], pRoot);
            } else {
                pAnim[i].pConfig = NULL;
            }
        }
    }
    return pRoot;
}

extern s32 BattleStepPartAnim(Misc14Anim *pAnim, s32 arg1, s32 arg2);

void BattleStepPartAnimSnap(void *pAnim, s32 frames) {
    BattleStepPartAnim(pAnim, frames, 1);
}

s16 BattleInterpolateAngle(s32 angle, s32 target, s32 frames) {
    s32 result;
    s32 diff;

    angle &= 0xFFF;
    diff = (angle - target) & 0xFFF;
    if (diff != 0) {
        if (diff < 0x800) {
            result = angle - diff / frames;
        } else {
            result = angle + (0x1000 - diff) / frames;
        }
    } else {
        result = angle;
    }
    return result;
}

// Steps the 12-bit angle toward target by step, taking the direction from the
// signed delta and randomising the exact half-turn tie; a step that would pass the
// target clamps to it. The two step bodies are shared by both dispatches (retail
// inlines the step compute at all four sites), so the arms are jumped to rather
// than repeated: gcc 2.7.2 cross-jumps only one of two duplicated arm pairs.
s16 BattleStepAngleToward(s32 angle, s32 target, s32 step) {
    s32 diff;
    s16 goal = target;
    s16 result;

    result = angle;
    diff = (angle - target) & 0xFFF;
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
        result -= step;
        if (((result - goal) & 0xFFF) > 0x800) {
            result = goal;
        }
        goto done;
    plus:
        result += step;
        if (((result - goal) & 0xFFF) < 0x800) {
            result = goal;
        }
    done:;
    }
    return result;
}

s32 BattleStepPartAnim(Misc14Anim *pAnim, s32 frames, s32 blendFrames) {
    BattleAnimKey *pEntry;
    BattleAnimTrack *pTrack;
    u8 *pScript;
    s8 code;
    s32 i;
    s32 j;
    s32 position;

    if (pAnim->pConfig == NULL) {
        return 1;
    }
    if (frames != 0) {
        position = pAnim->position;
        if (position + frames > pAnim->pConfig->length) {
            frames = pAnim->pConfig->length - position;
        }
        pAnim->position += frames;
        blendFrames -= frames;
        if (blendFrames <= 0) {
            blendFrames = 1;
        }
        pEntry = pAnim->pEntries;
        if (blendFrames == 1) {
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
                    *pEntry->pValue = BattleInterpolateAngle((s16)value, (s16)pEntry->target, blendFrames);
                } else {
                    *pEntry->pValue = value + ((s16)pEntry->target - (s16)value) / blendFrames;
                }
                i++;
                pEntry++;
            }
        }
        pTrack = pAnim->pTracks;
        i = 0;
        while (i < pAnim->pConfig->trackCount) {
            for (j = 0; j < frames; j++) {
                if (pTrack->wait != 0) {
                    pTrack->wait--;
                } else {
                    pScript = pTrack->pScript;
                    pTrack->pScript = pScript + 1;
                    code = *(s8 *)pScript;
                    if (code & 0x80) {
                        s32 bits = code & 0x3F;

                        if (code & 0x40) {
                            pTrack->pScript = pScript + 2;
                            bits |= (s32)((u32)pScript[1] << 24) >> 18;
                            pTrack->step = bits;
                        } else {
                            pTrack->wait = bits;
                        }
                    } else {
                        pTrack->step = (s8)(code << 1) >> 1;
                    }
                }
                pTrack->value += pTrack->step;
            }
            if (blendFrames == 1) {
                *pTrack->pValue = pTrack->value;
            } else {
                u16 value = *pTrack->pValue;

                if (pTrack->isAngle != 0) {
                    *pTrack->pValue = BattleInterpolateAngle((s16)value, (s16)pTrack->value, blendFrames);
                } else {
                    *pTrack->pValue = value + ((s16)pTrack->value - (s16)value) / blendFrames;
                }
            }
            i++;
            pTrack++;
        }
        if (pAnim->position == pAnim->pConfig->length && blendFrames == 1) {
            return 1;
        }
        return 0;
    }
}

// A swapped-out execution context: the register file BattleResumeTask restores
// (word 0x1C $gp, 0x1D $sp, 0x1E $fp, 0x1F $ra) and the stack it runs on.
typedef struct {
    /* 0x00 */ u32 regs[0x20];
    /* 0x80 */ u32 stackBase;
} BattleTask; // Size: 0x84

BattleTask *BattleCreateTask(u32 entry, u32 arg, u32 stackBase, s32 stackWords) {
    BattleTask *pTask;
    s32 i;
    u32 stackTop;

    HeapSetCurrentContentType(3);
    pTask = HeapAlloc(0x84, 2);
    for (i = 0x1F; i >= 0; i--) {
        pTask->regs[i] = 0;
    }
    pTask->stackBase = stackBase;
    pTask->regs[0x1C] = GetGp();
    stackTop = pTask->stackBase + stackWords * 4;
    pTask->regs[0x1F] = entry;
    pTask->regs[4] = arg;
    pTask->regs[0x1D] = stackTop;
    pTask->regs[0x1E] = stackTop;
    BattleResumeTask(pTask);
    return pTask;
}

void BattleFreeTask(void *pTask) {
    HeapFree(pTask);
}

// Handwritten assembly: saves the main stack pointer and the current task into pContext.
// Plain C gives these seven instructions in $v0/$v1; retail has $t0/$t1. No local cc1
// (gcc 2.6.0 to 2.8.0, -O0 to -O3) takes $t0 in a leaf while $v0 and $v1 are free.
INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", BattleSaveTaskGlobals);

// Handwritten assembly: writes them back. Plain C gives the same instructions in $v0, not $t0.
INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", BattleLoadTaskGlobals);

INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", BattleResumeTask);
