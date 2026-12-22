#include "common.h"
#include "psyq/libgte.h"
#include "system/memory.h"
#include "system/kernel.h"
#include "system/sound.h"
#include "psyq/libsn.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/inline_c.h"

// The word g_DebugTable names, read through its fixed address: as a literal address the
// load stays inside the wait loop below, where a symbol's would be hoisted out of it.
#define BATTLE_DEBUG_TABLE (*(s32 *)0x80010000)

extern void SoundFreeWdsEntry(SoundWDSEntry *pWds);
extern void SoundRemoveSedsEntry(void *pSoundFile);
extern SoundWDSEntry *g_BattleWdsEntry;
extern SoundWDSEntry *SoundLoadWdsFile(SoundWDSEntry *pWdsFile, s32 arg1);
extern void SoundAddSedsEntry(SoundFile *pSoundFile);
extern s16 SoundGetPendingSpuCommandType(s32 arg0);
extern void SpriteSetupAnimPackage(SpriteAnimPackage *pAnimPackage, SpriteAnimPackageFileHeader *pAnimPackageFile,
                                   SVEC2 tex, SVEC2 clut, u32 field_0x3C_1);
extern SpriteAnimPackage g_SpriteAnimPackageDirs6;
extern u8 g_BattleSoundArchiveLoaded;
extern u8 g_BattleActorArchiveReady;
// Prototyped on purpose: an implicit memcpy declaration makes cdk cc1 emit the
// memcpy-to-bcopy builtin (swapped arguments, `jal bcopy`), and retail calls memcpy.
extern void *memcpy(void *pDst, void *pSrc, u_int size);

// A packed battle archive buffer: the word at 0 counts the three header words that
// follow it plus one offset word per chunk, so a directory walk runs count - 3
// times over the offsets at 0x10. Each offset is relative to the buffer start and
// the chunk it points at begins with a signature word saying what the chunk holds.
typedef struct {
    /* 0x00 */ s32 dirWordCount;
    /* 0x04 */ u8 unk4[0xC];
    /* 0x10 */ s32 chunkOffsets[1];
} SoundArchiveBuffer;

void BattleCalcLookAtRotation(SVECTOR *pFrom, SVECTOR *pTo, u16 *pRot) {
    MATRIX mtx; // unused: reproduces retail's 0x20-byte stack slot
    VECTOR diff;
    VECTOR sq;
    s32 len;

    diff.vx = pFrom->vx - pTo->vx;
    diff.vy = pFrom->vy - pTo->vy;
    diff.vz = pFrom->vz - pTo->vz;
    Square0(&diff, &sq);
    len = SquareRoot0(sq.vx + sq.vz);
    pRot[1] = ratan2(diff.vz, diff.vx);
    pRot[2] = ratan2(diff.vy, len);
    pRot[0] = 0;
}
typedef void (*BattleVectorCallback)(VECTOR *pFrom, VECTOR *pTo);

extern void BattleAverageRotatedVectors(s32 group, s32 angle, SVECTOR *pPos, VECTOR *pOut);
extern s32 D_800D2FCC;

