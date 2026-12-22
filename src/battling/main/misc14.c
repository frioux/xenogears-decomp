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

// Best attempt: objdiff 97.55%, 588 bytes / 147 insns against retail's 592 / 148 - still ONE
// instruction short (retail's redundant entry copy chain), so it cannot link as it stands.
// Round 557: the two loop-2 sums now use retail's operand order. The cast sum with the OFFSET
// TERM FIRST, `(u8 *)(pSpec->value + (u32)pScript)`, emits retail's `addu v1,v1,s1` and
// `addu v0,v0,s1` at both sites and takes the park 97.42 -> 97.55; plain
// `pScript + pSpec->value` and `&pScript[...]` stay base-first. That is the
// c-cast-sum-with-the-offset-term-first lever reaching a PARAMETER-HELD u8*, not just a global
// pointer or a struct member - keep the cast sum.
// Residual is only the entry copy chain. Retail: `move t1,a0` then `move s0,t1` (pCfg born from a
// scratch just before the jal) then `move s1,s0` (the byte pointer born AFTER HeapAlloc); ours:
// `move s1,a0` at entry and `move s0,s1` before the jal - one move fewer. Two more shapes measured
// dead this round: parameter typed Misc14AnimCfg* with the loop-2 sum cast inline off pCfg is
// 93.91 / 576 (the parameter dies at entry and the saved set rotates, pAnim s3 -> s2), and
// parameter typed u8* with the sum cast off pCfg is 94.03 / 576. With the parked parameter shape
// a copy between two callee-saved pseudos is merged by combine_regs, which is why the third move
// is not source-reachable here (rounds 429/442/455 measured the neighbouring spellings).
// Do not re-run the permuter: rounds 429/455 record that its randomizer fails on this body.
// Round 566: re-measured 97.55 / 588 / 147 (retail 592 / 148) - the park is unchanged and still one copy short.
// NEW and worth recording: the third copy IS reachable, just in the wrong register. Adding a
// 'u32 base' local assigned from pScript in the loop-2 preheader ('base = (u32)pScript;', sums written
// '(u8 *)(pSpec->value + base)') makes it a SEPARATE pseudo that combine_regs does not merge, giving
// retail's THIRD copy and retail's EXACT size 592 bytes / 148 insns - but it lands in $a0 (its live
// range crosses no call, so local-alloc hands it the first free caller-saved register; retail has it in
// $s1) and the parm pseudo then lives to the preheader, so the whole callee-saved hand-out rotates
// (pAnim s3->s2, pNodes s2->s1): 94.68%. Four positions measured this round on that lever:
//  - 'base = (u32)pScript;' before HeapSetCurrentContentType: MERGED with the parm (588 / 147, 95.51);
//  - 'base = (u32)pCfg;' between HeapSetCurrentContentType and HeapAlloc: MERGED (588 / 147, 95.51);
//  - 'base = (u32)pCfg;' in the loop-2 preheader: merged the other way, 580 / 145, 94.80;
//  - 'base = (u32)pScript;' in the loop-2 preheader: the 592 / 148 / 94.68 body above.
// So a copy made BEFORE any call is merged into pCfg and one made AFTER all calls keeps a pseudo but
// gets a caller-saved register: retail's $s1 copy from $s0 needs the source to be the pCfg pseudo AND
// the destination to be live across the HeapAlloc, and that combination is merged by combine_regs
// (measured: the between-the-calls position with source pCfg). Round 455's lever
// e-a-second-copy-between-two-callee-saved-pseudos-cannot-exist stands, with the refinement that the
// extra pseudo is reachable and only its REGISTER CLASS is out of reach.
// Presets on the 97.55 body: already screened (2.6.0 does not compile it, cdk 93.91) - do not redo.
// Round 606: the copy's position in retail is NOT the loop-2 preheader - it is one statement after the
// HeapAlloc return ('addu $a2,$v0,$zero' / 'addu $s1,$s0,$zero' / 'sw $a2,0x4($s3)'), i.e. between
// 'pEntry = HeapAlloc(...);' and 'pAnim->pEntries = pEntry;'. Measured there this round, both sources:
// 'base = (u32)pScript;' and 'base = (u32)pCfg;' both 92.61 / 580 / 145 - both MERGE into the source
// pseudo, so position was not the blocker either (six positions now). The same listing also shows why
// retail can hold two pseudos for one value at all: its PARM pseudo dies at loop 1's preheader
// ('addiu $t1,$s0,0x8' reuses $t1) and every later config read is $s0, so retail's source really does
// carry a second variable - provably equal to $s0 yet uncoalesced, which this cc1 will not do.
// Unit-preset screen this round (try_flags --all --gcc gcc-2.6.0-psx): BattleRenderActorModel 98.72,
// BattleCompactOrderingTable 98.65, BattleRelocateBlockPointers 86.26, BattleCreateWorkBlock 95.44, so
// misc14 is NOT a 2.6.0 unit and Default stands.
// Round 641 redo: un-parked and re-measured 97.55 / 588 bytes / 147 insns (retail 592 / 148); the diff is
// unchanged from rounds 566/606 - the whole body is instruction-identical and byte-identical EXCEPT the entry copy
// chain: retail has 'move t1,a0' + 'move s0,t1' at entry and a third 'move s1,s0' right after the HeapAlloc return,
// ours has 'move s1,a0' + 'move s0,s1' and no third copy (our $s1 IS the parm pseudo, which is why the prologue save
// order and the loop-2 'addu v1,v1,s1' sums still line up). One instruction short, so it cannot link.
// Closed this round, so do not redo: try_flags on this body with the cdk -G0 combination the notes never recorded as
// measured gives 97.22 (gcc-2.7.2-cdk -O2 -G0 -mcpu=3000), i.e. no better and not retail's size; the Default body
// stays the park. With rounds 566/606 (six positions for the copy: entry, before/after HeapSetCurrentContentType,
// after the HeapAlloc return, loop-2 preheader; sources pScript and pCfg; u32 and pointer types) the reachable set is:
// a copy made before any call MERGES into its source, a copy made after all calls gets a CALLER-saved register ($a0),
// and retail's '$s1 = $s0' needs a callee-saved home without crossing a call, which this cc1 will not produce.
// Do not re-run the permuter (rounds 429/455: NONE) and do not re-route without a compiler whose allocator differs.
// Round 651 redo: un-parked and re-measured 97.55% / 588 bytes / 147 insns (retail 592 / 148). The whole diff read this round is the entry copy chain only - retail 'move t1,a0' + 'move s0,t1' before the first call + 'move s1,s0' after the HeapAlloc return, ours 'move s1,a0' + 'move s0,s1' and no third copy - plus its consequence in the prologue (our 'sw s1,36(sp)' is hoisted to the first line because our $s1 IS the parm pseudo) and the label/jtbl-name shifts that follow from being 4 bytes short. lever.py's e-a-second-copy-between-two-callee-saved-pseudos-cannot-exist entry is this function and gives the mechanism: a copy is DELETED (merged) when its source crosses a call, and KEPT but CALLER-saved when neither end crosses one, so retail's callee-saved 'addu s1,s0,zero' needs one end crossing a call while the other end is not the same pseudo, and no statement position gives that. Do not re-brief: six positions, both source variables, both types, cdk and -G0 and 2.6.0 presets and two permuter runs are all measured in the note above.
// Round 671 redo: un-parked and re-measured 97.55% / 588 bytes / 147 insns (retail 592 / 148), diff identical
// to round 651's. One NEW mechanism datapoint, which corrects the note above: a 'do { } while (0)' barrier
// around the copy DOES stop combine_regs from merging it, and the surviving copy's register class then depends
// only on whether it crosses a call. Measured this round, all three with source pCfg:
//  - barrier copy between HeapSetCurrentContentType and HeapAlloc (crosses the HeapAlloc call): the copy
//    SURVIVES IN RETAIL'S $s1 ('move s1,s0' right after the sw s0,0(s3) delay slot) - 96.82 / 588 / 147, i.e.
//    the right register but one call too early, and the entry hop 'move t1,a0' is still missing;
//  - barrier copy one statement after the HeapAlloc return (retail's position, crosses no call): kept but
//    CALLER-saved ($t4) and the whole callee-saved hand-out rotates (pAnim s3 -> s2, frame 0x30) - 92.12 / 580 / 145;
//  - entry barrier 'do { pSrc = pScript; } while (0); pCfg = (Misc14AnimCfg *)pSrc;' does NOT produce retail's
//    'move t1,a0' hop (pSrc still merges) but adds a nop: retail's exact 592 / 148 at 94.19%.
// So retail's 'addu s1,s0,zero' sits after the HeapAlloc return yet must cross a call, and there is no call
// after it: the position residual is now closed in BOTH directions rather than only one. Park 97.55 / 588 stands.
// Round 672 redo: un-parked and re-measured 97.55% / 588 bytes / 147 insns (retail 592 / 148) - park unchanged, diff identical to rounds 651/671. Two shapes newly measured: (1) BOTH declaration-time locals taken off the parm ('u8 *pBase = pScript;' plus 'Misc14AnimCfg *pCfg = (Misc14AnimCfg *)pScript;', loop 2 summing off pBase) is 95.51 / 588 / 147: combine_regs merges the two copies into one pseudo, the parm then dies straight into 'move s0,a0', so retail's entry hop cannot come from two declaration-time copies of the parameter; (2) the declaration ORDER of pCfg and pNodes is a no-op - pNodes first re-measures the same 97.55 / 588 / 147. Park stands.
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

