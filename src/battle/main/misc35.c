#include "common.h"
#include "system/animation.h"
#include "psyq/libgte.h"
#include "system/memory.h"
#include "system/kernel.h"
#include "system/sound.h"
#include "psyq/libsn.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/inline_c.h"
#include "battle/state.h"
#include "psyq/libetc.h"
#include "battle/menu.h"
#include "battle/model.h"
#include "battle/scene.h"
#include "battle/script.h"
#include "battle/tasks.h"

// The word g_DebugTable names, read through its fixed address: as a literal address the
// load stays inside the wait loop below, where a symbol's would be hoisted out of it.

extern s16 SoundGetPendingSpuCommandType(s32 flags);
// Prototyped on purpose: an implicit memcpy declaration makes cdk cc1 emit the
// memcpy-to-bcopy builtin (swapped arguments, `jal bcopy`), and retail calls memcpy.
extern void* memcpy(u_char* pDst, u_char* pSrc, int size);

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
extern void BattleEvaluateSplinePoint(s32 group, s32 angle, SVECTOR *pPos, VECTOR *pOut);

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

    g_BattleTrailSegmentCount.count = 0;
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
    BattleEvaluateSplinePoint(0, 0, pVectors, &vecA);
    n = 0;
    for (i = 1; i != 8; i++) {
        if (i & 1) {
            BattleEvaluateSplinePoint(0, i, &pVectors[n], &vecB);
            pCallback(&vecA, &vecB);
        } else {
            BattleEvaluateSplinePoint(0, i, &pVectors[n], &vecA);
            pCallback(&vecB, &vecA);
        }
    }
    if (partCount >= 6) {
        n = 1;
        BattleEvaluateSplinePoint(1, 0, &pVectors[n], &vecA);
        pCallback(&vecB, &vecA);
        for (i = 1; i != 8; i++) {
            if (i & 1) {
                BattleEvaluateSplinePoint(1, i, &pVectors[n], &vecB);
                pCallback(&vecA, &vecB);
            } else {
                BattleEvaluateSplinePoint(1, i, &pVectors[n], &vecA);
                pCallback(&vecB, &vecA);
            }
        }
    }
    for (n = 2; n < partCount - 5; n++) {
        BattleEvaluateSplinePoint(2, 0, &pVectors[n], &vecA);
        pCallback(&vecB, &vecA);
        for (i = 1; i != 8; i++) {
            if (i & 1) {
                BattleEvaluateSplinePoint(2, i, &pVectors[n], &vecB);
                pCallback(&vecA, &vecB);
            } else {
                BattleEvaluateSplinePoint(2, i, &pVectors[n], &vecA);
                pCallback(&vecB, &vecA);
            }
        }
    }
    if (partCount >= 7) {
        n = partCount - 5;
        BattleEvaluateSplinePoint(3, 0, &pVectors[n], &vecA);
        pCallback(&vecB, &vecA);
        for (i = 1; i != 8; i++) {
            if (i & 1) {
                BattleEvaluateSplinePoint(3, i, &pVectors[n], &vecB);
                pCallback(&vecA, &vecB);
            } else {
                BattleEvaluateSplinePoint(3, i, &pVectors[n], &vecA);
                pCallback(&vecB, &vecA);
            }
        }
    }
    n = partCount - 4;
    BattleEvaluateSplinePoint(4, 0, &pVectors[n], &vecA);
    pCallback(&vecB, &vecA);
    for (i = 1; i != 8; i++) {
        if (i & 1) {
            BattleEvaluateSplinePoint(4, i, &pVectors[n], &vecB);
            pCallback(&vecA, &vecB);
        } else {
            BattleEvaluateSplinePoint(4, i, &pVectors[n], &vecA);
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
    /* 0x0 */ s32 weight0;
    /* 0x4 */ s32 weight1;
    /* 0x8 */ s32 weight2;
    /* 0xC */ s32 weight3;
} BattleSplineWeightRow; // Size: 0x10

extern BattleSplineWeightRow *g_BattleSplineWeights;

// Rotates one direction group's four source vectors, sums them into pOut and
// quarters the sum - the average a trail segment is built from. Group numbers
// eight matrix rows each, index picks the row inside the group.
void BattleEvaluateSplinePoint(s32 group, s32 index, SVECTOR *pPos, VECTOR *pOut) {
    s32 vec[3];

    gte_lddp(g_BattleSplineWeights[group * 8 + index].weight0);
    vec[0] = pPos[0].vx;
    vec[1] = pPos[0].vy;
    vec[2] = pPos[0].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl((s32 *)pOut);

    gte_lddp(g_BattleSplineWeights[group * 8 + index].weight1);
    vec[0] = pPos[1].vx;
    vec[1] = pPos[1].vy;
    vec[2] = pPos[1].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl(vec);
    pOut->vx += vec[0];
    pOut->vy += vec[1];
    pOut->vz += vec[2];

    gte_lddp(g_BattleSplineWeights[group * 8 + index].weight2);
    vec[0] = pPos[2].vx;
    vec[1] = pPos[2].vy;
    vec[2] = pPos[2].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl(vec);
    pOut->vx += vec[0];
    pOut->vy += vec[1];
    pOut->vz += vec[2];

    gte_lddp(g_BattleSplineWeights[group * 8 + index].weight3);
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

SoundFile *BattleLoadArchiveChunks(BattleSoundArchive *pBuffer) {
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
            SpriteSetupAnimPackage(g_SpriteAnimPackageDirs6, (SpriteAnimPackageFileHeader *)pChunk, tex, clut, 0);
            break;
        }
    }
    return pSeds;
}