// Emits the trail segments for a direction-transform task: for each of the five
// rotation groups it averages the four source positions under the group's eight
// rotation matrices and hands the result to pCallback together with the previous
// one. partCount below 5 pads the source array up to five entries first.
void BattleEmitTrailSegments(s32 partCount, SVECTOR *pVectors, BattleVectorCallback pCallback) {
    VECTOR vecA;
    VECTOR vecB;
    SVECTOR vecC; // unused: reproduces retail's 0x60 frame
    s32 i;
    s32 n;

    D_800D2FCC = 0;
    if (partCount < 5) {
        if (partCount < 3) {
            if (partCount < 2) {
                return;
            }
            vecA.vx = pVectors[0].vx;
            vecA.vy = pVectors[0].vy;
            vecA.vz = pVectors[0].vz;
            vecB.vx = pVectors[1].vx;
            vecB.vy = pVectors[1].vy;
            vecB.vz = pVectors[1].vz;
            pCallback(&vecA, &vecB);
            return;
        }
        switch (partCount) {
        case 3:
            pVectors[3].vx = pVectors[2].vx;
            pVectors[3].vy = pVectors[2].vy;
            pVectors[3].vz = pVectors[2].vz;
            pVectors[4].vx = pVectors[2].vx;
            pVectors[4].vy = pVectors[2].vy;
            pVectors[4].vz = pVectors[2].vz;
            break;
        case 4:
            pVectors[4].vx = pVectors[3].vx;
            pVectors[4].vy = pVectors[3].vy;
            pVectors[4].vz = pVectors[3].vz;
            break;
        }
        partCount = 5;
    }
    BattleAverageRotatedVectors(0, 0, pVectors, &vecA);
    n = 0;
    for (i = 1; i != 8; i++) {
        if (i & 1) {
            BattleAverageRotatedVectors(0, i, &pVectors[n], &vecB);
            pCallback(&vecA, &vecB);
        } else {
            BattleAverageRotatedVectors(0, i, &pVectors[n], &vecA);
            pCallback(&vecB, &vecA);
        }
    }
    if (partCount >= 6) {
        n = 1;
        BattleAverageRotatedVectors(1, 0, &pVectors[n], &vecA);
        pCallback(&vecB, &vecA);
        for (i = 1; i != 8; i++) {
            if (i & 1) {
                BattleAverageRotatedVectors(1, i, &pVectors[n], &vecB);
                pCallback(&vecA, &vecB);
            } else {
                BattleAverageRotatedVectors(1, i, &pVectors[n], &vecA);
                pCallback(&vecB, &vecA);
            }
        }
    }
    for (n = 2; n < partCount - 5; n++) {
        BattleAverageRotatedVectors(2, 0, &pVectors[n], &vecA);
        pCallback(&vecB, &vecA);
        for (i = 1; i != 8; i++) {
            if (i & 1) {
                BattleAverageRotatedVectors(2, i, &pVectors[n], &vecB);
                pCallback(&vecA, &vecB);
            } else {
                BattleAverageRotatedVectors(2, i, &pVectors[n], &vecA);
                pCallback(&vecB, &vecA);
            }
        }
    }
    if (partCount >= 7) {
        n = partCount - 5;
        BattleAverageRotatedVectors(3, 0, &pVectors[n], &vecA);
        pCallback(&vecB, &vecA);
        for (i = 1; i != 8; i++) {
            if (i & 1) {
                BattleAverageRotatedVectors(3, i, &pVectors[n], &vecB);
                pCallback(&vecA, &vecB);
            } else {
                BattleAverageRotatedVectors(3, i, &pVectors[n], &vecA);
                pCallback(&vecB, &vecA);
            }
        }
    }
    n = partCount - 4;
    BattleAverageRotatedVectors(4, 0, &pVectors[n], &vecA);
    pCallback(&vecB, &vecA);
    for (i = 1; i != 8; i++) {
        if (i & 1) {
            BattleAverageRotatedVectors(4, i, &pVectors[n], &vecB);
            pCallback(&vecA, &vecB);
        } else {
            BattleAverageRotatedVectors(4, i, &pVectors[n], &vecA);
            pCallback(&vecB, &vecA);
        }
    }
    if (partCount >= 5) {
        vecA.vx = pVectors[partCount - 1].vx;
        vecA.vy = pVectors[partCount - 1].vy;
        vecA.vz = pVectors[partCount - 1].vz;
        pCallback(&vecB, &vecA);
    }
}
// One 16-byte row of the per-group direction matrix table: the four IR0 factors a
// rotation group applies to its four source vectors in turn.
typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ s32 unk4;
    /* 0x8 */ s32 unk8;
    /* 0xC */ s32 unkC;
} BattleDirectionMatrixRow; // Size: 0x10

extern BattleDirectionMatrixRow *g_BattleDirectionMatrix;

// Rotates one direction group's four source vectors, sums them into pOut and
// quarters the sum - the average a trail segment is built from. Group numbers
// eight matrix rows each, index picks the row inside the group.
void BattleAverageRotatedVectors(s32 group, s32 index, SVECTOR *pPos, VECTOR *pOut) {
    s32 vec[3];

    gte_lddp(g_BattleDirectionMatrix[group * 8 + index].unk0);
    vec[0] = pPos[0].vx;
    vec[1] = pPos[0].vy;
    vec[2] = pPos[0].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl((s32 *)pOut);

    gte_lddp(g_BattleDirectionMatrix[group * 8 + index].unk4);
    vec[0] = pPos[1].vx;
    vec[1] = pPos[1].vy;
    vec[2] = pPos[1].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl(vec);
    pOut->vx += vec[0];
    pOut->vy += vec[1];
    pOut->vz += vec[2];

    gte_lddp(g_BattleDirectionMatrix[group * 8 + index].unk8);
    vec[0] = pPos[2].vx;
    vec[1] = pPos[2].vy;
    vec[2] = pPos[2].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl(vec);
    pOut->vx += vec[0];
    pOut->vy += vec[1];
    pOut->vz += vec[2];

    gte_lddp(g_BattleDirectionMatrix[group * 8 + index].unkC);
    vec[0] = pPos[3].vx;
    vec[1] = pPos[3].vy;
    vec[2] = pPos[3].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl(vec);
    pOut->vx += vec[0];
    pOut->vy += vec[1];
    pOut->vz += vec[2];
    pOut->vx >>= 2;
    pOut->vy >>= 2;
    pOut->vz >>= 2;
}