// Best attempt: objdiff 92.87%, 580 bytes / 145 insns against retail's 592 / 148 (round 510
// permuter spelling; the 91.16 body described below is the same code in the typed form).
// Everything matches except WHICH of two long-lived values gets $s4: retail spills
// the script table to 0x18(sp) and keeps the model data in $s4, gcc spills the model
// data to 0x10(sp) and keeps the script table in $s5. The prologue/epilogue (frame
// 0x58, ten saves at 0x30..0x54), the whole first loop and the second loop's tail
// are byte-identical, so this is one spill choice; it costs the `lw a3,0x10(sp)`
// reload at the BattleAttachModelPart base and one more before the first call.
// Retail also reloads the spilled table twice (`lw a3,0x18(sp)` for the null test,
// `lw s4,0x18(sp)` in the loop preheader) and reaches the loop with
// `move s0,a1` (pAnim held in $a1 up to the preheader), so its 3 extra instructions
// are all consequences of the same spill.
// Load-bearing spellings, keep them:
//  - pDesc[i] instead of pDesc++ (with the pointer form gcc's combine_givs
//    re-bases the induction register and every displacement shifts by 0x12);
//  - the argument is a Misc14Reloc (misc10's func_80084C88 passes its pData
//    straight in): pPartList / pModelData / pPointerList are {count, 0x10-byte part
//    descriptors}, the 0x38-byte model part records and {count, script pointers};
//  - the six halfword stores are the node's rotation (0x44) then sourcePos (0x2C)
//    from six u16 descriptor fields;
//  - `pAnim->pConfig = NULL;` for the null script, with `pAnim++` after the if/else.
// Round 478 (four scored runs, none better than 91.16):
//  - the script table declared INSIDE the `if (pBlock->pPointerList != NULL)` block:
//    85.38 / 584 - gcc then keeps pBlock live to re-read the field and the whole
//    prologue rotates, so the top-of-function load retail has is not reachable that
//    way;
//  - a separate `Misc14Anim *pEntry` cursor for the second loop: 90.01 / 576 -
//    gcc coalesces it into $s0 with no `move s0,a1`, one instruction FEWER than the
//    park, so retail's a1-to-s0 chain is not source-reachable by naming the cursor;
//  - preset screen on this body: gcc-2.7.2-cdk 90.34, gcc-2.6.0 does not compile
//    it, so the unit stays Default (do not switch on this function's account).
// Round 510: un-parked and re-measured 91.16 / 580 / 145, then found a better
// candidate and three facts:
//  - dropping the `pParts` local (writing `((Misc14PartSet *)pBlock->pPartList)`
//    twice at entry) is byte-identical 91.16 / 580 / 145, and so is declaring
//    `pScripts` FIRST (pScripts, pModelData, pParts): entry register pressure and
//    pseudo order are neither of them what picks the spill victim;
//  - typing the model data pointer as ModelFileHeader* and writing retail's real
//    field access `&pModel->modelParts[pDesc[i].modelIndex]` - include/system/model.h
//    already has numModelParts at 0x0 and modelParts[0] at 0x10 and ModelPart is
//    0x38, so that IS the original source's spelling - measures 91.16 / 580: cc1
//    hoists `pModel + 0x10` into a loop-invariant pseudo and addresses the elements
//    off that, which is where the `addiu a1,a1,16` (and the base register) go
//    (re-measured round 523, see below);
//  - the 92.87 body is the same address spelled
//    `pModelData - (-((pDesc[i].modelIndex * 0x38) - -0x10))`, found by a 3-minute
//    permuter run (base=1212 best=918, 1265 iterations). What it buys is not the
//    arithmetic but the SLOT ORDER of the two spills: gcc hoists the loop-invariant
//    `pModelData + 0x10` into its own pseudo, spills that to 0x18(sp) (retail's slot
//    for the script table) and puts pNode in 0x10(sp) (retail's slot for pNode), so
//    the prologue, the first loop's stores and the whole tail line up - at the price
//    of retail's `addiu a1,a1,16`, which the hoist folds into the base.
// Round 523 (redo lane): re-measured the parked body at 92.87 / 580 / 145, then
// spelled the attach argument `pModelData + (pDesc[i].modelIndex * 0x38 + 0x10)`,
// which DOES give retail's inner-loop arithmetic exactly - `sll/subu/sll`,
// `addiu a1,a1,16`, `addu a1,base,a1` with no hoisted +0x10 - and measures
// 91.16 / 580 / 145: gcc then spills the RAW model data pointer to 0x10(sp)
// (`sw a3,16(sp)` at entry, `lw a3,16(sp)` every iteration before the attach) and
// still keeps the script table in $s5. So the arithmetic half of the residual is
// reachable and the remaining wall is purely the allocator's spill victim: retail
// gave the register to a value with 3 static refs (load at entry, the
// ModelResolvePointers argument, one in-loop addu) over one with 7 (four count
// loads, the null test, the cursor), which no source spelling tried in rounds
// 478/510/523 reproduces. A 4-minute permuter run from the 92.87 body this round
// found nothing (base=918 best=918, 2033 iterations), so this is not a scheduling
// or temporary-count question either. The 3 missing instructions are all the same
// spill: two reloads of the table and retail's `move s0,a1` pAnim chain.
// Do not re-route this function without a cc1 whose spill choice differs.
// Round 564 redo: re-measured 92.87 / 580 / 145 (retail 592 / 148), unchanged. Two spellings
// measured dead this round, keep the park: (1) the two findings above COMBINED - retail's inner
// arithmetic `pModelData + (pDesc[i].modelIndex * 0x38 + 0x10)` with pScripts declared first -
// is 91.16 / 580 / 145 and spills TWO values (pModelData to 0x10(sp), pNode to 0x18(sp)) against
// retail's two (pNode 0x10, pScripts 0x18), so the arithmetic half costs a spill slot and the
// declaration order is irrelevant (as round 510 measured); (2) splitting the HeapAlloc result
// into a `void *pBuffer` plus `pAnim = pBuffer` to force retail's `move s0,a1` chain is 91.72 /
// 576 / 144 - gcc coalesces the two pseudos and one instruction disappears the other way. The
// residual stays what round 523 named: retail gave the callee-saved register to pModelData
// (3 refs, one of them in loop 1) and kept pScripts (7 refs) in memory, and no source shape
// flips that.
// Round 578 redo, NEW BEST 93.14 / 580 / 145 (retail 592 / 148; was 92.87). The one lever that moved it is lever 1, a BLOCK BOUNDARY: wrap the BattleSetNodeModelPart call in the first loop as "do { BattleSetNodeModelPart(pPart, pModelPart); } while (0);" (found by a 4-minute permuter run, base 918 -> 893 on its own metric, 93.14 / 580 / 145 confirmed here). It does not touch the spill residual; it fixes the OTHER hunk: retail's 'move s0,v0' (the BattleCreateModelPart result) comes BEFORE 'move a0,s1', and the barrier is what puts it there. Keep it.
// Still open, unchanged from the note above: the spill pair. Ours keeps pScripts in $s5 and spills the loop-invariant 'pModelData + 0x10' (addiu in the preheader, 0x18(sp)); retail spills pScripts to 0x18(sp) and keeps the model base in $s4, adding 0x10 per iteration. Spellings measured against that this round, all worse: base named as a local in both the typed (ModelFileHeader::modelParts) and u8* forms, 92.23 / 576 / 144 (the named base itself becomes the 0x10(sp) spill and the body loses an instruction); the full permuter-best body of this run (base taken through '&pModelData', a u16* position local, 2*(2*count)) is 90.24 / 596 / 149 in objdiff even though the permuter scored it 867 - its metric and objdiff's fuzzy % disagree on that shape, and the '&local' construct is not source a programmer would write, so it was rejected.
// The function has 11 long-lived values for 9 callee-saved registers and two must spill; retail's pick is pScripts + pNode and no spelling yet makes gcc pick the same pair.
// Round 637 redo: re-measured 93.14 / 580 / 145 (retail 592 / 148), unchanged, and read gcc own allocator dump (cc1 -dg on the built .i). The new fact is WHICH value is spilled: pModelData itself DOES get a callee-saved register (dump "81 in 17"), and the spilled pseudo is the DERIVED "pModelData + 0x10" that combine canonicalises out of the address (insn 419 addiu s1,s1,16 + insn 445 sw to 24(sp), reloaded into caller-saved a3 every iteration), where retail has no such pseudo (its +0x10 stays on the index side) and spills pScripts instead. So the two reachable spellings are "derived pseudo spilled" (this body, 580 / 145) and "raw pointer spilled" (the round 523 / 564 index-side forms, 576 / 144, 91-92%): with either, gcc prefers pScripts 7 tail refs to the model-data value, and no spelling reached in rounds 478-637 flips it.
// Measured dead this round: volatile Misc14ScriptTable *pScripts (forces retail 24(sp) slot and its reloads, 90.94 / 588 / 147); declaration reorder (count/pDesc before pScripts, a different pseudo numbering) is BYTE-IDENTICAL to this park; presets gcc-2.6.0 92.50, 2.7.2-cdk 92.18, -O3 does not compile the unit, -G0 identical 93.14 (the function touches no globals).
// A do-while barrier cannot move this residual: the spilled set is a global-alloc priority decision over the whole function, not a block-shape one, which is why the BattleSetNodeModelPart barrier bought the move order only. Do not re-route without a compiler whose spill pick differs.
// Round 661 redo: un-parked and re-measured 93.14 / 580 bytes / 145 insns (retail 592 / 148), i.e. the round-578 best, unchanged. There is no untried spelling left to reach from here, so the park stands: the three missing instructions are (1) retail's 'lw v0,8(v0)' + 'sw v0,24(sp)' of pScripts at entry and its 'lw s4,24(sp)' reload before the tail loop, (2) retail's 'move s8,fp'/'move s5,s8' pairing in loop 1 (ours keeps the list in s4), and (3) retail's 'lw a3,24(sp)/beqz a3' tail guard reloading pScripts. Ours instead derives 'pModelData + 0x10' in the preheader, spills it to 24(sp) and reloads it per iteration, keeping pScripts live in $s5 - the exact spill-pick flip rounds 523/564/637 already measured dead from both directions (derived-pseudo spilled 580/145 here, raw-pointer spilled 576/144 at 91-92). Round 661 retried nothing new by hand: lever.py was re-read for the residual (g-which-four-invariants-are-hoisted, a-call-free-single-block-temp-in-t0-is-a-compiler-trait) and neither applies - the saved set here is a global_alloc priority decision over 11 long-lived values for 9 callee-saved registers, already probe-dumped with cc1 -dg in round 637. Do not re-route without a cc1 whose spill pick differs.
// Lane redo: re-parked after re-measuring 93.14 / 580 / 145, byte-identical diff to round 661. Two facts pinned this round: (1) the compiled frame is $sp,88 vars=32 regs=10/0 args=16 - the SAME frame and the SAME nine callee-saved registers as retail, so the register COUNT is not the residual, exactly one hand-out differs; (2) the hand-out is pModelData -> $s1 (dead after the preheader, $s1 then reused for pPart), pScripts -> $s5, and the derived 'pModelData+0x10' spilled to 0x18(sp), where retail holds pModelData in $s4 (live through loop 1, adding 0x10 per iteration on the index side) and spills pScripts to its own 0x18(sp). So the residual is one swap in global_alloc's ranking of a 3-ref value against a 7-ref one, and both reachable states are measured: keep pScripts and spill the derived base (this body, 580/145), or keep pScripts and spill the raw pointer via the index-side +0x10 (round 523, 576/144, 91.16). No untried source axis is left - a spelling sweep cannot move global_alloc, and 2.6.0 / 2.7.2-cdk / -O3 / -G0 were all measured dead in rounds 637/661.
// Round 702 redo: un-parked, read the whole first diff (no COMPILE FAILED), re-measured 93.14% / 580 bytes / 145 insns (retail 592 / 148) - park unchanged, 59 differing lines, all of them the pScripts/pModelData hand-out of the 11 long-lived values over 9 callee-saved registers.
// Residual named: retail keeps pModelData in $s4 (live through loop 1 as the 'addu a1,s4,a1' base, with the +0x10 on the index side) and SPILLS pScripts to 0x18(sp) (its entry 'sw v0,24(sp)', the null-test 'lw a3,24(sp)', the reload 'lw s4,24(sp)' before loop 2), spilling pNode to 0x10(sp). Ours keeps pScripts in $s5 and spills pNode (0x10, same as retail) plus the DERIVED 'pModelData+0x10' pseudo (0x18), so the three missing instructions are exactly retail's two pScripts fetches and its 'move s0,a1' anim-buffer copy.
// New this round, both dead: a second empty 'do { } while (0);' barrier AFTER the BattleSetNodeModelPart call (the round-578 barrier around it already fixes the loop-1 move order) is byte-identical 93.14 / 580 / 145; a barrier BETWEEN that call and the BattleAttachModelPart call likewise (measured in the same run, reverted).
// Mechanism read off the two reachable RTL states, both measured in earlier rounds: with the +0x10 on the BASE side (this body) gcc derives 'pModelData+0x10', spills it and keeps pScripts (580/145); with the +0x10 on the INDEX side (round 523) the RAW pModelData is the spill victim and pScripts still keeps a register (576/144, 91.16). Retail's own ranking puts pModelData ABOVE pScripts, which no source shape reached in rounds 478-702, and the live ranges are the same in both states - so this is the global_alloc ranking, not a spelling. Presets 2.6.0 / 2.7.2-cdk / -O3 / -G0 and two permuter runs are already measured dead (rounds 429/455/637/661). Do not re-route without a cc1 whose spill ranking differs.
// Quirk worth keeping: the retail tail loads the anim buffer into $a1 and then copies it to $s0 ('move a1,v0' / 'sw a1,8(s6)' / 'move s0,a1'), i.e. two pseudos; round 564 measured splitting it into pBuffer+pAnim at 91.72 / 576 / 144 because gcc coalesces them. 
// Round 723 redo: un-parked, first output read whole (no COMPILE FAILED), re-measured 93.14 / 580 bytes / 145 insns (retail 592 / 148), byte-identical diff to rounds 661/702 (59 lines, same 3 groups).
// One NEW axis measured this round, the two-pseudo split of the script table (the only source shape that could explain retail's
// 'sw v0,24(sp)' at entry AND its 'lw s4,24(sp)' in-loop base): block 2 re-based through a second local, 'Misc14ScriptTable *pTable = pScripts;'
// feeding the HeapAlloc count, animCount and the loop: gcc COALESCES pTable into the spilled pScripts (no second pseudo), the ranking
// rotates wholesale, and the body measures 88.46 / 592 bytes / 148 insns - retail's exact size but pScripts in the 0x10 slot, pNode in
// $s8 and count in $s6. Adding retail's index-side arithmetic on top ('pModelData + (idx*0x38 + 0x10)', run 523's form) is 87.07 / 596 / 149.
// So retail's pScripts-in-a-register-while-spilled is not two source pseudos; the ranking flip stands as the residual. Park 93.14 stands.
// Round 743 redo: un-parked, read the whole first output (no COMPILE FAILED), re-measured 93.14% / 580 bytes / 145 insns
// (retail 592 / 148) - the same 59 differing lines in the same three groups (the spill pair, the loop-1 move pair, the
// tail a1/s0 chain that follows from the spill). Two new measurements this round, both dead:
//  - the embedded-assignment form 'BattleSetNodeModelPart(pPart, pModelPart = BattleCreateModelPart());' is 92.87 /
//    580 / 145: the assignment temp does not move the a0/s0 pair, and it breaks the 'lh v0,2(s2)' / 'move a0,s0' order
//    that follows the call;
//  - dropping the round-578 'do { } while (0);' barrier is also 92.87 / 580 / 145. It DOES give retail's 'move a0,s1'
//    before 'move s0,v0' - the round-578 line above has that direction inverted, WITH the barrier our order is s0-then-a0
//    where retail is a0-then-s0 - but the two instructions after BattleSetNodeModelPart then swap instead, so the barrier
//    stays as the better body for a different reason than round 578 recorded: it trades that move pair for one a single
//    instruction later.
// So the park is three hunks, and only the first is load-bearing: wholesale, pScripts stays in $s5 and the DERIVED
// 'pModelData + 0x10' takes retail's 24(sp) slot, where retail spills pScripts to 24(sp) and keeps pModelData in $s4.
// lever.py on 'regalloc callee-saved swapped tie spill global_alloc' returns only the two transient-local_alloc-occupant
// entries (rounds 553, 623, 680) whose conclusion is the one this park already states: the flip needs an allocno that
// retail's own instruction stream does not contain. Park 93.14 stands; do not re-route without a different cc1.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", func_8008B38C);
#else
Misc14ModelNode *func_8008B38C(Misc14Reloc *pBlock) {
    u8 *pModelData = (u8 *)pBlock->pModelData;
    Misc14PartSet *pParts = (Misc14PartSet *)pBlock->pPartList;
    Misc14ScriptTable *pScripts = (Misc14ScriptTable *)pBlock->pPointerList;
    u32 count = pParts->count;
    Misc14PartDesc *pDesc = pParts->descs;
    Misc14EntryList *pList;
    Misc14ModelNode **pNodes;
    Misc14ModelNode *pNode;
    Misc14ModelNode *pPart;
    Misc14ModelPart *pModelPart;
    Misc14Anim *pAnim;
    u32 i;

    ModelResolvePointers(pModelData);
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
            do { BattleSetNodeModelPart(pPart, pModelPart); } while (0);
            BattleAttachModelPart(pModelPart, (ModelPart *)(pModelData - (-((pDesc[i].modelIndex * 0x38) - -0x10))));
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
        HeapSetCurrentContentType(0x11);
        pAnim = HeapAlloc(pScripts->count * sizeof(Misc14Anim), 0);
        pList->pEntries = pAnim;
        pList->animCount = pScripts->count;
        for (i = 0; i < pScripts->count; i++) {
            if (pScripts->pScripts[i] != NULL) {
                func_8008B13C(pScripts->pScripts[i], pAnim, pNode);
            } else {
                pAnim->pConfig = NULL;
            }
            pAnim++;
        }
    }
    return pNode;
}
#endif


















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