void BattleRemoveSedsEntries(s32 *pBuffer) {
    s32 *pEntry = pBuffer;
    s32 i = pEntry[0] - 3;

    pEntry += 4;
    for (; i > 0; i--) {
        s32 *pChunk = (s32 *)(pEntry[0] + (s32)pBuffer);

        if (*pChunk == 0x73646573) {
            SoundRemoveSedsEntry(pChunk);
        }
        pEntry++;
    }
}

extern void SpriteSetDirection(SpriteData *pSpriteData, s16 direction);

typedef void (*SpriteScriptCallback)(SpriteData *pSpriteData);

// What the animation id byte of the flag word means here: 0x3F asks for the
// default animation instead of the special one.
#define BATTLE_ANIM_ID_DEFAULT 0x3F
// The animType values that pick which position group a script opcode reads or writes.
#define BATTLE_ANIM_GROUP_A 0xA
#define BATTLE_ANIM_GROUP_B 0xB

// The jump displacement is the 16-bit word the opcode carries, sign-extended.
#define SCRIPT_JUMP_AT(p) ((s32)((s16)((p)[1] << 8) | (p)[0]))
// The block offsets the other opcodes carry are signed at the byte they come from.
#define SCRIPT_WORD_AT(p) (((s8 *)(p))[1] << 8 | (p)[0])
// The 24-bit block offset, signed from its top byte.
#define SCRIPT_U24_AT(p) (((s8)(p)[2] << 16) + ((p)[1] << 8) + (p)[0])

// The script opcodes this interpreter runs itself and the exe's interpreters have
// no name for (system/animation.h holds the ANIM_SCRIPT_CMD_* they share). The
// three SPRITE_OP codes are one handler: a BATTLE_SPRITE_OP_* byte and its operands;
// SPRITE_OP_VAR takes the operands from a script variable.
enum {
    BATTLE_ANIM_CMD_JUMP_TO_TARGET = 0x88,
    BATTLE_ANIM_CMD_FALL_TO_TARGET = 0x89,
    BATTLE_ANIM_CMD_SHOW_COMMAND_RESULTS = 0x8B,
    BATTLE_ANIM_CMD_HALT = 0x8F,
    BATTLE_ANIM_CMD_WAIT_ARCHIVE = 0x95,
    BATTLE_ANIM_CMD_COPY_CAMERA_ROTATION = 0x99,
    BATTLE_ANIM_CMD_POSITION_ON_CAMERA_ORBIT = 0x9A,
    BATTLE_ANIM_CMD_SCALE_TO_CAMERA = 0x9B,
    BATTLE_ANIM_CMD_POSITION_BY_SCALE = 0x9C,
    BATTLE_ANIM_CMD_SET_CAMERA_FROM_POSITION = 0x9D,
    BATTLE_ANIM_CMD_WAIT_SELECT_BUTTON = 0x9E,
    BATTLE_ANIM_CMD_NOP = 0x9F,
    BATTLE_ANIM_CMD_JUMP_BESIDE_TARGET = 0xC2,
    BATTLE_ANIM_CMD_SPRITE_OP = 0xC3,
    BATTLE_ANIM_CMD_SCREEN_FADE = 0xCA,
    BATTLE_ANIM_CMD_SHAKE = 0xCB,
    BATTLE_ANIM_CMD_START_TARGET_SCRIPT = 0xE3,
    BATTLE_ANIM_CMD_SPRITE_OP_VAR = 0xE8,
    BATTLE_ANIM_CMD_SPRITE_OP_2 = 0xEC,
    BATTLE_ANIM_CMD_LOAD_MODEL_FRAMES = 0xF3,
    BATTLE_ANIM_CMD_JUMP_IF = 0xF8,
    BATTLE_ANIM_CMD_SPRITE_OP_3 = 0xF9,
    BATTLE_ANIM_CMD_WAIT_DISTANCE = 0xFB,
};