void BattleFreeWdsEntry(void) {
    if (g_BattleWdsEntry != 0) {
        SoundFreeWdsEntry(g_BattleWdsEntry);
    }
    g_BattleWdsEntry = 0;
}

SoundFile *func_800C0FAC(SoundArchiveBuffer *pBuffer) {
    SVEC2 tex;
    SVEC2 clut;
    SoundFile *pSeds;
    SoundFile *pChunk;
    s32 *pEntry;
    SoundWDSEntry **pWdsEntry;
    s32 i;

    pSeds = NULL;
    pEntry = (s32 *)pBuffer;
    i = pEntry[0] - 3;
    pEntry += 4;
    for (; i > 0; i--, pEntry++) {
        pChunk = (SoundFile *)(*pEntry + (s32)pBuffer);
        switch (pChunk->magic) {
        case FILE_SIGNATURE('s', 'e', 'd', 's'):
            pSeds = pChunk;
            SoundAddSedsEntry(pSeds);
            break;
        case FILE_SIGNATURE('w', 'd', 's', ' '):
            BattleFreeWdsEntry();
            g_BattleSoundArchiveLoaded = 0;
            g_BattleActorArchiveReady = 0;
            pWdsEntry = &g_BattleWdsEntry;
            *pWdsEntry = SoundLoadWdsFile((SoundWDSEntry *)pChunk, 0);
            while (SoundGetPendingSpuCommandType(0) != 0) {
                if (BATTLE_DEBUG_TABLE != -1) {
                    pollhost();
                }
            }
            if (i == 1) {
                HeapInsertAlloc((HeapBlock *)pBuffer, *pEntry);
            }
            break;
        default:
            tex.x = 0x380;
            tex.y = 0x100;
            clut.x = 0;
            clut.y = 0x1F4;
            SpriteSetupAnimPackage(&g_SpriteAnimPackageDirs6, (SpriteAnimPackageFileHeader *)pChunk, tex, clut, 0);
            break;
        }
    }
    return pSeds;
}

void BattleRemoveSedsEntries(s32 *pArg) {
    s32 *pEntry = pArg;
    s32 i = pEntry[0] - 3;

    pEntry += 4;
    for (; i > 0; i--) {
        s32 *pChunk = (s32 *)(pEntry[0] + (s32)pArg);

        if (*pChunk == 0x73646573) {
            SoundRemoveSedsEntry(pChunk);
        }
        pEntry++;
    }
}

extern u8 g_AnimScriptCommandLengths[]; // per-opcode instruction length, indexed by the opcode byte
extern u8 g_BattleStateWork[];
extern s32 g_BattleCommandRowIndex;
extern SpriteData *D_800C3E1C;
extern s16 g_BattleActorListCount;
extern s32 g_BattleActorList[];
extern u8 D_800C4928;
extern u8 g_BattleAnimScriptHalted;
extern s32 g_WorkListCurTimer;
extern SVECTOR g_BattleSlotVectors;
extern SVECTOR g_BattleSlotVectorsB;
extern SVEC D_800D30B0;
extern u16 D_800D30B8;
extern s16 D_80059454;
extern IVEC3 g_BattleAnimPositionGroupA;
extern IVEC3 g_BattleAnimPositionGroupB;