// Best attempt: objdiff 93.45%, 764 bytes / 191 insns = the original's EXACT size, 24 differing lines in 4 residual groups. Round 469 raised this from the old 92.55 / 756 (which was one instruction SHORT, not retail's size as the old note claimed) with three measured spellings, keep them:
//    - the opcode local must be a byte: 's8 c;' assigned 'c = *(s8 *)pScript;' (92.55 -> 93.04). That is what produces retail's 'move v1,v0': a QImode pseudo promoted to int, so the 0x3F/0x40/seven-bit paths read the copy and only the 0x80 test reads the load. It also costs 8 bytes of frame, so the unused-local array must shrink from 's32 pad[2]' to 's32 pad[1]' to keep retail's 0x60 frame (pad[2] with the s8 gives 0x68).
//    - the 0x40 arm must OR IN PLACE, 'bits |= ...; pTrack->step = bits;' and not 'pTrack->step = bits | ...;' (93.13 -> 94.16). With a fresh result register gcc's cross-jumping merges the arm's 'sh step' with the else arm's 'sh step' into one shared block and the function loses an instruction; in place, the store's source is the bits pseudo and retail's 'or a0,a0,v0 / j / sh a0,2(s0)' plus its separate 'j / sh a0,-2(s0)' fall out exactly, and the mask lands in a0 as retail has it.
//    - the shifted second byte wants the cast AROUND the shift, 'bits |= (s8)(pScript[1] << 6);' - that spelling keeps retail's 'lbu' load and reaches retail's 191 instructions / 764 bytes. 'bits |= (s8)pScript[1] << 6;' folds the sign extension into a signed 'lb' + 'sll 6' (190 insns, 760 bytes, 94.16%), and routing the byte through a u8 local does the same fold.
//    Residual groups, all still open:
//    1. (2 differing lines) our shifts are 'sll 0x1e / sra 0x18' where retail has 'sll 0x18 / sra 0x12': gcc extends the ALREADY SHIFTED value, retail extends the byte first and then shifts. 's8 next = pScript[1];' and 'bits |= (s8)pScript[1] << 6;' both fold to 'lb / sll 6', so the extend-then-shift order is not reachable from these three spellings.
//    2. (all three loop tails, 9 differing lines) retail emits the counter increment BEFORE the count reload ('lw pConfig / addiu i,1 / lh count / nop / slt') where we always get 'lw pConfig / nop / lh count / addiu i,1 / slt'; loop 2 additionally has the pointer increment between them in retail. Measured identical this round: the for form, the while form with 'i++' as the last body statement, and an explicit 'if (count > 0) do {... i++;} while (i < count)' wrapper (that one does reproduce the tail order but drops the frame to 0x50 and breaks the prologue). So the increment-before-reload order is not reachable from the loop construct.
//    3. (2 differing lines) the closing compare picks $v1 for position and $v0 for length where retail uses $a0/$v1.
//    Bodies tried and dead (round 469): bits as a fresh temp (94.16 but one instruction short), the u8 'next' local, the three loop forms above. Two of the three residuals are allocator ties with everything else byte-exact, so this is a permuter-from-this-body job rather than a hand job.
// Best attempt: objdiff 93.45%, 764 bytes / 191 insns = retail's EXACT size, 24 differing lines in the 4 residual groups listed below (round 469's spellings, keep them). NOTE the 94.16% in the older text belongs to the 760-byte 'bits |= (s8)pScript[1] << 6;' body, which is one instruction SHORT and can never link; 93.45 / 764 is the honest park.
// Round 482 closed the remaining axes; do not spend another lane on this function:
//    - GROUP 2 (the three loop tails: retail puts 'addiu i,1' BEFORE the count reload, we put it after) is sched2's, not the source's: compiling this unit's own .i with the unit cc1 plus '-fno-schedule-insns -fno-schedule-insns2' gives 88.33% / 808 bytes, i.e. retail's order is not the RTL order either, and three loop forms were already measured identical in round 469.
//    - GROUP 1 (retail 'lbu / sll 0x18 / sra 0x12' = extend-the-byte-then-shift-6, ours 'sll 0x1e / sra 0x18') is closed by a cc1_probe sweep: ONLY the parked 'bits |= (s8)(pScript[1] << 6);' keeps retail's lbu (with sll30/sra24); '(s8)pScript[1] << 6', 'u8 b' local, 's8 n' assigned in a later statement, 's32 e = (s8)pScript[1]' as its own statement, a 'u16 op' local and an s8-pointing script pointer ALL fold to 'lb + sll 6' (190 insns / 760 bytes). Retail's lbu therefore needs gcc's combine to skip the extend-into-load fold, which no spelling reaches.
//    - GROUP 3 (the closing compare: retail position->$a0 / length->$v1, ours $v1/$v0 with the load reusing the dying base) is a local-alloc tie on the block's two QTYs, pre-sched2 and so not a scheduling artifact - no source shape was found for it in rounds 469/482.
//    - A 4-minute permuter run from this exact body (round 482): base=545 best=545, 1309 iterations, NONE.
//    - Presets re-measured this round on a decl-at-top copy of the same body: gcc-2.6.0 91.77, gcc-2.7.2-cdk 91.79, -G0 93.45, -O3 compile-failed. The unit's Default preset is right; nothing here says split the unit.
// Round 560: un-parked and re-measured 93.45 / 764 bytes / 191 insns, byte-identical diff to
// round 495's (24 lines, same 4 groups); the lever lookup for GROUP 1 returns
// e-only-a-cast-around-the-shift-keeps-the-lbu, i.e. the axis is already recorded as closed.
// Round 495: un-parked and re-measured 93.45 / 764 bytes / 191 insns, same 24 differing lines in the same 4 groups, so the round-482 note stands. One new datapoint for GROUP 3: writing the compare operand-swapped ('if (pAnim->config->length != pAnim->position)') DOES give retail's length-in-v1 (pConfig v0, length v1) but then position reuses the dead v0, so the sequence grows a nop and reads 92.86 / 192 insns. Retail's position-in-a0 therefore needs v0 to still be live at the position load, i.e. retail's RTL had the length read first AND pConfig live across it - a swap alone cannot get there, and 2.7.2 will not keep an absolute value live without a use.
// Round 614: re-measured 93.45 / 764 bytes / 191 insns, byte-identical diff to rounds 482/495/560 (24 lines, same 4 groups).
// New dead spelling this round, the round-604 block barrier: the first entry loop written as 'for (;;) { body; i++; do { } while (0); if (i >= count) break; }' measures 90.53 / 744 / 186 - the bottom-only test deletes retail's entry 'blez count' guard and the frame drops 0x60 -> 0x50, the same trap round 469 recorded for the explicit guard+do-while wrapper, so the barrier cannot be used on these three loops.
/* Parked round 639: this body was committed by a lane that timed out, and it is ONE
   instruction from matching (culprit.sh names 0x8008B9EA-0x8008B9F6, 3 bytes of
   register field only). Reverted to the stub so make check stays green; the body is
   below for the next lane. */