// JUMP_IF's condition byte: a BATTLE_SLOT_STATE_* the target slot's result must be
// (MISS also takes COUNTER), or one of these; the top bit negates it.
#define BATTLE_ANIM_COND_NEXT_TARGET 7 // advances to the next target, if there is one
#define BATTLE_ANIM_COND_COMMANDS_RUNNING 8
#define BATTLE_ANIM_COND_TARGET_ACTING 9
#define BATTLE_ANIM_COND_MASK 0x7F
#define BATTLE_ANIM_COND_NEGATE 0x80

void BattleRunAnimScript(SpriteData *pSpriteData) {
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
        if (code < ANIM_SCRIPT_CMD_END) {
            pSpriteData->pSpriteBytecode = pArgs;
            if (code < ANIM_SCRIPT_TIMED_NEXT_LIST_FRAME) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame + 1);
                frames = (code & ANIM_SCRIPT_TICKS_MASK) + 1;
            } else if (code < ANIM_SCRIPT_TIMED_PREVIOUS_FRAME) {
                SPRITE_BITS(pSpriteData)->frameListIndex++;
                SpriteSetFrameFromAnimIndex(pSpriteData);
                frames = (code & ANIM_SCRIPT_TICKS_MASK) + 1;
            } else if (code < ANIM_SCRIPT_TIMED_HOLD) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame - 1);
                frames = (code & ANIM_SCRIPT_TICKS_MASK) + 1;
            }
            if (code < ANIM_SCRIPT_TIMED_END) {
                frames = (code & ANIM_SCRIPT_TICKS_MASK) + 1;
            }
            frames = frames * SPRITE_BITS(pSpriteData)->speed / ANIM_SCRIPT_SPEED_SCALE;
            if (frames == 0) {
                frames = 1;
            }
            pSpriteData->animScriptWaitTimer += frames;
            if (++SPRITE_BITS(pSpriteData)->scriptIndex == 0) {
                SPRITE_BITS(pSpriteData)->scriptIndex--;
            }
            return;
        }
        switch (code) {
        case BATTLE_ANIM_CMD_SPRITE_OP_VAR:
            BattleRunSpriteScriptOp(pSpriteData, pArgs[0], AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1));
            break;
        case BATTLE_ANIM_CMD_SCREEN_FADE: {
            u8 *pParams;

            pParams = (u8 *)(pArgs + SCRIPT_WORD_AT(pArgs));
            BattleStartScreenFade(pParams[3] >> 1, pParams[4] != 0 ? pParams[4] - 1 : BattleGetScreenFadeAbr(),
                                  pParams[0], pParams[1], pParams[2]);
            break;
        }
        case BATTLE_ANIM_CMD_SHAKE: {
            u8 *pParams;

            pParams = (u8 *)(pArgs + SCRIPT_WORD_AT(pArgs));
            SpriteSetSVec(&vec, pParams[0], pParams[1], pParams[2]);
            BattleEaseShakeTo(&vec, pParams[3]);
            break;
        }
        case BATTLE_ANIM_CMD_START_TARGET_SCRIPT: {
            SpriteData *pTarget;
            u8 *pScript;

            pTarget = pSpriteData->pTargetEntitySprite;
            pScript = (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            pTarget->flags_0xAC.bytes[3] = BATTLE_ANIM_ID_DEFAULT;
            SpriteSetAnimEntry(pTarget, pScript);
            break;
        }
        case BATTLE_ANIM_CMD_WAIT_DISTANCE:
            BattleCreateActorDistanceWaitTask(pSpriteData, pArgs[2] << 1,
                                             (void *)((u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs)));
            break;
        case BATTLE_ANIM_CMD_SPRITE_OP:
        case BATTLE_ANIM_CMD_SPRITE_OP_2:
        case BATTLE_ANIM_CMD_SPRITE_OP_3:
            BattleRunSpriteScriptOp(pSpriteData, pArgs[0], pArgs + 1);
            break;
        case BATTLE_ANIM_CMD_SET_CAMERA_FROM_POSITION:
            if (pSpriteData->animType == BATTLE_ANIM_GROUP_A) {
                g_BattleCameraEye.vx = pSpriteData->position.x >> 16;
                g_BattleCameraEye.vy = pSpriteData->position.y >> 16;
                g_BattleCameraEye.vz = pSpriteData->position.z >> 16;
            } else {
                g_BattleCameraLookAt.vx = pSpriteData->position.x >> 16;
                g_BattleCameraLookAt.vy = pSpriteData->position.y >> 16;
                g_BattleCameraLookAt.vz = pSpriteData->position.z >> 16;
            }
            break;
        case BATTLE_ANIM_CMD_COPY_CAMERA_ROTATION: {
            SVECTOR *pRotation = &g_BattleCamera.rotation;

            pSpriteData->pBase->rotation.x = pRotation->vx;
            pSpriteData->pBase->rotation.y = pRotation->vy;
            pSpriteData->pBase->rotation.z = pRotation->vz;
            break;
        }
        case BATTLE_ANIM_CMD_POSITION_ON_CAMERA_ORBIT: {
            SpriteDataI1 *pBase;

            pBase = pSpriteData->pBase;
            vec.vx = g_BattleCamera.distance;
            vec.vy = 0;
            vec.vz = 0;
            RotMatrix((SVECTOR *)&pBase->rotation, &mtx);
            ApplyMatrix(&mtx, &vec, &out);
            if (pSpriteData->animType == BATTLE_ANIM_GROUP_A) {
                pSpriteData->position.x = g_BattleCameraScriptLookAt.x - (out.vx << 16);
                pSpriteData->position.y = g_BattleCameraScriptLookAt.y - (out.vy << 16);
                pSpriteData->position.z = g_BattleCameraScriptLookAt.z - (out.vz << 16);
            }
            if (pSpriteData->animType == BATTLE_ANIM_GROUP_B) {
                pSpriteData->position.x = g_BattleCameraScriptEye.x + (out.vx << 16);
                pSpriteData->position.y = g_BattleCameraScriptEye.y + (out.vy << 16);
                pSpriteData->position.z = g_BattleCameraScriptEye.z + (out.vz << 16);
            }
            break;
        }
        case BATTLE_ANIM_CMD_SCALE_TO_CAMERA:
            pSpriteData->scale = (g_BattleCameraFocusDistance << 12) / g_BattleCamera.distance;
            break;
        case BATTLE_ANIM_CMD_POSITION_BY_SCALE:
            vec.vx = (g_BattleCameraFocusDistance << 12) / pSpriteData->scale;
            vec.vy = 0;
            vec.vz = 0;
            RotMatrix(&g_BattleCamera.rotation, &mtx);
            ApplyMatrix(&mtx, &vec, &out);
            if (pSpriteData->animType == BATTLE_ANIM_GROUP_A) {
                pSpriteData->position.x = g_BattleCameraScriptLookAt.x - (out.vx << 16);
                pSpriteData->position.y = g_BattleCameraScriptLookAt.y - (out.vy << 16);
                pSpriteData->position.z = g_BattleCameraScriptLookAt.z - (out.vz << 16);
            }
            if (pSpriteData->animType == BATTLE_ANIM_GROUP_B) {
                pSpriteData->position.x = g_BattleCameraScriptEye.x + (out.vx << 16);
                pSpriteData->position.y = g_BattleCameraScriptEye.y + (out.vy << 16);
                pSpriteData->position.z = g_BattleCameraScriptEye.z + (out.vz << 16);
            }
            break;
        case BATTLE_ANIM_CMD_JUMP_BESIDE_TARGET: {
            SpriteData *pTarget;
            s32 offset;
            s32 targetX;
            s32 targetZ;

            pTarget = pSpriteData->pTargetEntitySprite;
            pSpriteData->position.y = (pSpriteData->groundY - 1) << 16;
            offset = (s8)pArgs[0] * pSpriteData->scale / 4096;
            if (SPRITE_BITS(pSpriteData)->mirrored == 0) {
                offset = -offset;
            }
            targetX = ((BattleActorSprite *)pTarget)->position.parts.xWhole;
            ((BattleActorSprite *)pSpriteData)->targetPosition.x = targetX + offset;
            targetZ = ((BattleActorSprite *)pTarget)->position.parts.zWhole;
            ((BattleActorSprite *)pSpriteData)->targetPosition.y = 0;
            ((BattleActorSprite *)pSpriteData)->targetPosition.z = targetZ;
            BattleActorUpdateFallMotion(pSpriteData);
            break;
        }
        case ANIM_SCRIPT_CMD_LAND_AND_FACE_TARGET: {
            SpriteData *pTarget;
            DVECTOR self;
            DVECTOR target;

            if (((BattleActorSprite *)pSpriteData)->position.parts.yWhole < pSpriteData->groundY) {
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
            SpriteSetFacing(pSpriteData, SpriteComputeAngleFromPoints(target, self));
            SpriteSetDirection(pTarget, SpriteComputeAngleFromPoints(self, target));
            SpriteSetFacing(pTarget, SpriteComputeAngleFromPoints(self, target));
            break;
        }
        case ANIM_SCRIPT_CMD_PLAY_ANIM_ON_TARGET: {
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
        case BATTLE_ANIM_CMD_WAIT_SELECT_BUTTON:
            pSpriteData->animScriptWaitTimer = 1;
            if ((g_BattleStateWork.padCurrent[0] & PADselect) == 0) {
                return;
            }
            break;
        case BATTLE_ANIM_CMD_WAIT_ARCHIVE:
            pSpriteData->animScriptWaitTimer = 1;
            if (ArchiveDataSync() != 0) {
                return;
            }
            break;
        case BATTLE_ANIM_CMD_FALL_TO_TARGET:
            BattleActorUpdateFallMotion(pSpriteData);
            break;
        case BATTLE_ANIM_CMD_JUMP_TO_TARGET:
            BattleActorStartJumpToTarget(pSpriteData);
            break;
        case BATTLE_ANIM_CMD_HALT:
            g_BattleAnimScriptHalted = 1;
            pSpriteData->pSpriteBytecode = NULL;
            SPRITE_BITS(pSpriteData)->animScriptState = ANIM_SCRIPT_STATE_ENDED;
            return;
        case BATTLE_ANIM_CMD_JUMP_IF: {
            BattleStateWork *pWork;
            s16 slotCode;
            s32 result;

            pWork = &g_BattleStateWork;
            slotCode = pWork->commands[g_BattleCommandRowIndex - 1].kinds[SPRITE_SLOT(pSpriteData->pTargetEntitySprite)];
            switch (pArgs[2] & BATTLE_ANIM_COND_MASK) {
            case BATTLE_ANIM_COND_COMMANDS_RUNNING:
                result = g_BattleQueuedCommandsRunning != 0;
                break;
            case BATTLE_ANIM_COND_TARGET_ACTING:
                result = (SpriteData *)pSpriteData->pTargetEntitySprite == g_BattleActingSprite;
                break;
            case BATTLE_SLOT_STATE_HP_DAMAGE:
                result = slotCode == BATTLE_SLOT_STATE_HP_DAMAGE;
                break;
            case BATTLE_SLOT_STATE_MP_DAMAGE:
                result = slotCode == BATTLE_SLOT_STATE_MP_DAMAGE;
                break;
            case BATTLE_SLOT_STATE_HP_HEAL:
                result = slotCode == BATTLE_SLOT_STATE_HP_HEAL;
                break;
            case BATTLE_SLOT_STATE_MP_HEAL:
                result = slotCode == BATTLE_SLOT_STATE_MP_HEAL;
                break;
            case BATTLE_SLOT_STATE_MISS:
                if (slotCode == BATTLE_SLOT_STATE_MISS || slotCode == BATTLE_SLOT_STATE_COUNTER) {
                    result = 1;
                } else {
                    result = 0;
                }
                break;
            case BATTLE_SLOT_STATE_GUARDED:
                result = slotCode == BATTLE_SLOT_STATE_GUARDED;
                break;
            case BATTLE_SLOT_STATE_SKIPPED:
                result = slotCode == BATTLE_SLOT_STATE_SKIPPED;
                break;
            case BATTLE_ANIM_COND_NEXT_TARGET: {
                s32 listCount;

                listCount = g_BattleActorListCount;
                result = listCount > BattleFindTargetIndex(pSpriteData->pTargetEntitySprite) + 1;
                BattleAdvanceToNextTarget(pSpriteData);
                break;
            }
            default:
                result = 0;
                break;
            }
            if (pArgs[2] & BATTLE_ANIM_COND_NEGATE) {
                result = result == 0;
            }
            if (result != 0) {
                pSpriteData->pSpriteBytecode =
                    (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
                goto dispatch;
            }
            break;
        }
        case BATTLE_ANIM_CMD_LOAD_MODEL_FRAMES: {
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
                if (pSpriteData->extraScale != 0) {
                    BattleModelScaleVertices(BattleGetFrame(pFrames, 0), 3);
                }
                BattleExpandModelPrims(BattleGetFrame(pFrames, 0), pBuffer,
                                       pSpriteData->blendMode, pSpriteData->prim & 1);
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
        case BATTLE_ANIM_CMD_SHOW_COMMAND_RESULTS:
            BattleShowCommandResults();
            break;
        case ANIM_SCRIPT_CMD_SET_FRAME: {
            s32 value;
            s32 waitFrames;
            s32 frame;

            value = pArgs[0] | ((s8)pArgs[1] << 8);
            waitFrames = ((value >> 11) & 0xF) + 1;
            frame = value & 0x1FF;
            waitFrames = waitFrames * SPRITE_BITS(pSpriteData)->speed / ANIM_SCRIPT_SPEED_SCALE;
            if (waitFrames == 0) {
                waitFrames = 1;
            }
            if (pSpriteData->type != 1) {
                pSpriteData->curSpriteFrame = frame;
                pSpriteData->animScriptWaitTimer += waitFrames;
                pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + 3;
                return;
            }
            if (value < 0) {
                if (frame != 0) {
                    frame = *(u8 *)(frame + (u32)pSpriteData->pFrameRemap - 1);
                }
            }
            SPRITE_BITS(pSpriteData)->frameFlipped = value >> 9;
            pSpriteData->flipX = SPRITE_BITS(pSpriteData)->frameFlipped ^ SPRITE_BITS(pSpriteData)->mirrored;
            if ((value >> 10) & 1) {
                pSpriteData->flipY = 1;
            } else {
                pSpriteData->flipY = 0;
            }
            SpriteAnimFrameListSetFrame(pSpriteData, frame);
            pSpriteData->animScriptWaitTimer += waitFrames;
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + 3;
            return;
        }
        case ANIM_SCRIPT_CMD_STOP:
            pSpriteData->pSpriteBytecode = NULL;
            return;
        case ANIM_SCRIPT_CMD_CALL: {
            s32 jump;

            jump = pArgs[0] + (s16)(pArgs[1] << 8);
            AnimScriptStackPushU24(pSpriteData, (s32)pSpriteData->pSpriteBytecode + 3);
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + (s16)jump;
            goto dispatch;
        }
        case ANIM_SCRIPT_CMD_RETURN:
            pSpriteData->pSpriteBytecode = (void *)(((u32)pSpriteData->pSpriteBytecode & 0xFF000000) |
                                                    AnimScriptStackPopU24(pSpriteData));
            goto dispatch;
        case ANIM_SCRIPT_CMD_JUMP_IF_VAR:
            if (*(u8 *)AnimScriptResolveVariablePointer(pSpriteData, pArgs) != 0) {
                pSpriteData->pSpriteBytecode =
                    (u8 *)pSpriteData->pSpriteBytecode + ((s16)(pArgs[2] << 8) | pArgs[1]);
                goto dispatch;
            }
            break;
        case ANIM_SCRIPT_CMD_JUMP_AND_CALLBACK:
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            if (pSpriteData->pCallback != NULL) {
                ((SpriteScriptCallback)pSpriteData->pCallback)(pSpriteData);
            }
            goto dispatch;
        case ANIM_SCRIPT_CMD_WAIT_WHILE_RISING:
            if (((BattleActorSprite *)pSpriteData)->step.y < 0) {
                pSpriteData->animScriptWaitTimer = 1;
                return;
            }
            break;
        case ANIM_SCRIPT_CMD_WAIT_UNTIL_GROUNDED:
            if (((BattleActorSprite *)pSpriteData)->position.parts.yWhole < pSpriteData->groundY) {
                pSpriteData->animScriptWaitTimer = 1;
                return;
            }
            break;
        case ANIM_SCRIPT_CMD_END:
        animDefaultReset:
            SPRITE_BITS(pSpriteData)->animScriptState = ANIM_SCRIPT_STATE_ENDED;
            if (pSpriteData->pCallback != NULL) {
                ((SpriteScriptCallback)pSpriteData->pCallback)(pSpriteData);
                return;
            }
            if ((s8)pSpriteData->flags_0xB0.bytes[0] >= 0) {
                SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xB0.bytes[0]);
            }
            SPRITE_BITS(pSpriteData)->animScriptState = ANIM_SCRIPT_STATE_ENDED;
            return;
        case ANIM_SCRIPT_CMD_WAIT_LINKED_ANIM: {
            SpriteData *pLinked;

            pLinked = pSpriteData->pLinkedSprite;
            if (pLinked == NULL) {
                break;
            }
            pSpriteData->animScriptWaitTimer = 1;
            if ((s8)pLinked->flags_0xAC.bytes[3] != (s8)pSpriteData->linkedAnimId) {
                break;
            }
            if (SPRITE_BITS(pLinked)->animScriptState == ANIM_SCRIPT_STATE_RUNNING) {
                return;
            }
            break;
        }
        case ANIM_SCRIPT_CMD_RESTART_ANIM: {
            s32 stepY;

            if (pSpriteData->pCallback != NULL) {
                ((SpriteScriptCallback)pSpriteData->pCallback)(pSpriteData);
            }
            stepY = ((BattleActorSprite *)pSpriteData)->step.y;
            SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xAC.bytes[3]);
            ((BattleActorSprite *)pSpriteData)->step.y = stepY;
            pSpriteData->animScriptWaitTimer = 0;
            BattleRunAnimScript(pSpriteData);
            return;
        }
        case ANIM_SCRIPT_CMD_HOLD_AT_END:
            if ((s8)pSpriteData->flags_0xAC.bytes[3] == BATTLE_ANIM_ID_DEFAULT) {
                goto animDefaultReset;
            }
            pSpriteData->animScriptWaitTimer = 0;
            if (pSpriteData->pCallback != NULL) {
                ((SpriteScriptCallback)pSpriteData->pCallback)(pSpriteData);
            }
            SPRITE_BITS(pSpriteData)->animScriptState = ANIM_SCRIPT_STATE_HELD;
            return;
        case ANIM_SCRIPT_CMD_LOOP: {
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
        case ANIM_SCRIPT_CMD_JUMP:
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            goto dispatch;
        case ANIM_SCRIPT_CMD_WAIT: {
            s32 waitFrames;
            s32 timer;

            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + g_AnimScriptCommandLengths[code];
            if (pArgs[0] & 0x80) {
                timer = (pArgs[0] & 0x7F) + 1;
                g_WorkListCurTimer = timer;
                pSpriteData->animScriptWaitTimer++;
                return;
            }
            waitFrames = (pArgs[0] + 2) * SPRITE_BITS(pSpriteData)->speed / ANIM_SCRIPT_SPEED_SCALE;
            if (waitFrames == 0) {
                waitFrames = 1;
            }
            pSpriteData->animScriptWaitTimer += waitFrames;
            return;
        }
        case ANIM_SCRIPT_CMD_EXEC_COMMAND_VAR:
            SpriteAnimScriptExecCommand(pSpriteData, pArgs[0], AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1));
            break;
        case BATTLE_ANIM_CMD_NOP:
            break;
        default:
            SpriteAnimScriptExecCommand(pSpriteData, code, pArgs);
            break;
        }
        pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + g_AnimScriptCommandLengths[code];
        goto dispatch;
    }
}