extern void SpriteAnimFrameListSetFrame(SpriteData *pSpriteData, s32 frame);
extern void SpriteSetFrameFromAnimIndex(SpriteData *pSpriteData);
extern void SpriteSetSVec(SVECTOR *pVector, s16 x, s16 y, s16 z);
extern void SpriteSetMoveSpeed(SpriteData *pSpriteData, s32 speed);
extern s16 SpriteComputeAngleFromPoints(DVECTOR from, DVECTOR to);
extern void SpriteSetDirection(SpriteData *pSpriteData, s16 direction);
extern void func_800223B0(SpriteData *pSpriteData, s16 direction);
extern void SpritePlayAnimation(SpriteData *pSpriteData, s32 animId);
extern void func_800B3F04(SpriteData *pSpriteData, s32 arg1, void *pValue);
extern s32 BattleGetActorFlag41(void);
extern void BattleStartScreenFade(s32 frames, s32 abr, u8 r, u8 g, u8 b);
extern void BattleCreateTimedScaleTask(SVECTOR *pTarget, s32 frames);
extern void func_80023538(SpriteData *pSpriteData, u8 *pScript);
extern void BattleCreateActorDistanceWaitTask(SpriteData *pSpriteData, s32 minDistance, void *pCallback);
extern void BattleActorUpdateFallMotion(SpriteData *pSpriteData);
extern void BattleActorComputeFallDirection(SpriteData *pSpriteData);
extern s32 ArchiveDataSync(void);
extern void BattleUpdateCommandRows(void);
extern s32 BattleFindTableEntryIndex(SpriteData *pSpriteData);
extern void BattleRemapActorModelId(SpriteData *pSpriteData);
extern void GfxQueueSpriteTileData(void *pData);
extern u8 *BattleGetFrame(u8 *pBase, s32 n);
extern s32 BattleGetPrimitiveBufferSize(void *pFrame);
extern void BattleModelScaleParts(void *pFrame, s32 shift);
extern void BattleExpandModelPrims(void *pFrame, u8 *pDst, s32 mode, u8 shadeTex);
extern void BattleQueueActorCommandPreservingSelection(s32 slot, u16 mask, s32 arg2);
extern void *AnimScriptResolveVariablePointer(SpriteData *pSpriteData, u8 *pIndex);
extern void AnimScriptStackPushU24(SpriteData *pSpriteData, s32 value);
extern s32 AnimScriptStackPopU24(SpriteData *pSpriteData);
extern s32 AnimScriptStackPopU8(SpriteData *pSpriteData);
extern void AnimScriptStackPushU8(SpriteData *pSpriteData, u8 value);
extern void func_8001FBE4(SpriteData *pSpriteData, s32 code, u8 *pArgs);

typedef void (*SpriteScriptCallback)(SpriteData *pSpriteData);

// What the animation id byte of the flag word means here: 0x3F asks for the
// default animation instead of the special one.
#define BATTLE_ANIM_ID_DEFAULT 0x3F
// The animType values that pick which position group a script opcode reads or writes.
#define BATTLE_ANIM_GROUP_A 0xA
#define BATTLE_ANIM_GROUP_B 0xB
// The divisor of the 8.8 speed a wait opcode scales its frame count by.
#define BATTLE_ANIM_SPEED_SCALE 256

// The jump displacement is the 16-bit word the opcode carries, sign-extended.
#define SCRIPT_JUMP_AT(p) ((s32)((s16)((p)[1] << 8) | (p)[0]))
// The block offsets the other opcodes carry are signed at the byte they come from.
#define SCRIPT_WORD_AT(p) (((s8 *)(p))[1] << 8 | (p)[0])
// The 24-bit block offset, signed from its top byte.
#define SCRIPT_U24_AT(p) (((s8)(p)[2] << 16) + ((p)[1] << 8) + (p)[0])

// SpriteData's 0xAC flag word as the script opcodes read it: SpriteBitsView
// (include/field/actor.h) with the frame flip split out of its unkAC_3 field.
typedef struct {
    /* 0x00 */ u8 unk0[0xAC];
    /* 0xAC */ u32 slotHigh : 2;
    /* 0xAC */ u32 mirrored : 1;
    /* 0xAC */ u32 frameFlipped : 1; // opcode 0xBE's flip bit; xored with mirrored into flipX
    /* 0xAC */ u32 unkAC_4 : 3;
    /* 0xAC */ u32 speed : 12; // 8.8 multiplier of every wait the script asks for
    /* 0xAC */ u32 unkAC_19 : 13;
} AnimScriptBits; // Size: 0xB0

#define SPRITE_BITS(pSprite) ((SpriteBitsView *)(pSprite))
#define SCRIPT_BITS(pSprite) ((AnimScriptBits *)(pSprite))

// The actor slot of a battle sprite is one 4-bit field that straddles the flag words at
// 0xA8 and 0xAC.
typedef struct {
    /* 0x00 */ u32 unk0[0x2A];
    /* 0xA8 */ u32 unkA8_0 : 30;
    /* 0xAB */ u32 slot : 4 __attribute__((packed));
    /* 0xAC */ u32 unkAC_2 : 30;
} SpriteSlotView; // Size: 0xB0

#define SPRITE_SLOT(pSprite) (((SpriteSlotView *)(pSprite))->slot)

// A 0x48-byte command row addressed from g_BattleStateWork's base: the byte each battle
// slot has in the row, which opcode 0xF8 branches on.
typedef struct {
    /* 0x000 */ u8 unk0[0x150];
    /* 0x150 */ u8 slotCodes[BATTLE_ACTOR_SLOT_COUNT];
} BattleCommandRowCodes; // Size: 0x15B

typedef struct {
    /* 0x0000 */ u8 unk0[0x8C58];
    /* 0x8C58 */ u16 flags; // opcode 0x9E waits for bit 0x100
} BattleRenderFlags;