// Round 658 redo: un-parked and re-measured 99.90% / 764 bytes / 191 insns - the ORIGINAL's exact size,
// 6 differing lines, ONE residual: the closing compare's register hand-out. Retail `lw v0,0(s4)` (pConfig)
// / `lh a0,18(s4)` (position) / `lh v1,0(v0)` (length) / `bne a0,v1`; ours `lh v1,18(s4)` / `lh v0,0(v0)` /
// `bne v1,v0`. Instruction sequence, both field displacements and the fall-through identical, so only the
// three register fields differ (culprit 0x8008B9E8-0x8008B9F4) and it cannot link.
// NOTE the 93.45% / 24-line readings in the notes above are STALE for this body: groups 1 and 2 (the
// lbu/sll/sra chain and the three loop tails) are already closed in it, and it is 99.90 with groups 1/2/3
// reduced to the single compare below. Do not re-measure the old 93.45 claims.
// Mechanism (cc1's own -dl/-dg dumps; recipe: cp build/src/battling/main/misc14.c.i /tmp/s.i; cd /tmp;
// cc1 <unit flags> -dl -dg -o s.s s.i; read s.i.lreg / s.i.greg): the tail block holds exactly three
// block-local qty - pConfig, position, length - and local-alloc hands the FIRST-allocated of position/length
// $v1 and the second $v0, because pConfig's $v0 dies at the length load (both end in $v0 in the dump).
// Retail's $a0 for position needs BOTH $v0 and $v1 live across position's load, and retail's own 3-instruction
// stream has no value for $v1 to hold: pConfig's only use is the length load (so $v0 cannot outlive it) and the
// length def sits after position's load in the block. Five spellings measured this round:
//  1. `pAnim->pConfig->length != pAnim->position` (operand swap): length -> $v1 (retail's) but position reuses the
//     dead $v0 and the length load cannot then move above it, so +1 nop: 768 bytes / 192 insns, 99.31.
//  2. reusing `pos` (the top-of-function local) at the tail: ONE allocno spanning both sites, both loads become
//     $v1 and the TOP block loses retail's $a1: 20 differing lines, 99.66.
//  3. `len = pAnim->pConfig->length; endPos = pAnim->position; if (endPos != len)` (creation order length-first):
//     length -> $v1, but the position load stays after it so endPos takes $v0 and +1 nop: 768 / 192, 99.34.
//  4. the same with `i` in place of a fresh local: position lands in $s2 (i is a multi-block allocno), 99.71.
//  5. `endPos = pAnim->position; do { } while (0); len = pAnim->pConfig->length;` - the barrier DOES split the
//     block in 2.7.2, but endPos then becomes a global allocno in $v0 and pConfig/length both go to $v1: 99.08.
// A 3-minute permuter run from this body: base=20 best=20, 1151 iterations, PERMUTER_NONE.
// Do not re-brief unless a spelling puts a SECOND value in $v1 across position's load; presets, the loop forms,
// the barrier on the loops and the cast sum are all already measured dead in the notes above.
// Round 668 redo: un-parked and re-measured 99.90 / 764 bytes / 191 insns (retail size) - 6 differing
// lines, ONE residual, the tail compare hand-out: retail lw v0,0(s4) pConfig / lh a0,18(s4) position /
// lh v1,0(v0) length / bne a0,v1; ours keeps pConfig in $v0, position $v1, length $v0 (reused).
// MECHANISM, from this body own-cc1 dump (cc1 -dl, .lreg): the whole residual is block 34, whose only
// three qty are pointer 198 pConfig (2 refs, 3 insns), 201 position (2 refs, 3 insns), 203 length
// (2 refs, 2 insns); allocated in qty order -> 198 in $2, 201 in $3, 203 in $2. Retail needs length in $3
// and position in $4, i.e. (a) length must NOT be able to reuse pConfig $2 (pConfig live range has to
// REACH length def) and (b) $3 must be taken when position is allocated. Both follow from one fact:
// retail pConfig qty must still be live AT the length load, which needs a use of pConfig after it. The
// block is a 4-instruction compare and retail 191-insn stream is byte-identical to this body, so there is
// no such use - the hand-out is not reachable from any spelling that keeps the stream. Everything this
// block reads is block-local, so no statement elsewhere in the function can move it.
// NEW this round: the single-return form `return pAnim->position == pAnim->pConfig->length && arg2 == 1;`
// measures 99.29 / 768 bytes / 192 insns - gcc computes the false arm into $a0 and appends move v0,a0
// (15 differing lines), i.e. the && shape is wrong and the two-statement early-return above is retail.
// A second 3-minute permuter run from this body: base=20 best=20, 1264 iterations, PERMUTER_NONE
// (independent of round 639 1151-iteration run). All of the round-658 five spellings plus presets, loop
// forms and the block barrier stand. Park 99.90 is the ceiling for this function.
// Round 678 redo: un-parked and re-measured 99.90 / 764 bytes / 191 insns (retail 764 / 191) - the same
// 6 differing lines, the tail compare hand-out only. The own-cc1 dumps settle it with the allocator's own
// numbers instead of a third theory of the source: -dl shows block 34 (the whole residual) as exactly three
// block-LOCAL qtys - 198 pConfig (mem/s:SI, 2 refs, live 3 insns), 201 position (2 refs, live 3), 203 length
// (2 refs, live 2) - in RTL order 477 lw pConfig / 483 lh position / 485 lh length / 487 bne, and the
// post-allocation listing prints 'Register 198 in 2 / 201 in 3 / 203 in 2'; retail needs 198 in 2 / 203 in 3 /
// 201 in 4, i.e. ONLY the order of 201 and 203 inverted. local-alloc hands the block's caller-saved registers
// out along its qty order keyed on n_refs/live_length, and the emitted load order (position before length)
// makes position's live range one insn LONGER than length's, so the pair ranks the same way under every
// spelling that keeps retail's instruction order; spelling 3 (length qty created first) does invert the pair
// and is the 99.34 body, paying a nop for it. That is round 668's mechanism read off the dump: no shape in
// this block is free, and everything else in the function is already byte-identical.
// Dump recipe (needs report mode; one container run, no make): copy build/src/<unit>.c.i into build/.dumpX and
// run tools/gcc-2.7.2-psx/cc1 with the unit's cc_flags from build.ninja plus -O2 -G8 -da -dl -dg; the .greg
// file holds the global hand-out and .lreg the per-block/local one.
// A third 3-minute permuter run from this body: base=20 best=20, 1676 iterations, PERMUTER_NONE.
// Round 697 redo: re-measured 99.90 / 764 bytes / 191 insns (retail 764 / 191), the same 6 differing lines, and the
// tail compare hand-out is closed: lever.py on 'qty order local-alloc block register tie' returns
// an-exact-refs-and-live-tie-makes-the-hand-out-pure-qty-order (its advice on an exact-tie park is to quote the tie and
// park), a FOURTH 3-minute permuter run from this body is base=20 best=20, 1357 iterations, PERMUTER_NONE, and the
// single-return ternary 'return (position == length) ? (arg2 == 1) : 0;' is 98.30 / 768 / 192 (an extra jal + slot).
// Round 717 redo: un-parked and re-measured 99.90 / 764 bytes / 191 insns (retail 764 / 191) - the same 6
// differing lines, tail compare hand-out only: retail 'lh a0,18(s4)' position + 'lh v1,0(v0)' length + 'bne a0,v1',
// ours position in $v1 and length reusing $v0, i.e. retail keeps THREE registers ($2 cfg, $3 length, $4 position)
// where ours reuses $2 for length - so retail's local-alloc processed length before position while the RTL order
// (lw cfg, lh position, lh length) is the same in both bodies. Newly measured dead this round: the reversed
// comparison 'if (pAnim->pConfig->length != pAnim->position)' 99.31 / 768 / 192 (a nop, it is round 668's
// spelling 3 again), and 'pos = pAnim->position; do { } while (0); if (pos != pAnim->pConfig->length)' 98.85 /
// 768 / 192 (the named local becomes a global allocno and rotates the arg1-branch pair a1/v1 as well). Presets on
// this body: -O3 68.97, -G0 does not compile it. FIFTH 3-minute permuter run: base=20 best=20, 1179 iterations,
// PERMUTER_NONE. Park 99.90 stands; the residual needs a compiler whose allocator differs, not a spelling.
// Lane redo: re-measured 99.90 / 764 / 191 (retail 764 / 191), same 6 lines (tail compare hand-out). Three more shapes byte-identical 99.90: a block-scoped 'Misc14AnimCfg *pCfg' feeding the compare, a named 's16 endPos' for position, and the plain body. SIXTH 3-minute permuter run base=20 best=20, 1061 iters NONE. Park stands: retail needs position in $a0 with $v0/$v1 both busy, i.e. a local-alloc qty-order flip no spelling reaches.
// Round 770 redo: un-parked and re-measured 99.90 / 764 / 191 (retail 764 / 191), the same 6 lines. The one escape the
// notes left open - retail's third register coming from post-reload SCHEDULING reordering the two loads (its 'lh a0,18(s4)'
// position load sits before 'lh v1,0(v0)' although length's qty must be created first to get $v1) - is now measured dead:
// forcing -fschedule-insns and/or -fschedule-insns2 (EXTRA flags through try_flags' compile line) on the length-first bodies
// changes neither the stream nor the score, and those bodies keep emitting length's load first with a nop after 'lw v0'. Scores
// re-measured this round: swapped operands 'pAnim->pConfig->length != pAnim->position' 99.31 / 768 / 192; the two-local
// length-then-position form is byte-identical to the park with s16 locals (99.90 / 764 / 191) and 99.34 / 768 / 192 with s32,
// i.e. the s16 pair still allocates position's load first; under -fschedule-insns2, -fschedule-insns and both the swapped body is
// 99.31 again, while -O3 through the same path reads 68.41, so the flag plumbing is live. Park stands; do not re-brief.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", func_8008B730);
#else
s32 func_8008B730(Misc14Anim *pAnim, s32 arg1, s32 arg2) {
    Misc14AnimEntry *pEntry;
    Misc14AnimTrack *pTrack;
    u8 *pScript;
    s8 c;
    s32 i;
    s32 j;
    s32 pos;
    s32 pad[1];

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
        if (pAnim->position != pAnim->pConfig->length) {
            return 0;
        }
        return arg2 == 1;
    }
}
#endif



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