void func_800C11CC(SpriteData *pSpriteData) {
    u8 *pArgs;
    u8 code;
    s32 frames;
    SVECTOR vec;
    MATRIX mtx;
    VECTOR out;

dispatch:
    if (pSpriteData->animScriptWaitTimer == 0) {
        code = *(u8 *)pSpriteData->pSpriteBytecode;
        pArgs = (u8 *)pSpriteData->pSpriteBytecode + 1;
        if (code < 0x80) {
            pSpriteData->pSpriteBytecode = pArgs;
            if (code < 0x10) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame + 1);
                frames = (code & 0xF) + 1;
            } else if (code < 0x20) {
                SPRITE_BITS(pSpriteData)->unkA8_11++;
                SpriteSetFrameFromAnimIndex(pSpriteData);
                frames = (code & 0xF) + 1;
            } else if (code < 0x30) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame - 1);
                frames = (code & 0xF) + 1;
            }
            if (code < 0x40) {
                frames = (code & 0xF) + 1;
            }
            frames = frames * SCRIPT_BITS(pSpriteData)->speed / BATTLE_ANIM_SPEED_SCALE;
            if (frames == 0) {
                frames = 1;
            }
            pSpriteData->animScriptWaitTimer += frames;
            if (++SPRITE_BITS(pSpriteData)->unkA8_22 == 0) {
                SPRITE_BITS(pSpriteData)->unkA8_22--;
            }
            return;
        }
        switch (code) {
        case 0xE8:
            func_800B3F04(pSpriteData, pArgs[0], AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1));
            break;
        case 0xCA: {
            u8 *pParams;

            pParams = (u8 *)(pArgs + SCRIPT_WORD_AT(pArgs));
            BattleStartScreenFade(pParams[3] >> 1, pParams[4] != 0 ? pParams[4] - 1 : BattleGetActorFlag41(),
                                  pParams[0], pParams[1], pParams[2]);
            break;
        }
        case 0xCB: {
            u8 *pParams;

            pParams = (u8 *)(pArgs + SCRIPT_WORD_AT(pArgs));
            SpriteSetSVec(&vec, pParams[0], pParams[1], pParams[2]);
            BattleCreateTimedScaleTask(&vec, pParams[3]);
            break;
        }
        case 0xE3: {
            SpriteData *pTarget;
            u8 *pScript;

            pTarget = pSpriteData->pTargetEntitySprite;
            pScript = (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            pTarget->flags_0xAC.bytes[3] = BATTLE_ANIM_ID_DEFAULT;
            func_80023538(pTarget, pScript);
            break;
        }
        case 0xFB:
            BattleCreateActorDistanceWaitTask(pSpriteData, pArgs[2] << 1,
                                             (void *)((u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs)));
            break;
        case 0xC3:
        case 0xEC:
        case 0xF9:
            func_800B3F04(pSpriteData, pArgs[0], pArgs + 1);
            break;
        case 0x9D:
            if (SPRITE_BITS(pSpriteData)->animType == BATTLE_ANIM_GROUP_A) {
                g_BattleSlotVectors.vx = pSpriteData->position.x >> 16;
                g_BattleSlotVectors.vy = pSpriteData->position.y >> 16;
                g_BattleSlotVectors.vz = pSpriteData->position.z >> 16;
            } else {
                g_BattleSlotVectorsB.vx = pSpriteData->position.x >> 16;
                g_BattleSlotVectorsB.vy = pSpriteData->position.y >> 16;
                g_BattleSlotVectorsB.vz = pSpriteData->position.z >> 16;
            }
            break;
        case 0x99:
            pSpriteData->pBase->rotation.x = D_800D30B0.x;
            pSpriteData->pBase->rotation.y = D_800D30B0.y;
            pSpriteData->pBase->rotation.z = D_800D30B0.z;
            break;
        case 0x9A: {
            SpriteDataI1 *pBase;

            pBase = pSpriteData->pBase;
            vec.vx = D_800D30B8;
            vec.vy = 0;
            vec.vz = 0;
            RotMatrix((SVECTOR *)&pBase->rotation, &mtx);
            ApplyMatrix(&mtx, &vec, &out);
            if (SPRITE_BITS(pSpriteData)->animType == BATTLE_ANIM_GROUP_A) {
                pSpriteData->position.x = g_BattleAnimPositionGroupB.x - (out.vx << 16);
                pSpriteData->position.y = g_BattleAnimPositionGroupB.y - (out.vy << 16);
                pSpriteData->position.z = g_BattleAnimPositionGroupB.z - (out.vz << 16);
            }
            if (SPRITE_BITS(pSpriteData)->animType == BATTLE_ANIM_GROUP_B) {
                pSpriteData->position.x = g_BattleAnimPositionGroupA.x + (out.vx << 16);
                pSpriteData->position.y = g_BattleAnimPositionGroupA.y + (out.vy << 16);
                pSpriteData->position.z = g_BattleAnimPositionGroupA.z + (out.vz << 16);
            }
            break;
        }
        case 0x9B:
            pSpriteData->scale = (D_80059454 << 12) / *(s32 *)&D_800D30B8;
            break;
        case 0x9C:
            vec.vx = (D_80059454 << 12) / pSpriteData->scale;
            vec.vy = 0;
            vec.vz = 0;
            RotMatrix((SVECTOR *)&D_800D30B0, &mtx);
            ApplyMatrix(&mtx, &vec, &out);
            if (SPRITE_BITS(pSpriteData)->animType == BATTLE_ANIM_GROUP_A) {
                pSpriteData->position.x = g_BattleAnimPositionGroupB.x - (out.vx << 16);
                pSpriteData->position.y = g_BattleAnimPositionGroupB.y - (out.vy << 16);
                pSpriteData->position.z = g_BattleAnimPositionGroupB.z - (out.vz << 16);
            }
            if (SPRITE_BITS(pSpriteData)->animType == BATTLE_ANIM_GROUP_B) {
                pSpriteData->position.x = g_BattleAnimPositionGroupA.x + (out.vx << 16);
                pSpriteData->position.y = g_BattleAnimPositionGroupA.y + (out.vy << 16);
                pSpriteData->position.z = g_BattleAnimPositionGroupA.z + (out.vz << 16);
            }
            break;
        case 0xC2: {
            SpriteData *pTarget;
            s32 offset;
            s32 targetX;
            s32 targetZ;

            pTarget = pSpriteData->pTargetEntitySprite;
            pSpriteData->position.y = (pSpriteData->groundY - 1) << 16;
            offset = (s8)pArgs[0] * pSpriteData->scale / 4096;
            if (SCRIPT_BITS(pSpriteData)->mirrored == 0) {
                offset = -offset;
            }
            targetX = ((BattleSpriteState *)pTarget)->position.xWhole;
            ((BattleSpriteState *)pSpriteData)->targetPosition.x = targetX + offset;
            targetZ = ((BattleSpriteState *)pTarget)->position.zWhole;
            ((BattleSpriteState *)pSpriteData)->targetPosition.y = 0;
            ((BattleSpriteState *)pSpriteData)->targetPosition.z = targetZ;
            BattleActorUpdateFallMotion(pSpriteData);
            break;
        }
        case 0x97: {
            SpriteData *pTarget;
            DVECTOR self;
            DVECTOR target;

            if (((BattleSpriteState *)pSpriteData)->position.yWhole < pSpriteData->groundY) {
                pSpriteData->animScriptWaitTimer = 1;
                return;
            }
            pTarget = pSpriteData->pTargetEntitySprite;
            SpriteSetMoveSpeed(pSpriteData, 0);
            self.vx = pSpriteData->position.x >> 16;
            self.vy = pSpriteData->position.z >> 16;
            target.vx = pTarget->position.x >> 16;
            target.vy = pTarget->position.z >> 16;
            SpriteSetDirection(pSpriteData, SpriteComputeAngleFromPoints(target, self));
            func_800223B0(pSpriteData, SpriteComputeAngleFromPoints(target, self));
            SpriteSetDirection(pTarget, SpriteComputeAngleFromPoints(self, target));
            func_800223B0(pTarget, SpriteComputeAngleFromPoints(self, target));
            break;
        }
        case 0xA4: {
            SpriteData *pTarget;
            s32 animId;

            pTarget = pSpriteData->pTargetEntitySprite;
            animId = (s8)pArgs[0];
            if (pTarget->pDefaultAnimFile == NULL) {
                BattleQueueActorCommandPreservingSelection(
                    SPRITE_SLOT(pTarget),
                    1 << SPRITE_SLOT(pSpriteData),
                    animId);
            } else {
                SpritePlayAnimation(pTarget, animId);
            }
            break;
        }
        case 0x9E:
            pSpriteData->animScriptWaitTimer = 1;
            if ((((BattleRenderFlags *)g_BattleStateWork)->flags & 0x100) == 0) {
                return;
            }
            break;
        case 0x95:
            pSpriteData->animScriptWaitTimer = 1;
            if (ArchiveDataSync() != 0) {
                return;
            }
            break;
        case 0x89:
            BattleActorUpdateFallMotion(pSpriteData);
            break;
        case 0x88:
            BattleActorComputeFallDirection(pSpriteData);
            break;
        case 0x8F:
            g_BattleAnimScriptHalted = 1;
            pSpriteData->pSpriteBytecode = NULL;
            SPRITE_BITS(pSpriteData)->unkA8_28 = 0;
            return;
        case 0xF8: {
            u8 *pWork;
            BattleCommandRowCodes *pRow;
            s16 slotCode;
            s32 result;

            pWork = g_BattleStateWork;
            pRow = (BattleCommandRowCodes *)(pWork + (g_BattleCommandRowIndex - 1) * 0x48);
            slotCode = pRow->slotCodes[SPRITE_SLOT(pSpriteData->pTargetEntitySprite)];
            switch (pArgs[2] & 0x7F) {
            case 8:
                result = D_800C4928 != 0;
                break;
            case 9:
                result = (SpriteData *)pSpriteData->pTargetEntitySprite == D_800C3E1C;
                break;
            case 0:
                result = slotCode == 0;
                break;
            case 1:
                result = slotCode == 1;
                break;
            case 2:
                result = slotCode == 2;
                break;
            case 3:
                result = slotCode == 3;
                break;
            case 4:
                if (slotCode == 4 || slotCode == 7) {
                    result = 1;
                } else {
                    result = 0;
                }
                break;
            case 5:
                result = slotCode == 5;
                break;
            case 6:
                result = slotCode == 6;
                break;
            case 7: {
                s32 listCount;

                listCount = g_BattleActorListCount;
                result = listCount > BattleFindTableEntryIndex(pSpriteData->pTargetEntitySprite) + 1;
                BattleRemapActorModelId(pSpriteData);
                break;
            }
            default:
                result = 0;
                break;
            }
            if (pArgs[2] & 0x80) {
                result = result == 0;
            }
            if (result != 0) {
                pSpriteData->pSpriteBytecode =
                    (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
                goto dispatch;
            }
            break;
        }
        case 0xF3: {
            s32 offset;
            u8 *pFrames;
            u8 *pBuffer;
            s32 size;

            if (pSpriteData->pBase->pFramesData != NULL) {
                GfxQueueSpriteTileData(pSpriteData->pBase->pFramesData);
            }
            offset = SCRIPT_U24_AT(pArgs);
            if (offset != 0) {
                pFrames = (u8 *)(offset + (s32)pArgs);
                size = BattleGetPrimitiveBufferSize(BattleGetFrame(pFrames, 0));
                pBuffer = HeapAlloc(size * 2, 0);
                if (pSpriteData->field_0x3A != 0) {
                    BattleModelScaleParts(BattleGetFrame(pFrames, 0), 3);
                }
                BattleExpandModelPrims(BattleGetFrame(pFrames, 0), pBuffer,
                                       SPRITE_BITS(pSpriteData)->unk3C_5, pSpriteData->prim & 1);
                memcpy(pBuffer + size, pBuffer, size);
                pSpriteData->pBase->pFramesData = pBuffer;
                pSpriteData->pBase->pCurRenderFramesData = pBuffer + size;
                pSpriteData->pBase->pDirTransforms = (SpriteDirectionTransforms *)BattleGetFrame(pFrames, 0);
            } else {
                pSpriteData->pBase->pFramesData = NULL;
                pSpriteData->pBase->pDirTransforms = NULL;
            }
            break;
        }
        case 0x8B:
            BattleUpdateCommandRows();
            break;
        case 0xBE: {
            s32 value;
            s32 waitFrames;
            s32 frame;

            value = pArgs[0] | ((s8)pArgs[1] << 8);
            waitFrames = ((value >> 11) & 0xF) + 1;
            frame = value & 0x1FF;
            waitFrames = waitFrames * SCRIPT_BITS(pSpriteData)->speed / BATTLE_ANIM_SPEED_SCALE;
            if (waitFrames == 0) {
                waitFrames = 1;
            }
            if (SPRITE_BITS(pSpriteData)->type != 1) {
                pSpriteData->curSpriteFrame = frame;
                pSpriteData->animScriptWaitTimer += waitFrames;
                pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + 3;
                return;
            }
            if (value < 0) {
                if (frame != 0) {
                    frame = *(u8 *)(frame + pSpriteData->field_0x60 - 1);
                }
            }
            SCRIPT_BITS(pSpriteData)->frameFlipped = value >> 9;
            SPRITE_BITS(pSpriteData)->flipX = SCRIPT_BITS(pSpriteData)->frameFlipped ^ SCRIPT_BITS(pSpriteData)->mirrored;
            if ((value >> 10) & 1) {
                SPRITE_BITS(pSpriteData)->flipY = 1;
            } else {
                SPRITE_BITS(pSpriteData)->flipY = 0;
            }
            SpriteAnimFrameListSetFrame(pSpriteData, frame);
            pSpriteData->animScriptWaitTimer += waitFrames;
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + 3;
            return;
        }
        case 0x8E:
            pSpriteData->pSpriteBytecode = NULL;
            return;
        case 0xE2: {
            s32 jump;

            jump = pArgs[0] + (s16)(pArgs[1] << 8);
            AnimScriptStackPushU24(pSpriteData, (s32)pSpriteData->pSpriteBytecode + 3);
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + (s16)jump;
            goto dispatch;
        }
        case 0x85:
            pSpriteData->pSpriteBytecode = (void *)(((u32)pSpriteData->pSpriteBytecode & 0xFF000000) |
                                                    AnimScriptStackPopU24(pSpriteData));
            goto dispatch;
        case 0xFA:
            if (*(u8 *)AnimScriptResolveVariablePointer(pSpriteData, pArgs) != 0) {
                pSpriteData->pSpriteBytecode =
                    (u8 *)pSpriteData->pSpriteBytecode + ((s16)(pArgs[2] << 8) | pArgs[1]);
                goto dispatch;
            }
            break;
        case 0xD4:
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
            }
            goto dispatch;
        case 0x86:
            if (((BattleSpriteState *)pSpriteData)->step.y < 0) {
                pSpriteData->animScriptWaitTimer = 1;
                return;
            }
            break;
        case 0x87:
            if (((BattleSpriteState *)pSpriteData)->position.yWhole < pSpriteData->groundY) {
                pSpriteData->animScriptWaitTimer = 1;
                return;
            }
            break;
        case 0x80:
        animDefaultReset:
            SPRITE_BITS(pSpriteData)->unkA8_28 = 0;
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
                return;
            }
            if ((s8)pSpriteData->flags_0xB0.bytes[0] >= 0) {
                SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xB0.bytes[0]);
            }
            SPRITE_BITS(pSpriteData)->unkA8_28 = 0;
            return;
        case 0x98: {
            SpriteData *pLinked;

            pLinked = pSpriteData->field_0x70;
            if (pLinked == NULL) {
                break;
            }
            pSpriteData->animScriptWaitTimer = 1;
            if ((s8)pLinked->flags_0xAC.bytes[3] != (s8)pSpriteData->field_0x8D) {
                break;
            }
            if (SPRITE_BITS(pLinked)->unkA8_28 == 2) {
                return;
            }
            break;
        }
        case 0x82: {
            s32 stepY;

            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
            }
            stepY = ((BattleSpriteState *)pSpriteData)->step.y;
            SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xAC.bytes[3]);
            ((BattleSpriteState *)pSpriteData)->step.y = stepY;
            pSpriteData->animScriptWaitTimer = 0;
            func_800C11CC(pSpriteData);
            return;
        }
        case 0x81:
            if ((s8)pSpriteData->flags_0xAC.bytes[3] == BATTLE_ANIM_ID_DEFAULT) {
                goto animDefaultReset;
            }
            pSpriteData->animScriptWaitTimer = 0;
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
            }
            SPRITE_BITS(pSpriteData)->unkA8_28 = 1;
            return;
        case 0xE4: {
            s32 loopCount;

            loopCount = AnimScriptStackPopU8(pSpriteData);
            if ((u8)loopCount != 0) {
                loopCount--;
                AnimScriptStackPushU8(pSpriteData, loopCount);
                pSpriteData->pSpriteBytecode =
                    (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
                goto dispatch;
            }
            break;
        }
        case 0xE1:
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            goto dispatch;
        case 0xA7: {
            s32 waitFrames;
            s32 timer;

            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + g_AnimScriptCommandLengths[code];
            if (pArgs[0] & 0x80) {
                timer = (pArgs[0] & 0x7F) + 1;
                g_WorkListCurTimer = timer;
                pSpriteData->animScriptWaitTimer++;
                return;
            }
            waitFrames = (pArgs[0] + 2) * SCRIPT_BITS(pSpriteData)->speed / BATTLE_ANIM_SPEED_SCALE;
            if (waitFrames == 0) {
                waitFrames = 1;
            }
            pSpriteData->animScriptWaitTimer += waitFrames;
            return;
        }
        case 0xC8:
            func_8001FBE4(pSpriteData, pArgs[0], AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1));
            break;
        case 0x9F:
            break;
        default:
            func_8001FBE4(pSpriteData, code, pArgs);
            break;
        }
        pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + g_AnimScriptCommandLengths[code];
        goto dispatch;
    }
}