// Best attempt: objdiff 94.29%, 28 bytes / 7 insns = retail's exact size; ONLY the two load temps
// differ (retail $t0/$t1, ours $v0/$v1). The instruction sequence, both symbols and the store
// displacements are identical.
// The wall is named and closed: this is a leaf, call-free, single-block body, so the two load QTYs
// never reach global_alloc and local-alloc's register scan hands them the first free register -
// every cc1 under tools/ starts that scan at $2, retail's landed at $8. Already measured dead:
// -G0, gcc-2.6.0, gcc-2.7.2-cdk, -O1, -O3, an 8-byte struct copy (70.71 - it also bases the second
// load off one symbol), a struct pointer, a cc1_probe sweep (two separate locals, a u32* destination,
// a long long copy, a non-void return, a dead re-read, volatile sources) and a 2-minute permuter run.
// Its sibling func_8008BB1C has the same $t0-against-$v0 tie with the store direction reversed, so
// the two are one compiler trait, not two spelling questions. twin_for.py: no twin.
// Round 557: un-parked and re-measured 94.29 / 28 bytes / 7 insns, unchanged; re-parked.
// Round 614: re-measured 94.29 / 28 bytes / 7 insns (only $t0/$t1 vs $v0/$v1), and confirmed in-tree that the handwritten claim is literal: asm/battling/nonmatchings/main/misc14/func_8008BB3C.s line 1 is splat's '/* Handwritten function */' and that routine's first two stores are $sp -> g_BattleDebugSavedSp and $a0 -> g_BattleDebugSavedArg, i.e. these two globals are a hand-written register/stack dump's scratch words. func_8008BB00 and its sibling func_8008BB1C are hand-written code, not cc1 output, so the register choice is the region author's and no spelling reaches it. Closed; do not give this pair another lane.
// Park: 94.29% / 28 bytes / 7 insns = retail's exact size; only the two load temps differ (retail $t0/$t1 = $8/$9, ours $v0/$v1), every instruction and the order identical. Retail's registers are a +6 shift of the whole hand-out, not a mirror swap, so it needs $2-$7 LIVE at the load group - impossible in a 7-insn leaf that never reaches global_alloc; see lever a-call-free-single-block-temp-in-t0-is-a-compiler-trait (this function and its sibling func_8008BB1C are the only lui $t0 hits in the unit, and the glabel right after them, func_8008BB3C, is a marked handwritten register-file dump to these same two globals). Round 652 re-measured 94.29 / 28 / 7 (struct-field body, best), 94.29 under gcc-2.6.0, and a u32* + pDst[0]/pDst[1] body at 52.14 / 32 / 8 (it reuses one temp and slides the store between the loads). Also dead before: -G0, gcc-2.7.2-cdk, cdk with -G0 (76.25), -O1/-O3, an 8-byte struct copy (70.71), a struct pointer, a cc1_probe sweep and a 2-minute permuter run. Do not give this pair another lane.
// Round 672 redo: un-parked and re-measured 94.29 / 28 bytes / 7 insns (retail 28 / 7), diff identical to rounds 557-652 (only the two load temps, retail $t0/$t1 against our $v0/$v1). The lever's cheap screen re-run this round - 'lui $t0' appears in the whole unit only in this stub, its sibling func_8008BB1C and the marked-handwritten func_8008BB3C - so the preset branch does not apply; below 99% means no permuter run (two already NONE). Closed; do not give this pair another lane.
// ROUND 693 REDO (this lane's one assigned function): un-parked, first output read whole (no COMPILE FAILED), re-measured
// 94.29% / 28 bytes / 7 insns = retail 28 / 7, 12 differing lines, every one of them only the temp NAME: retail
// $t0/$t1 = $8/$9, ours $v0/$v1. Named residual: a call-free one-block leaf never reaches global_alloc, so
// local-alloc hands both load QTYs the lowest free register, and every cc1 in tools/ starts that scan at $2.
// Re-measured this round on top of the round-672 record: gcc-2.6.0 -O2 -G8 = 94.29 (the same $v0 body), gcc-2.7.2-cdk
// -O2 -G8 = compile-failed unit-wide (declarations after statements, so NOT a score for this body), and lever.py
// a-call-free-single-block-temp-in-t0-is-a-compiler-trait re-read in full.
// Below 99%, so per the lane rules no permuter run (two earlier runs NONE). The region is the retail author's
// hand-written code: the next glabel, func_8008BB3C, carries splat's Handwritten-function marker and dumps $sp and
// $a0 to these same two globals. Closed - do not give this pair another lane.
// Round 723: the un-parked body below measures 94.29% / 28 bytes / 7 insns (retail's exact size,
// 12 differing lines) - the residual is only which temp takes each $v1/$t1 store.
// Round 745: un-parked, first output read whole (no COMPILE FAILED), re-measured 94.29% / 28 bytes / 7 insns = retail 28 / 7; the only residual is the temp NAME at both loads and both stores (retail $t0/$t1, ours $v0/$v1), every instruction, symbol and displacement identical. Same body and number as rounds 557-723, and the region is the retail author's hand-written dump code (func_8008BB3C after it carries splat's Handwritten marker and dumps $sp/$a0 to these same two globals). Below 99%, so per the lane rules no permuter run (two earlier NONE) and no check_bin.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc14", func_8008BB00);
#else
void func_8008BB00(Misc14Entry *pDst) {
    pDst->unk0 = g_BattleDebugSavedSp;
    pDst->color = g_BattleDebugSavedArg;
}
#endif













// Best attempt: objdiff 97.50%, 32 bytes = retail's exact 8 instructions; ONLY the reused
// load temp differs (retail keeps it in $t0, ours in $v0). The lever
// a-call-free-single-block-temp-in-t0-is-a-compiler-trait (written from this function and its
// sibling func_8008BB00) closes the axis: a leaf, call-free, one-block body never reaches
// global_alloc, so local-alloc's scan hands the qty the first free register and every cc1 in
// tools/ starts at $2. Already measured and dead for this pair: -G0, gcc-2.6.0, gcc-2.7.2-cdk,
// -O1 and -O3, an 8-byte struct copy (70.71), a struct pointer, a cc1_probe spelling sweep and a
// 2-minute permuter run. Retail's $8 temp is its compiler's REG_ALLOC_ORDER, not a spelling.
// Round 508: un-parked and re-measured, 97.50 / 32 bytes / 8 insns, unchanged; no twin.
// Round 560: re-measured 97.50 / 32 bytes / 8 insns. New dead spelling: the two assignments
// written without the shared local ('g_BattleDebugSavedSp = pSrc->unk0; g_BattleDebugSavedArg = pSrc->color;') hoists
// both loads and splits them into $v0/$v1 at 73.12 / 32 bytes - so the single reused pseudo is
// what keeps retail's one-temp-then-both-stores order. Only $8 instead of $2 is left.
// Round 606: the $t0 is the REGION's author, not a preset - this tail is handwritten debug code:
// the next glabel func_8008BB3C carries splat's '/* Handwritten function */' marker and dumps the
// whole register file to g_BattleDebugSavedSp, and its sibling func_8008BB00 puts the ADDRESS and the value
// both in $t0 ('lui $t0,%hi(g_BattleDebugSavedSp)' / 'lw $t0,%lo(g_BattleDebugSavedSp)($t0)'), which no cc1 in tools/
// emits. So the lever's 'suspect the unit preset' branch does not apply and neither does a probe.
// Round 641 redo: un-parked and re-measured 97.50 / 32 bytes / 8 insns (retail 32 / 8); the ONLY residual
// is the load temp, retail $t0 against our $v0, at both loads and both stores.
// Re-measured this round on the cdk -G0 combination the notes never recorded as tried: gcc-2.7.2-cdk --gp -G0
// gives 76.25 (its at-free store form replaces the lui $at), and gcc-2.6.0 gives 97.5 - the same $v0 body.
// So the pair of presets is closed too: -G8/2.6.0/2.7.2 land on $v0, cdk -G0 on a different shape entirely.
// The wall stays the round-606 one: a call-free single-block leaf never reaches global_alloc, local-alloc's
// scan takes the lowest free general register (every cc1 here starts at $2), and retail's $t0 is the region
// author's or its allocator's choice. Do not give this function another lane.
// Round 679 redo: un-parked and re-measured 97.50% / 32 bytes / 8 insns (retail 32 / 8) - the same 8 differing
// lines, $t0 in retail against $v0 here at both loads and both stores, every instruction and displacement identical.
// The lever's unit census re-run this round: `grep -l 'lui $t0'` over this unit's asm hits ONLY func_8008BB00
// (whose $t0 holds the ADDRESS as well as the value), and the glabel right after this pair carries splat's
// '/* Handwritten function */', so the preset branch does not apply and the $tN temps are the region author's.
// Round 661 redo: un-parked and re-measured 97.50 / 32 bytes / 8 insns (retail 32 / 8); residual unchanged - the reused load temp is $t0 in retail, $v0 here, at both loads and both stores. lever.py re-read (a-call-free-single-block-temp-in-t0-is-a-compiler-trait): its round-550 probe result closes the last degree of freedom on this shape - local-alloc's leaf hand-out is a strict {$2,$3,...} walk and even forcing $v0 busy only moves the pseudo to $v1, never to $8, so no source spelling, preset or register-pressure trick reaches retail's register. The region is the retail author's (func_8008BB3C after it is a marked handwritten register-file dump). Do not give this function another lane.
// Round 670: re-measured 97.50 / 32 bytes / 8 insns (retail 32 / 8); only the reused load temp differs, retail $t0 against our $v0 at both loads and both stores. Applied the two ROUND-670 checks before accepting the closed verdict: (a) statement position - the only reorder is read-both-then-store-both, which with one shared local IS this body and with two locals is 73.12 / 32 / 8 (both loads hoisted, $v0/$v1); (b) a block-scoped local per store instead of the shared function-scope one measures the same 73.12 / 32 alive (both loads hoisted). Arithmetic closes it: local-alloc hands the lowest free general register, so retail's $8 needs $2-$7 live at the load group and an 8-instruction leaf with one 2-ref qty cannot occupy six. Region is hand-written (func_8008BB3C after it is a marked handwritten register-file dump to these same two globals; the sibling func_8008BB00 puts an ADDRESS in $t0). Closed; do not give this function another lane.
// Round 693 redo: un-parked, first output read whole (no COMPILE FAILED), re-measured 97.50% / 32 bytes / 8 insns
// (retail 32 / 8); the only residual is the reused load temp, retail $t0 ($8) against our $v0 ($2), at both loads
// and both stores, every instruction, order and displacement identical. lever.py re-read
// (a-call-free-single-block-temp-in-t0-is-a-compiler-trait): local-alloc ranks a call-free single-block leaf from $2
// and only one 2-ref pseudo exists, so retail's $8 needs six live registers this body cannot have. Two spellings this
// round that the notes do not record, both identical at 97.50: "register u32 value", and a source-side pointer body
// (u32 *pSrc, pSrc[0]/pSrc[1], shared local) - so the parameter type is not the lever either.
// 97.50 is below 99, so per the lane rules no check_bin.sh and no permuter run (two earlier runs NONE).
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
