#include "common.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/memory.h"
#include "battle/actor.h"
#include "libgear/main.h"

extern u8 g_BattleActorDrawEnabled;
extern BattleActor *g_BattleActors[];
extern Temp8 *g_BattleSoundBankMain;
extern Temp8 *g_BattleSoundBankSecondary;
extern s16 BattleInterpolateSine(s16 angle, s16 divisor, s16 base);
extern s16 BattleInterpolateRise(s16 angle, s16 divisor, s16 base);
extern s16 BattleInterpolateFall(s16 angle, s16 divisor, s16 base);
extern s16 BattleInterpolateFallClamped(s16 angle, s16 divisor, s16 base);
extern u16 g_BattleCurrentActorSlot;
extern u16 g_BattleCommandActorMask;
extern u8 g_BattleBlockPool[];
extern s32 BattleFindFirstActorInMask(void);
extern void BattleStartOrQueueActorAction(BattleActor *pActor, BattleActor *pSource, void *pPool, s32 command);
extern void BattleRunActorScript(BattleActor *pActor, void *pPool, s32 result, s32 frames, s32 steps);
extern void BattleSnapActorToGround(BattleActor *pActor);
extern s32 BattleUpdateScaledSpriteTransforms(BattleSprite* pSprites, s32 scale);
extern s32 BattleUpdateSpriteTransforms(BattleSprite* pSprites, s32 scale);
extern s32 BattleUpdateJointObjects(u8 *pPool, BattleSprite *pSprites, u32 blockTag, s32 scale);
extern void BattleRunActorStepScript(BattleActor *pActor, u8 *pPool, u8 *quadIndex);
extern BattleBlock *BattleAllocBlock(void *pPool);
extern s32 BattleFreeBlock(void *pPool, BattleBlock *pBlock);

// One 0x48-byte row of the battle command queue at g_BattleActorCommandIds. A row whose
// command byte still reads 0xF7 has not been dispatched yet; 0xFF ends the
// queue. The same rows are reachable from the other battle units by other
// field offsets, so only the fields read here are named.
typedef struct {
    /* 0x00 */ u8 slotResults[0x2F];
    /* 0x2F */ u8 messageStringId; // 0xF7: queued but not dispatched yet, 0xFF: end of the queue
    /* 0x30 */ u8 unk30[0x16];
    /* 0x46 */ u16 slotMask; // the slots the row's command acts on (misc33 BattleActorRow.slotMask)
} BattleCommandRow; // Size: 0x48

extern BattleCommandRow g_BattleActorCommandIds[];

// A queued move command: a step count at +0x2, a point count at +0x12 and the
// point list at the offset in +0x14, which BattleSetupActorStepScript hands to
// the actor. 0x18 is a lower bound on its size; only the fields read here are typed.
typedef struct {
    /* 0x00 */ u16 unk0;
    /* 0x02 */ u16 frameCount;
    /* 0x04 */ u8 unk4[0xC];
    /* 0x10 */ s16 distance; // the distance the move covers, before the actor's scale
    /* 0x12 */ u16 numCommands;
    /* 0x14 */ u32 dataOffset; // byte offset of the point list from the record start
} BattleAnimation; // Size: 0x18

// The block pActor->pBuffer points at: its +4 word is where the action-value
// table continues for the command ids that do not fit +0x8's table, i.e. a
// pointer into the middle of the same table (id 0x4E is its first entry).
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ s32 *pTailTable;
} BattleActorBuffer; // Size: 0x8

// One 0x70-byte entry of the per-actor entry array BattleAllocActorTrails
// allocates; only the sprite index and the word at +8 are initialised here.
typedef struct {
    /* 0x00 */ s16 spriteIndex; // negative = the entry is idle
    /* 0x02 */ u8 unk02[0x6];
    /* 0x08 */ u32 unk8;
    /* 0x0C */ u8 unk0C[0x64];
} BattleTrail; // Size: 0x70

// One 0x1C-byte row of the per-slot position table at g_BattleSlotPositions: x at +0, z at
// +2 and the height y at +4.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
    /* 0x4 */ u16 y;
    /* 0x6 */ u8 unk6[0x16];
} BattleSlotPosition; // Size: 0x1C

extern BattleSlotPosition g_BattleSlotPositions[];

u8 BattleClampScaledByte(s16 factor, s16 value, s32 base) {
    s16 result;

    result = base + value * factor / 256;
    if (result >= 0x100) {
        result = 0xFF;
    }
    return result;
}
void BattleSetCurrentActorAndQueueCommand(u8 *pSource, u16 slot, u16 mask, void *command) {
    BattleActor *pActor;

    pActor = g_BattleActors[slot];
    g_BattleCurrentActorSlot = slot;
    g_BattleCommandActorMask = mask;
    pActor->isCountdownPending = 0;
    if (g_BattleActors[slot] != 0) {
        if (!(slot == BattleFindFirstActorInMask())) {
            BattleStartOrQueueActorAction(g_BattleActors[slot], (BattleActor *)pSource, g_BattleBlockPool, command);
        }
    }
}
s32 BattleGetActorHeight(s32 slot) {
    BattleActor *pActor;

    pActor = g_BattleActors[slot];
    if (pActor != 0) {
        return (pActor->height * ((pActor->scale * pActor->pSprites->scale.vy) >> 12)) >> 12;
    }
    return 0;
}
s32 BattleGetActorRadius(s32 slot) {
    BattleActor *pActor;
    s32 size;
    s32 spriteScale;
    s32 radius;

    radius = 0;
    pActor = g_BattleActors[slot];
    if (pActor != 0) {
        if (pActor->flags4A & 8) {
            size = pActor->width;
            spriteScale = pActor->pSprites->scale.vx;
        } else {
            size = pActor->depth;
            spriteScale = pActor->pSprites->scale.vz;
        }
        radius = (g_BattleActors[slot]->scale * spriteScale) >> 12;
        radius = (size * radius) >> 12;
    }
    return radius;
}
void BattleAllocActorTrails(BattleActor *pActor) {
    BattleTrail *pTrails;
    s32 i;

    if (pActor->numTrails != 0) {
        pTrails = HeapAlloc(pActor->numTrails * sizeof(BattleTrail), 0);
        for (i = 0; i < pActor->numTrails; i++) {
            pTrails[i].spriteIndex = -1;
            pTrails[i].unk8 = 0;
        }
        pActor->pTrails = (mem_addr)pTrails;
    }
}
void BattleSetActorDefaultAnimation(s32 slot, u16 command) {
    BattleActor *pActor;

    pActor = g_BattleActors[slot];
    if (pActor != 0) {
        pActor->commands[0] = command;
    }
}
void BattleSetActorDrawEnabled(u32 value) {
    g_BattleActorDrawEnabled = value & 1;
}
void BattleSwapActorSlots(s32 slotA, s32 slotB) {
    BattleActor *pTemp;

    g_BattleActors[slotA]->doUpdate = 0;
    g_BattleActors[slotB]->doUpdate = 1;
    pTemp = g_BattleActors[slotA];
    g_BattleActors[slotA] = g_BattleActors[slotB];
    g_BattleActors[slotB] = pTemp;
}
u8 BattleGetQueuedCommandCode(s32 row) {
    s32 pending = 0xF7;
    u8 code;

    do {
        code = g_BattleActorCommandIds[row].messageStringId;
        row++;
    } while (code == pending);
    if (code == 0xFF) {
        code = 0xFE;
    }
    return code;
}
s16 (*BattleGetAngleOffsetFunction(s32 interpolation))(s16 angle, s16 divisor, s16 base) {
    switch (interpolation) {
    case 1:
        return BattleInterpolateRise;
    case 2:
        return BattleInterpolateFall;
    case 3:
        return BattleInterpolateFallClamped;
    }
    return BattleInterpolateSine;
}

// Resets an actor's script state and points it at its action tables.
// (lib_gear func_801E3534 is the twin).
void BattleInitActorScript(BattleActor *pActor, s32 pPool, s32 actionTable, s32 actionTableLow) {
    pActor->pScriptTable = actionTable;
    pActor->pBuffer = 0;
    pActor->pScript = 0;
    pActor->pActionTableLow = actionTableLow;
    pActor->pActionTableHigh = 0;
    pActor->commandCount = 0;
    pActor->frame = -1;
    pActor->followTargetId = 0;
    pActor->isCountdownPending = 0;
    pActor->useScaledMatrices = 0;
    pActor->isBusy = 0;
    pActor->savedActorMask = -1;
    pActor->blockTag = 0xFFFF;
    pActor->parentActorSlot = 0xFF;
    pActor->depthShade = 0x6B;
    pActor->rotOffset[0] = 0;
    pActor->rotOffset[1] = 0;
    pActor->rotOffset[2] = 0;
    pActor->rotStep[0] = 0;
    pActor->rotStep[1] = 0;
    pActor->rotStep[2] = 0;
    pActor->posOffset[0] = 0;
    pActor->posOffset[1] = 0;
    pActor->posOffset[2] = 0;
    pActor->posStep[0] = 0;
    pActor->posStep[1] = 0;
    pActor->posStep[2] = 0;
    pActor->targetX = 0;
    pActor->targetY = 0;
    pActor->targetZ = 0;
    pActor->moveDistance = 1;
    pActor->skipGroundSnap = 0;
    pActor->groundTriangleIndex = -1;
}

// Appends one command byte to the actor's pending command queue, or, when the
// queue is empty, seeds the actor's current command from the source actor's
// command tables. The two per-command byte queues sit at 0x2A (command) and
// 0x2E (argument); 0x2B counts the entries already queued.
void BattleStartOrQueueActorAction(BattleActor *pActor, BattleActor *pSource, void *pPool, s32 command) {
    s32 *pGroupTable;
    u16 mask;

    if (pActor != 0) {
        if (pSource != 0) {
            if (pActor->commandCount != 0) {
                if (pActor->commandCount < 5) {
                    pActor->commandCount = pActor->commandCount + 1;
                }
                pActor->commands[pActor->commandCount] = pSource->actorSlot;
                pActor->commandArgs[pActor->commandCount] = command;
            } else {
                if (command < 0x50) {
                    pActor->pScript = ((s32 *)(u32)pSource->pScriptTable)[command];
                } else {
                    pGroupTable = ((BattleActorBuffer *)(u32)pSource->pBuffer)->pTailTable;
                    pActor->pScript = pGroupTable[command - 0x4E];
                }
                mask = g_BattleCommandActorMask;
                pActor->repeatCount = 0;
                pActor->frameTimer = 0;
                pActor->pWaitScript = 0;
                pActor->pGroundScript = 0;
                pActor->pArrivalScript = 0;
                pActor->isModelLoading = 0;
                pActor->modelBitMask = mask;
                BattleRunActorScript(pActor, pPool, -1, 1, 0);
            }
        }
    }
}
s32 BattleStepActorAnimation(BattleActor *pActor, u8 *pPool, s32 frames, u8 *quadIndex, s32 stepIncrement) {
    s32 result;
    s32 i;

    if (pActor->pMesh != 0) {
        result = 0;
        if (pActor->doUpdate != 0) {
            BattleSnapActorToGround(pActor);
            if (pActor->useScaledMatrices != 0) {
                BattleUpdateScaledSpriteTransforms(pActor->pSprites, pActor->scale);
            } else {
                BattleUpdateSpriteTransforms(pActor->pSprites, pActor->scale);
            }
            for (i = 0; i < frames; i++) {
                result |= BattleUpdateJointObjects(pPool, pActor->pSprites, pActor->blockTag, pActor->scale);
                BattleRunActorStepScript(pActor, pPool, quadIndex);
            }
        }
        BattleRunActorScript(pActor, pPool, result, frames, stepIncrement);
    }
    return result;
}
void BattleUpdateActorAttachment(BattleActor *pActor) {
    BattleSprite *pSprites;
    MATRIX *pMatrix;
    s32 jointIndex;
    SVECTOR offset;

    pMatrix = (MATRIX *)PSX_SCRATCH;
    if (g_BattleActors[pActor->parentActorSlot] != NULL) {
        if (!(pActor->flags4A & 0x10)) {
            pActor->doUpdate = g_BattleActors[pActor->parentActorSlot]->doUpdate;
        }
        if (pActor->doUpdate != 0) {
            if (pActor->isAttached != 0) {
                jointIndex = pActor->parentJointIndex;
                if (jointIndex != 0) {
                    pSprites = g_BattleActors[pActor->parentActorSlot]->pSprites;
                    MulMatrix0(&pSprites->globalTransform,
                               &((BattleSprite *)(jointIndex * sizeof(BattleSprite) + (s32)pSprites))
                                    ->globalTransform,
                               pMatrix);
                } else {
                    pMatrix = &g_BattleActors[pActor->parentActorSlot]->pSprites->globalTransform;
                }
                MulMatrix2(pMatrix, &pActor->pSprites->localTransform);
                MulMatrix2(pMatrix, &pActor->pSprites->globalTransform);
            }
            jointIndex = pActor->parentJointIndex;
            if (jointIndex != 0) {
                pSprites = g_BattleActors[pActor->parentActorSlot]->pSprites;
                CompMatrix(&pSprites->localTransform,
                           &((BattleSprite *)(jointIndex * sizeof(BattleSprite) + (s32)pSprites))
                                ->globalTransform,
                           pMatrix);
            } else {
                pMatrix = &g_BattleActors[pActor->parentActorSlot]->pSprites->localTransform;
            }
            SetRotMatrix(pMatrix);
            SetTransMatrix(pMatrix);
            offset.vx = pActor->attachOffsetX;
            offset.vy = pActor->attachOffsetY;
            offset.vz = pActor->attachOffsetZ;
            gte_ldv0(&offset);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl((u8 *)pActor->pSprites + 0x20);
            gte_stlvnl((u8 *)pActor->pSprites + 0x5C);
        }
    } else {
        pActor->parentActorSlot = 0xFF;
    }
}
// A point of the stage: two of them make one entry of BattleStageData.points.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 z;
} BattleStagePoint; // Size: 0x6

typedef struct {
    /* 0x0 */ BattleStagePoint first;
    /* 0x6 */ BattleStagePoint second;
} BattleStagePointPair; // Size: 0xC

typedef struct {
    /* 0x0 */ u16 x0;
    /* 0x2 */ u16 z0;
    /* 0x4 */ u16 x1;
    /* 0x6 */ u16 z1;
} BattleStageArea; // Size: 0x8

// The streamed stage data behind g_BattleStageData; only the fields read here are typed.
typedef struct {
    /* 0x000 */ u8 unk0[0x100];
    /* 0x100 */ BattleStageArea areas[1]; // indexed with a slot's g_BattleSlotRecords byte
    /* 0x108 */ u8 unk108[0x23C];
    /* 0x344 */ s16 distanceScale;
    /* 0x346 */ u8 unk346[0x19];
    /* 0x35F */ u8 soundMode;
    /* 0x360 */ u8 unk360[0x11C];
    /* 0x47C */ BattleStagePointPair points[9];
} BattleStageData; // Size: 0x4E8

// An archive ResolveArchiveEntryPointers has turned into pointers: a count, then the entries.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ void *entries[6];
} BattleActorFile; // Size: 0x1C

extern BattleStageData *g_BattleStageData;
extern MATRIX *g_BattleColorMatrix;
extern s32 g_BattleCommandRowIndex;
extern SpriteAnimPackage g_SpriteAnimPackageDirs6;
extern u8 g_BattleActorActionFileBases[];
extern u8 g_BattleCameraTweenTag;
extern u8 g_BattleCameraTweenStatus;
extern u8 g_BattleCameraTweenSnap;
extern u16 g_BattleCameraTweenYaw;
extern u16 g_BattleCameraTweenPitch;
extern u16 g_BattleCameraTweenDistance;
extern u16 g_BattleCameraTweenHeight;
extern u16 g_BattleCameraTweenLookAtYaw;
extern u16 g_BattleCameraTweenLookAtDistance;
extern u16 g_BattleCameraTweenLookAtHeight;
extern u16 g_BattleQueuedStageFileIndex;
extern u8 g_BattleCameraTweensActive;
extern u16 g_BattleDeadSlotMask;
extern u8 g_BattleSlotRecords[][BATTLE_ACTOR_SLOT_STRIDE];
extern SVECTOR g_BattleCameraEye;
extern SVECTOR g_BattleCameraLookAt;
extern u8 g_BattleStageIndex;
extern u8 g_BattleStageLoadQueued;
extern u8 g_FlagTimerWorkListAdds;
extern s32 g_NumFlaggedTimerWorkListEntries;
extern void BattleSetPartTransform(BattleActor *pActor, BattleSprite *pSprite, char flags, s16 x, s16 y, s16 z);
extern s32 BattleApplySpriteAnimFrame(BattleSprite *pSprites, BattleAnimation *pFrame);
extern s16 BattleComputeLocalAxisCoordinate(s32 *pAxis, VECTOR *pV0, VECTOR *pV1, s32 divisor);
extern s32 BattleFindGroundTriangle(SVECTOR *pPoint, s32 hint, s32 arg2);
extern void BattleFreeActorBuffer(BattleActor *pActor);
extern void BattleFreeAllSpriteBlocks(void *pPool, BattleSprite *pSprites);
extern void BattleFreeJointTweens(void *pPool, BattleSprite *pSprites, s32 index, u32 flags);
extern void BattleFreeSpriteBlocksByTag(void *pPool, BattleSprite *pSprites, u8 tag);
extern BattleAnimation *BattleGetActorActionEntry(BattleActor *pActor, u32 id, s32 *pOut);
extern s32 BattleGetPendingTaskCount(void);
extern void BattleRequestGearCommandRow(void);
extern u8 BattleIsEnemyGearInSlotArea(u8 slot);
extern void BattleModelQueueTransformCommand(BattleActor *pActor, void *pPool, BattleSprite *pSprite, u8 flags,
                                             u8 command, u8 tag, u8 blockFlags, s16 x, s16 y, s16 z, s16 dx, s16 dy, s16 dz,
                                             s16 duration);
extern void BattleReleaseCameraTweens(void *pPool);
extern void BattleRequestStageLoad(s16 stage);
extern s32 BattleResolveTargetSlot(BattleActor *pActor, u32 id, s16 *pMask);
extern void BattleSetActorFlag34(u8 slot);
extern void BattleFollowSlotsWithCamera(void);
extern void BattleHoldCamera(void);
extern void BattleSetCameraTween(void *pPool, s32 index, s32 opcode, s32 tag, s16 x, s16 y, s16 z, s16 dx, s16 dy,
                                      s16 dz, s16 duration);
extern void BattleSetPartVisibility(BattleActor *pActor, BattleSprite *pSprite, s32 flags);
extern s32 BattleSetupSpriteKeyframeObjects(void *pPool, BattleSprite *pSprites, BattleAnimation *pFrame, u32 flags,
                                            s32 tag);
extern void BattleTickCountersAndFreeExtraActor(void);
extern s32 BattleQueueSpriteKeyframeTweens(void *pPool, BattleSprite *pSprites, BattleAnimation *pFrame, u32 frames, u32 arg4,
                         u32 arg5, s32 arg6);
extern s32 BattleSetupSpriteKeyframeObjectsKeepPose(void *pPool, BattleSprite *pSprites, BattleAnimation *pFrame, u32 flags, s32 tag);
extern void BattleFreeActor(s32 slot);
extern int abs(int value);
extern int rand(void);
extern s32 BattleFindTriangleContainingPoint(SVECTOR *pPoint);
extern s32 BattleProjectPointOntoIndexedTriangle(s32 arg0, s32 index, s32 arg2);
extern void BattleShowCommandResultsIfStateExists(void);
extern void BattleFreeTextureAnimation(Temp8 *pTexture);
extern void BattleInitializeTextureAnimation(Temp8 *pTexture, Temp8 *pSource, u16 mode, u32 effects, MATRIX *pRows, s16 x0, s16 y0,
                          s16 color0, s16 x1, s16 y1, s16 color1, s16 x, s16 y, u32 width, u32 height,
                          s16 angleStep, s16 divisor, s16 offset, s16 (*pInterpolate)(s16, s16, s16));
void BattleUpdateActorFollowTarget(BattleActor *pActor);
void BattleQueueSpriteRotationTween(u8 *pPool, BattleSprite *pSprite, s32 duration, s32 x, s32 y, s32 z);
void BattleQueueSpriteHomingTween(u8 *pPool, BattleSprite *pSprite, s32 mode, s32 turnRate, s32 turnGain, s32 duration,
                                     s32 targetX, s32 targetY, s32 targetZ);
void BattleSetupActorStepScript(BattleActor *pActor, BattleAnimation *pCommand, s32 useStepCount);
s32 BattleGetSoundBankId(BattleActor *pActor, s32 bank);
void BattleStopActorStepScript(BattleActor *pActor);
s32 BattleGetActorTargetDistance(BattleActor *pActor);
void BattleTransferPartSubtree(void *pPool, s32 index, BattleSprite *pSprites, BattleSprite *pOther);
void BattleReturnVisibleParts(BattleSprite *pParts, BattleSprite *pOther);

// The actor script interpreter: runs pActor's bytecode until an opcode waits or ends it.
// low, high, low2, high2 and even opcode are shared by many cases on purpose: gcc's global
// allocator ranks them by reference count, and a separate local in any of the cases that use
// them (0x11, 0x12, 0x1B, 0x25, 0x29, 0x38, 0x39, 0x51, 0x60) changes every saved register.
void BattleRunActorScript(BattleActor *pActor, void *pPool, s32 result, s32 frames, s32 steps) {
    VECTOR moved;
    SVECTOR offset;
    VECTOR groundHit;
    SVECTOR ground;
    s32 i;
    s16 param;
    BattleActor *pSelf;
    s32 isRunning;
    s32 tickState;
    s16 *pScript;
    s16 *pStart;
    BattleAnimation *pEntry;
    u8 opcode;
    u8 arg;
    u8 low;
    u8 high;
    u8 low2;
    u8 high2;

    if (frames == 0 || pActor->pScript == 0) {
        return;
    }
    HeapChangeCurrentUser(4, NULL);
    tickState = 0;
    pSelf = pActor;
    for (i = 0; i < steps + 1; i++) {
        pActor->rotOffset[0] += pActor->rotStep[0];
        pActor->rotOffset[1] += pActor->rotStep[1];
        pActor->rotOffset[2] += pActor->rotStep[2];
        pActor->posOffset[0] += pActor->posStep[0];
        pActor->posOffset[1] += pActor->posStep[1];
        pActor->posOffset[2] += pActor->posStep[2];
        pActor->pSprites->rot[0] += (s16)pActor->rotOffset[0] >> 3;
        pActor->pSprites->rot[1] += (s16)pActor->rotOffset[1] >> 3;
        pActor->pSprites->rot[2] += (s16)pActor->rotOffset[2] >> 3;
        offset.vx = (s16)pActor->posOffset[0] * pActor->pSprites->scale.vx >> 12;
        offset.vy = (s16)pActor->posOffset[1] * pActor->pSprites->scale.vy >> 12;
        offset.vz = (s16)pActor->posOffset[2] * pActor->pSprites->scale.vz >> 12;
        ApplyMatrix(&pActor->pSprites->globalTransform, &offset, &moved);
        pActor->pSprites->pos[0] += pActor->scale * moved.vx >> 12;
        pActor->pSprites->pos[1] += pActor->scale * moved.vy >> 12;
        pActor->pSprites->pos[2] += pActor->scale * moved.vz >> 12;
    }
    isRunning = TRUE;
    pScript = (s16 *)pActor->pScript;
    if (pActor->pArrivalScript != 0 && BattleGetActorTargetDistance(pActor) <= pActor->arrivalDistance) {
        pScript = (s16 *)pActor->pArrivalScript;
        pActor->pArrivalScript = 0;
        goto resume;
    }
    if (pActor->pGroundScript != 0) {
        ground.vx = pActor->pSprites->pos[0];
        ground.vy = 0;
        ground.vz = pActor->pSprites->pos[2];
        pActor->groundTriangleIndex = BattleFindGroundTriangle(&ground, pActor->groundTriangleIndex, 4);
        if (pActor->groundTriangleIndex < 0) {
            pActor->groundTriangleIndex = BattleFindTriangleContainingPoint(&ground);
        }
        BattleProjectPointOntoIndexedTriangle(&ground, pActor->groundTriangleIndex, &groundHit);
        if (ground.vy < pActor->pSprites->pos[1]) {
            pActor->pSprites->pos[1] = ground.vy;
            pScript = (s16 *)pActor->pGroundScript;
            pActor->pGroundScript = 0;
            goto resume;
        }
    }
    if (pActor->pWaitScript != 0) {
        pActor->waitTimer += frames;
        if (pActor->waitTimer >= pActor->waitFrames) {
            pScript = (s16 *)pActor->pWaitScript;
            pActor->pWaitScript = 0;
        }
    }
resume:
    if (pActor->followTargetId != 0) {
        BattleUpdateActorFollowTarget(pActor);
    }
    while (isRunning) {
        pStart = pScript;
        param = *pScript++;
        opcode = param;
        arg = param >> 8;
        switch (opcode) {
        case 0x00:
            pScript = pStart;
            isRunning = FALSE;
            break;
        case 0x01:
            if (result != -1) {
                param = *pScript++;
                pActor->frameTimer += frames;
                if ((s16)pActor->frameTimer < param) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    pActor->frameTimer = 0;
                    frames = 0;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x02:
            if (pActor->isCountdownPending != 0) {
                if (BattleGetPendingTaskCount() != 0) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    g_NumFlaggedTimerWorkListEntries = 0;
                    g_FlagTimerWorkListAdds = 0;
                    pActor->isCountdownPending = 0;
                    BattleSetActorFlag34(pActor->actorSlot);
                }
            } else {
                tickState = 1;
            }
            break;
        case 0x03:
            if (pActor->isCountdownPending != 0) {
                if (BattleGetPendingTaskCount() != 0) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    g_NumFlaggedTimerWorkListEntries = 0;
                    g_FlagTimerWorkListAdds = 0;
                    pActor->isCountdownPending = 0;
                    BattleSetActorFlag34(pActor->actorSlot);
                }
            }
            break;
        case 0x04:
            param = *pScript++;
            if (pActor->pBuffer == 0) {
                s32 archiveIndex;
                s32 archiveRemainder;
                s32 entryIndex;

                ArchiveGetArchiveOffsetIndices(&archiveIndex, &archiveRemainder);
                ArchiveSetIndex(0x28, 2);
                entryIndex = arg + g_BattleActorActionFileBases[param];
                pActor->pBuffer = (s32)HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 0);
                ArchiveReadFileToBuffer(entryIndex, (u8 *)pActor->pBuffer, 0, 0);
                ArchiveSetIndex(archiveIndex, archiveRemainder);
            }
            break;
        case 0x05:
            if (pActor->isModelLoading == 0) {
                if (pActor->pBuffer != 0 && pActor->pActionTableHigh == 0) {
                    if (ArchiveDataSync() == 0) {
                        BattleActorFile *pFile;
                        SVEC2 tex;
                        SVEC2 clut;

                        ResolveArchiveEntryPointers((void *)pActor->pBuffer);
                        pFile = ((BattleActorFile *)pActor->pBuffer)->entries[1];
                        ResolveArchiveEntryPointers(pFile);
                        pActor->pSoundBank2 = (u8 *)pFile;
                        if (pFile->entries[5] != pFile->entries[4]) {
                            func_8002DDE4(pFile->entries[4], 1, 0x380, 0x100, 1, 0, 0x1D0);
                        }
                        if (((BattleActorFile *)pActor->pSoundBank2)->entries[2] !=
                                ((BattleActorFile *)pActor->pSoundBank2)->entries[1] &&
                            SoundFindSedsEntry(((BattleActorFile *)pActor->pSoundBank2)->entries[1], 0) == NULL) {
                            SoundAddSedsEntry(((BattleActorFile *)pActor->pSoundBank2)->entries[1]);
                            pActor->hasSedsEntry2 = 1;
                        } else {
                            pActor->hasSedsEntry2 = 0;
                        }
                        pFile = ((BattleActorFile *)pActor->pBuffer)->entries[0];
                        ResolveArchiveEntryPointers(pFile);
                        pFile = pFile->entries[0];
                        ResolveArchiveEntryPointers(pFile);
                        pActor->pActionTableHigh = (s32)pFile;
                        DrawSync(0);
                        HeapInsertAlloc((void *)pActor->pBuffer,
                                        (s32)((BattleActorFile *)pActor->pSoundBank2)->entries[2] - pActor->pBuffer);
                        if (((BattleActorFile *)pActor->pSoundBank2)->entries[1] !=
                            ((BattleActorFile *)pActor->pSoundBank2)->entries[0]) {
                            tex.x = 0x380;
                            tex.y = 0x100;
                            clut.x = 0;
                            clut.y = 0x1D0;
                            SpriteSetupAnimPackage(&g_SpriteAnimPackageDirs6,
                                                   ((BattleActorFile *)pActor->pSoundBank2)->entries[0], tex, clut, 0);
                        }
                        pActor->isModelLoading = 1;
                    }
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                if (ArchiveDataSync() != 0) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    pActor->isModelLoading = 0;
                }
            }
            break;
        case 0x06:
            BattleFreeActorBuffer(pActor);
            break;
        case 0x07:
            ArchiveStopTransfer(0);
            break;
        case 0x08:
            BattleFreeAllSpriteBlocks(pPool, pActor->pSprites);
            BattleStopActorStepScript(pActor);
            break;
        case 0x09:
            BattleFreeSpriteBlocksByTag(pPool, pActor->pSprites, arg);
            break;
        case 0x0A:
            BattleFreeJointTweens(pPool, pActor->pSprites, arg, 7);
            break;
        case 0x0B: {
            BattleSprite *pSprite = pActor->pSprites;
            s32 count;
            s32 n;

            BattleFreeAllSpriteBlocks(pPool, pSprite);
            count = pSprite->count - 1;
            for (n = 0; n < count; n++) {
                pSprite++;
                pSprite->rot[0] = 0;
                pSprite->rot[1] = 0;
                pSprite->rot[2] = 0;
                pSprite->pos[0] = 0;
                pSprite->pos[1] = 0;
                pSprite->pos[2] = 0;
                pSprite->doTransform = 1;
                pSprite->doRotate = 1;
            }
            break;
        }
        case 0x0C:
            pActor->rotOffset[0] = 0;
            pActor->rotOffset[1] = 0;
            pActor->rotOffset[2] = 0;
            pActor->rotStep[0] = 0;
            pActor->rotStep[1] = 0;
            pActor->rotStep[2] = 0;
            pActor->posOffset[0] = 0;
            pActor->posOffset[1] = 0;
            pActor->posOffset[2] = 0;
            pActor->posStep[0] = 0;
            pActor->posStep[1] = 0;
            pActor->posStep[2] = 0;
            break;
        case 0x0D:
            BattleFreeJointTweens(pPool, pActor->pSprites, arg, 1);
            break;
        case 0x0E:
            BattleFreeJointTweens(pPool, pActor->pSprites, arg, 2);
            break;
        case 0x0F:
            BattleFollowSlotsWithCamera();
            BattleReleaseCameraTweens(pPool);
            g_BattleCameraTweensActive = 0;
            break;
        case 0x10: {
            BattleAnimation *pEntry = BattleGetActorActionEntry(pActor, arg, &i);

            BattleApplySpriteAnimFrame(pActor->pSprites, pEntry);
            break;
        }
        case 0x11:
            pEntry = BattleGetActorActionEntry(pActor, arg, &i);
            param = *pScript++;
            if (i == 0) {
                u8 flags = param >> 8;

                low = (u8)param;
                BattleSetupSpriteKeyframeObjectsKeepPose(pPool, pActor->pSprites, pEntry, flags, low);
                result = -1;
                pActor->moveDistance = abs(pEntry->distance * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12);
                BattleSetupActorStepScript(pActor, pEntry, flags);
            }
            break;
        case 0x12:
            pEntry = BattleGetActorActionEntry(pActor, arg, &i);
            param = *pScript++;
            if (i == 0) {
                low = (u8)param;
                high = param >> 8;
                BattleSetupSpriteKeyframeObjects(pPool, pActor->pSprites, pEntry, high, low);
                result = -1;
                pActor->moveDistance = abs(pEntry->distance * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12);
            }
            break;
        case 0x13:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            low2 = (u8)param;
            high2 = param >> 8;
            BattleQueueSpriteKeyframeTweens(pPool, pActor->pSprites, BattleGetActorActionEntry(pActor, low, &i), high2, arg, low2, high);
            result = -1;
            BattleStopActorStepScript(pActor);
            break;
        case 0x14: {
            u8 sourceId;

            param = *pScript++;
            sourceId = param;
            high = param >> 8;
            high2 = BattleResolveTargetSlot(pActor, sourceId, &param);
            BattleResolveTargetSlot(pActor, arg, &param);
            low2 = pActor->commandCount;
            if (arg == 0xFD) {
                pActor->commandCount = 0;
            }
            for (i = 0; i < 13; i++) {
                if ((param >> i) & 1) {
                    if (sourceId == 0xFF) {
                        BattleStartOrQueueActorAction(g_BattleActors[i], g_BattleActors[i], pPool, high);
                    } else {
                        BattleStartOrQueueActorAction(g_BattleActors[i], g_BattleActors[high2], pPool, high);
                    }
                }
            }
            pActor->commandCount = low2;
            if (arg == 0xFD) {
                return;
            }
            break;
        }
        case 0x15: {
            BattleActor *pNew;
            BattleSprite *pNewSprites;

            param = *pScript++;
            for (i = 0x13; i < 0x1F; i++) {
                if (g_BattleActors[i] == NULL) {
                    pNew = HeapAlloc(sizeof(BattleActor), 1);
                    break;
                }
            }
            *pNew = *pActor;
            g_BattleActors[i] = pNew;
            pNew->frame = -1;
            pNew->blockTag = 0xFFFF;
            pNew->frameTimer = 0;
            pNew->followTargetId = 0;
            pNew->parentActorSlot = 0xFF;
            pNew->textureOffsetX = -1;
            pNew->hasSedsEntry1 = 0;
            pNew->pModelFile = 0;
            pNew->pModelSource = 0;
            pNew->depthShade = 0x6B;
            pNew->pScript = 0;
            pNew->linkedActorSlot = pActor->actorSlot;
            pNew->actorSlot = i;
            pNew->numCloths = 0;
            pNew->numTextures = 0;
            BattleAllocActorTrails(pNew);
            pNewSprites = HeapAlloc(pActor->pSprites->count * sizeof(BattleSprite), 1);
            pNew->pSprites = pNewSprites;
            for (i = 0; i < pActor->pSprites->count; i++) {
                pNewSprites[i] = pActor->pSprites[i];
                if (pActor->pSprites[i].pParent != NULL) {
                    pNewSprites[i].pParent =
                        &pNewSprites[((u32)pActor->pSprites[i].pParent - (u32)pActor->pSprites) / sizeof(BattleSprite)];
                }
                pNewSprites[i].isVisible = 0;
                pNewSprites[i].pRotTween = NULL;
                pNewSprites[i].pPosTween = NULL;
            }
            BattleTransferPartSubtree(pPool, param, pActor->pSprites, pNewSprites);
            if (arg != 0xFF) {
                BattleStartOrQueueActorAction(pNew, pNew, pPool, arg);
            }
            break;
        }
        case 0x16:
            BattleReturnVisibleParts(pActor->pSprites, g_BattleActors[pActor->linkedActorSlot]->pSprites);
            BattleFreeActor(pActor->actorSlot);
            if (arg != 0xFF) {
                BattleStartOrQueueActorAction(g_BattleActors[pActor->linkedActorSlot],
                                              g_BattleActors[pActor->linkedActorSlot], pPool, arg);
            }
            return;
        case 0x17:
            BattleFreeActor(pActor->actorSlot);
            return;
        case 0x18: {
            BattleAnimation *pEntry = BattleGetActorActionEntry(pActor, arg, &i);

            BattleSetupActorStepScript(pActor, pEntry, *pScript++);
            break;
        }
        case 0x19:
            BattleStopActorStepScript(pActor);
            break;
        case 0x1A: {
            RECT rect;
            s16 x;
            s16 y;
            s16 width;

            rect.x = *pScript++;
            rect.y = *pScript++;
            x = *pScript++;
            y = *pScript++;
            width = *pScript++;
            rect.w = (width + 1) / 2 * 2;
            rect.h = *pScript++;
            if (arg & 1) {
                if (pActor->textureOffsetX < 0) {
                    break;
                }
                rect.x += pActor->textureOffsetX;
                rect.y += pActor->textureOffsetY;
                x += pActor->textureOffsetX;
                y += pActor->textureOffsetY;
            }
            MoveImage(&rect, x, y);
            break;
        }
        case 0x1B:
            if (arg < pActor->numTextures) {
                Temp8 *pSource;
                MATRIX *pRows;
                s16 (*pInterpolate)(s16, s16, s16);
                s16 x0;
                s16 y0;
                s16 color0;
                s16 x1;
                s16 y1;
                s16 color1;
                s16 x;
                s16 y;

                param = *pScript++;
                low = (u8)param;
                if (low != 0xFF && low < pActor->numTextures) {
                    pSource = &pActor->pTextures[low];
                } else {
                    pSource = NULL;
                }
                high = param >> 8;
                if ((high & 0x7F) < 4) {
                    pRows = NULL;
                } else {
                    pRows = g_BattleColorMatrix;
                }
                param = *pScript++;
                low2 = (u8)param;
                high2 = param >> 8;
                pInterpolate = BattleGetAngleOffsetFunction(high2);
                x0 = *pScript++;
                y0 = *pScript++;
                color0 = *pScript++;
                x1 = *pScript++;
                y1 = *pScript++;
                color1 = *pScript++;
                x = *pScript++;
                y = *pScript++;
                if (high & 0x80) {
                    if (pActor->textureOffsetX < 0) {
                        pScript += 5;
                        break;
                    }
                    x += pActor->blendOffsetX;
                    y += pActor->blendOffsetY;
                    if ((low2 & 0xF) == 1) {
                        x0 += pActor->blendOffsetX;
                        y0 += pActor->blendOffsetY;
                    }
                    if ((low2 >> 4) == 1) {
                        x1 += pActor->blendOffsetX;
                        y1 += pActor->blendOffsetY;
                    }
                }
                BattleInitializeTextureAnimation(&pActor->pTextures[arg], pSource, high & 0x7F, low2 | 0x700, pRows, x0, y0, color0, x1,
                              y1, color1, x, y, *pScript++, *pScript++, *pScript++, *pScript++, *pScript++,
                              pInterpolate);
            } else {
                pScript += 15;
            }
            break;
        case 0x1C:
            if (arg < pActor->numTextures) {
                BattleFreeTextureAnimation(&pActor->pTextures[arg]);
            }
            break;
        case 0x1D:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            BattleModelQueueTransformCommand(pActor, pPool, &pActor->pSprites[arg], low, high, (u8)param, param >> 8,
                                             *pScript++, *pScript++, *pScript++, *pScript++, *pScript++, *pScript++,
                                             *pScript++);
            result = -1;
            break;
        case 0x1E:
            pActor->useScaledMatrices = arg;
            break;
        case 0x1F: {
            BattleActor *pOther = g_BattleActors[(u8)BattleResolveTargetSlot(pSelf, arg, &param)];

            if (pOther != NULL) {
                pActor = pOther;
            }
            break;
        }
        case 0x20:
            if (result != -1) {
                if (result & 0x100) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x21:
            pActor->blockTag = arg;
            if (result != -1) {
                if (result & 1) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x22:
            if (result != -1) {
                param = *pScript++;
                if (arg == 0xFF) {
                    if (!(result & 0x400)) {
                        pScript = pStart;
                        isRunning = FALSE;
                    } else {
                        pActor->repeatCount++;
                        if (pActor->repeatCount < param) {
                            pScript = pStart;
                            isRunning = FALSE;
                        } else {
                            pActor->repeatCount = 0;
                        }
                    }
                } else {
                    pActor->blockTag = arg;
                    if (!(result & 4)) {
                        pScript = pStart;
                        isRunning = FALSE;
                    } else {
                        pActor->repeatCount++;
                        if (pActor->repeatCount < param) {
                            pScript = pStart;
                            isRunning = FALSE;
                        } else {
                            pActor->repeatCount = 0;
                        }
                    }
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x23:
            BattleSetPartVisibility(pActor, &pActor->pSprites[*pScript++], arg);
            break;
        case 0x24:
            if (pActor != NULL) {
                pActor->doUpdate = arg & 1;
            }
            break;
        case 0x25: {
            MATRIX identity;
            VECTOR delta;
            VECTOR axisX;
            VECTOR axisY;
            VECTOR axisZ;
            s16 axis[3];
            u16 x;
            u16 y;
            u16 z;

            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            BattleResolveTargetSlot(pActor, low, &param);
            x = *pScript++;
            y = *pScript++;
            z = *pScript++;
            for (i = 0; i < 13; i++) {
                if (((param >> i) & 1) && g_BattleActors[i] != NULL) {
                    g_BattleActors[i]->parentJointIndex = high;
                    g_BattleActors[i]->parentActorSlot = pActor->actorSlot;
                    g_BattleActors[i]->isAttached = arg & 2;
                    g_BattleActors[i]->skipGroundSnap = 1;
                    if (arg & 1) {
                        BattleSprite *pJoint = &pActor->pSprites[high];

                        SetRotMatrix(&pJoint->globalTransform);
                        identity.t[0] = 0;
                        identity.t[1] = 0;
                        identity.t[2] = 0;
                        SetTransMatrix(&identity);
                        axis[0] = 0x1000;
                        axis[1] = 0;
                        axis[2] = 0;
                        gte_ldv0(axis);
                        gte_mvmva(1, 0, 0, 0, 0);
                        gte_stlvnl(&axisX);
                        axis[0] = 0;
                        axis[1] = 0x1000;
                        gte_ldv0(axis);
                        gte_mvmva(1, 0, 0, 0, 0);
                        gte_stlvnl(&axisY);
                        axis[1] = 0;
                        axis[2] = 0x1000;
                        gte_ldv0(axis);
                        gte_mvmva(1, 0, 0, 0, 0);
                        gte_stlvnl(&axisZ);
                        delta.vx = g_BattleActors[i]->pSprites->pos[0] - pJoint->globalTransform.t[0];
                        delta.vy = g_BattleActors[i]->pSprites->pos[1] - pJoint->globalTransform.t[1];
                        delta.vz = g_BattleActors[i]->pSprites->pos[2] - pJoint->globalTransform.t[2];
                        g_BattleActors[i]->attachOffsetX =
                            BattleComputeLocalAxisCoordinate((s32 *)&delta, &axisY, &axisZ, pActor->scale);
                        g_BattleActors[i]->attachOffsetY =
                            BattleComputeLocalAxisCoordinate((s32 *)&delta, &axisZ, &axisX, pActor->scale);
                        g_BattleActors[i]->attachOffsetZ =
                            BattleComputeLocalAxisCoordinate((s32 *)&delta, &axisX, &axisY, pActor->scale);
                    } else {
                        g_BattleActors[i]->attachOffsetX = x;
                        g_BattleActors[i]->attachOffsetY = y;
                        g_BattleActors[i]->attachOffsetZ = z;
                    }
                }
            }
            break;
        }
        case 0x26:
            BattleResolveTargetSlot(pActor, arg, &param);
            for (i = 0; i < 13; i++) {
                if (((param >> i) & 1) && g_BattleActors[i] != NULL) {
                    g_BattleActors[i]->parentActorSlot = 0xFF;
                }
            }
            break;
        case 0x27:
            if (pActor->useScaledMatrices != 0) {
                BattleUpdateScaledSpriteTransforms(pActor->pSprites, pActor->scale);
            } else {
                BattleUpdateSpriteTransforms(pActor->pSprites, pActor->scale);
            }
            break;
        case 0x28:
        case 0x29: {
            s32 distance = BattleGetActorTargetDistance(pActor);
            s32 hasReached;
            BattleSprite *pSprite;

            if (pActor->moveDistance == 0) {
                pActor->moveDistance = 1;
            }
            distance /= pActor->moveDistance;
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            hasReached = FALSE;
            pSprite = &pActor->pSprites[low];
            if (pSprite->pRotTween != NULL) {
                if (pSprite->pRotTween->curFrame == high) {
                    hasReached = TRUE;
                }
            } else if (pSprite->pPosTween != NULL && pSprite->pPosTween->curFrame == high) {
                hasReached = TRUE;
            }
            if (hasReached) {
                if (opcode == 0x28) {
                    if (distance >= arg) {
                        pScript = pStart;
                        isRunning = FALSE;
                    }
                } else if (distance < arg) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        }
        case 0x2A:
            if (BattleGetActorTargetDistance(pActor) >= pActor->moveDistance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x2B:
            if (BattleGetActorTargetDistance(pActor) <= pActor->moveDistance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x2C:
        case 0x2D: {
            s32 dx = *pScript++ - pActor->pSprites->pos[0];
            s32 dy = *pScript++ - pActor->pSprites->pos[1];
            s32 dz = *pScript++ - pActor->pSprites->pos[2];
            s32 distance = SquareRoot0(dx * dx + dy * dy + dz * dz);

            if (opcode == 0x2C) {
                if (distance >= pActor->moveDistance) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else if (pActor->moveDistance >= distance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        }
        case 0x2E:
            pActor->arrivalDistance = pActor->moveDistance;
            param = *pScript++;
            if (arg != 0) {
                pActor->pArrivalScript = (s32)pStart + param;
            } else {
                pActor->pArrivalScript = 0;
            }
            break;
        case 0x2F:
            if (BattleGetPendingTaskCount() != 0) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x30:
            *pScript++ = 0;
            break;
        case 0x31: {
            s16 *pLoop;

            param = *pScript++;
            pLoop = (s16 *)((s32)pStart + param);
            param = *pLoop++;
            high = param >> 8;
            param = *pLoop + 1;
            *pLoop++ = param;
            if (param < high) {
                pScript = pLoop;
            }
            break;
        }
        case 0x32:
            param = *pScript;
            pScript = (s16 *)((s32)pStart + param);
            break;
        case 0x33:
            param = *pScript++;
            if (g_BattleStageIndex != 0) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x34:
            param = *pScript++;
            if (pActor->isFromArchive == 0) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x35:
            param = *pScript++;
            if (rand() >= 0x4000) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x36:
            pActor->waitTimer = 0;
            pActor->waitFrames = *pScript++;
            param = *pScript++;
            if (arg != 0) {
                pActor->pWaitScript = (s32)pStart + param;
            } else {
                pActor->pWaitScript = 0;
            }
            break;
        case 0x37:
            param = *pScript++;
            if (arg != 0) {
                pActor->pGroundScript = (s32)pStart + param;
            } else {
                pActor->pGroundScript = 0;
            }
            break;
        case 0x38:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            BattleQueueSpriteHomingTween(pPool, pActor->pSprites, 0, arg, low, high, pActor->targetX,
                                            pActor->targetY, pActor->targetZ);
            break;
        case 0x39:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            BattleQueueSpriteHomingTween(pPool, pActor->pSprites, 1, arg, low, high, pActor->targetX,
                                            pActor->targetY, pActor->targetZ);
            break;
        case 0x3A:
            if (BattleGetQueuedCommandCode(2) == 0xFE || pActor->isFromArchive == 0 || pActor->isCountdownPending != 0) {
                if (BattleGetPendingTaskCount() != 0) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            }
            break;
        case 0x3B:
            param = *pScript++;
            if ((g_BattleDeadSlotMask >> pActor->actorSlot) & 1) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x3C:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            SoundFadeElementVolumeById(low + BattleGetSoundBankId(pActor, arg), 0, high);
            break;
        case 0x3D:
            param = pActor->commandCount;
            if (param >= 2) {
                for (i = 1; i < param; i++) {
                    if (pActor->commandArgs[i + 1] == arg) {
                        goto runQueuedCommands;
                    }
                }
            }
            break;
        case 0x3E:
            low = TRUE;
            for (i = 0; i < 13; i++) {
                if ((g_BattleCommandActorMask >> i) & 1) {
                    switch (g_BattleActorCommandIds[g_BattleCommandRowIndex - 1].slotResults[i]) {
                    case 0:
                    case 1:
                        high = 0;
                        break;
                    case 2:
                    case 3:
                    case 5:
                        high = 5;
                        break;
                    default:
                        high = 4;
                        break;
                    }
                    if (high != arg && arg < 8) {
                        low = FALSE;
                    }
                    if (arg == 8 && (g_BattleActors[i] == NULL || !(g_BattleActors[i]->flags4A & 2))) {
                        low = FALSE;
                    }
                }
            }
            param = *pScript++;
            if (low) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x3F:
            BattleShowCommandResultsIfStateExists();
            break;
        case 0x40: {
            s16 x = *pScript++;
            s16 y = *pScript++;
            s16 z = *pScript++;

            BattleQueueSpriteRotationTween(pPool, pActor->pSprites, arg, x, y, z);
            result = -1;
            break;
        }
        case 0x41: {
            s16 x = pActor->pSprites->rot[0] + *pScript++;
            s16 y = pActor->pSprites->rot[1] + *pScript++;
            s16 z = pActor->pSprites->rot[2] + *pScript++;

            BattleQueueSpriteRotationTween(pPool, pActor->pSprites, arg, x, y, z);
            result = -1;
            break;
        }
        case 0x42:
        case 0x43: {
            s32 dx = pActor->targetX - pActor->pSprites->pos[0];
            s32 dy = pActor->targetY - pActor->pSprites->pos[1];
            s32 dz = pActor->targetZ - pActor->pSprites->pos[2];
            s16 pitch;
            s16 yaw;
            s16 roll;

            if (opcode == 0x43) {
                pitch = 0;
                dy = 0;
            } else {
                pitch = ratan2(dy, SquareRoot0(dx * dx + dz * dz));
            }
            yaw = ratan2(-dx, -dz);
            roll = 0;
            if (dx != 0 || dy != 0 || dz != 0) {
                BattleQueueSpriteRotationTween(pPool, pActor->pSprites, arg, pitch, yaw, roll);
                result = -1;
            }
            break;
        }
        case 0x44:
            pActor->rotOffset[0] = *pScript++;
            pActor->rotOffset[1] = *pScript++;
            pActor->rotOffset[2] = *pScript++;
            break;
        case 0x45:
            pActor->rotOffset[0] += *pScript++;
            pActor->rotOffset[1] += *pScript++;
            pActor->rotOffset[2] += *pScript++;
            break;
        case 0x46:
            pActor->rotStep[0] = *pScript++;
            pActor->rotStep[1] = *pScript++;
            pActor->rotStep[2] = *pScript++;
            break;
        case 0x47:
            pActor->rotStep[0] += *pScript++;
            pActor->rotStep[1] += *pScript++;
            pActor->rotStep[2] += *pScript++;
            break;
        case 0x48:
            pActor->skipGroundSnap = arg;
            break;
        case 0x49:
            pActor->pSprites->pos[0] = *pScript++;
            pActor->pSprites->pos[1] = *pScript++;
            pActor->pSprites->pos[2] = *pScript++;
            break;
        case 0x4A:
            if (arg == 0xFB) {
                s32 dx = pActor->pSprites->pos[0] - pActor->targetX;
                s32 dy = pActor->pSprites->pos[1] - pActor->targetY;
                s32 dz = pActor->pSprites->pos[2] - pActor->targetZ;
                s32 distance = SquareRoot0(dx * dx + dy * dy + dz * dz) + 1;

                pActor->pSprites->pos[0] = pActor->targetX + dx * pActor->moveDistance / distance;
                pActor->pSprites->pos[1] = pActor->targetY + dy * pActor->moveDistance / distance;
                pActor->pSprites->pos[2] = pActor->targetZ + dz * pActor->moveDistance / distance;
            } else {
                u8 slot = BattleResolveTargetSlot(pActor, arg, &param);

                pActor->pSprites->pos[0] = g_BattleSlotPositions[slot].x;
                pActor->pSprites->pos[2] = g_BattleSlotPositions[slot].z;
            }
            break;
        case 0x4B:
            pActor->posOffset[0] = *pScript++;
            pActor->posOffset[1] = *pScript++;
            pActor->posOffset[2] = *pScript++;
            break;
        case 0x4C:
            pActor->posOffset[0] += *pScript++;
            pActor->posOffset[1] += *pScript++;
            pActor->posOffset[2] += *pScript++;
            break;
        case 0x4D:
            pActor->posStep[0] = *pScript++;
            pActor->posStep[1] = *pScript++;
            pActor->posStep[2] = *pScript++;
            break;
        case 0x4E:
            pActor->posStep[0] += *pScript++;
            pActor->posStep[1] += *pScript++;
            pActor->posStep[2] += *pScript++;
            break;
        case 0x4F: {
            s32 dx = pActor->targetX - pActor->pSprites->pos[0];
            s32 dy = pActor->targetY - pActor->pSprites->pos[1];
            s32 dz = pActor->targetZ - pActor->pSprites->pos[2];

            if (arg == 0) {
                arg = 1;
            }
            pActor->posOffset[2] = (SquareRoot0(dx * dx + dy * dy + dz * dz) / arg << 12) /
                                   (pActor->scale * pActor->pSprites->scale.vz >> 12) / 2;
            if (((ratan2(-dx, -dz) - (u16)pActor->pSprites->rot[1] + 0x400) & 0xFFF) < 0x800) {
                pActor->posOffset[2] = -pActor->posOffset[2];
            }
            break;
        }
        case 0x50:
            pActor->followTargetId = 0;
            pActor->targetX = *pScript++;
            pActor->targetY = *pScript++;
            pActor->targetZ = *pScript++;
            break;
        case 0x51:
            pActor->followTargetId = 0;
            opcode = BattleResolveTargetSlot(pActor, arg, &param);
            pActor->targetX = g_BattleSlotPositions[opcode].x;
            pActor->targetY = g_BattleSlotPositions[opcode].y;
            pActor->targetZ = g_BattleSlotPositions[opcode].z;
            break;
        case 0x52:
            pActor->followTargetId = arg;
            pActor->followJointIndex = *pScript++;
            pActor->targetOffsetX = *pScript++;
            pActor->targetOffsetY = *pScript++;
            pActor->targetOffsetZ = *pScript++;
            if (arg != 0) {
                BattleUpdateActorFollowTarget(pActor);
            }
            break;
        case 0x53: {
            VECTOR pointHit;
            SVECTOR point;

            point.vx = pActor->targetX;
            point.vy = 0;
            point.vz = pActor->targetZ;
            BattleProjectPointOntoIndexedTriangle(&point, BattleFindTriangleContainingPoint(&point), &pointHit);
            pActor->targetY = point.vy;
            break;
        }
        case 0x54:
            pActor->moveDistance = *pScript++ * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12;
            break;
        case 0x55:
            pActor->moveDistance += *pScript++ * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12;
            break;
        case 0x56:
            pActor->moveDistance += *pScript++;
            break;
        case 0x57:
            i = (u8)BattleResolveTargetSlot(pActor, arg, &param);
            pActor->moveDistance += BattleGetActorRadius(i);
            break;
        case 0x58:
            pActor->followTargetId = arg;
            pActor->followJointIndex = 0;
            pActor->targetOffsetX = 0;
            pActor->targetOffsetY = 0;
            pActor->targetOffsetZ = 0;
            if (arg != 0) {
                BattleUpdateActorFollowTarget(pActor);
            }
            break;
        case 0x59:
            pActor->followTargetId = 0;
            pActor->targetX = g_BattleStageData->points[arg].second.x;
            pActor->targetY = g_BattleStageData->points[arg].second.y;
            pActor->targetZ = g_BattleStageData->points[arg].second.z;
            break;
        case 0x5A:
            pActor->followTargetId = 0;
            pActor->targetX = g_BattleStageData->points[arg].first.x;
            pActor->targetY = g_BattleStageData->points[arg].first.y;
            pActor->targetZ = g_BattleStageData->points[arg].first.z;
            break;
        case 0x5B:
            param = pActor->commandCount;
            if (arg != 1 || param < 2) {
                pActor->commandCount = arg;
                if (arg == 2) {
                runQueuedCommands:
                    pActor->commandCount = 0;
                    if (param >= 2) {
                        for (i = 1; i < param; i++) {
                            BattleStartOrQueueActorAction(pActor, g_BattleActors[pActor->commands[i + 1]], pPool,
                                                          pActor->commandArgs[i + 1]);
                        }
                        return;
                    }
                }
            }
            break;
        case 0x5C:
            param = *pScript++;
            if (pActor->targetX == pActor->pSprites->pos[0] && pActor->targetY == pActor->pSprites->pos[1] &&
                pActor->targetZ == pActor->pSprites->pos[2]) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x5D:
            param = *pScript++;
            pActor->pSprites[param].scale.pad = arg;
            break;
        case 0x5E:
            param = *pScript++;
            pActor->scale = param;
            break;
        case 0x5F:
            param = *pScript++;
            pActor->flags4A = param;
            break;
        case 0x60:
            low = g_BattleSlotRecords[pActor->actorSlot][0];
            pActor->targetX = (g_BattleStageData->areas[low].x0 + g_BattleStageData->areas[low].x1) >> 1;
            pActor->targetY = 0;
            pActor->targetZ = (g_BattleStageData->areas[low].z0 + g_BattleStageData->areas[low].z1) >> 1;
            break;
        case 0x61:
            param = *pScript++;
            if (BattleIsEnemyGearInSlotArea(pActor->actorSlot) != 0) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x62:
            BattleSetPartTransform(pActor, &pActor->pSprites[*pScript++], arg, *pScript++, *pScript++, *pScript++);
            break;
        case 0x63:
            param = *pScript++;
            pActor->frame = 0;
            pActor->frameCount = -1;
            pActor->commandIndex = 0;
            pActor->numCommands = arg;
            pActor->pScriptCursor = (mem_addr)pScript;
            pScript = (s16 *)((s32)pStart + param);
            break;
        case 0x64:
            pActor->swingOffsetY = *pScript++;
            break;
        case 0x65:
        case 0x66: {
            s16 x;
            s16 y;
            s16 z;
            s16 dx;
            s16 dz;
            s16 kind;
            s16 pointY;

            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            low2 = (u8)param;
            high2 = param >> 8;
            if (opcode == 0x65) {
                x = g_BattleCameraLookAt.vx;
                y = g_BattleCameraLookAt.vy;
                z = g_BattleCameraLookAt.vz;
            } else {
                x = g_BattleCameraEye.vx;
                y = g_BattleCameraEye.vy;
                z = g_BattleCameraEye.vz;
            }
            dx = (u8)BattleResolveTargetSlot(pActor, high, &pointY);
            pointY = *pScript++;
            kind = 2;
            if (high == 0xF6) {
                dx = pActor->targetX;
                pointY += pActor->targetY;
                dz = pActor->targetZ;
            } else if (high == 0xF5) {
                dx = g_BattleStageData->points[low2].first.x;
                pointY += g_BattleStageData->points[low2].first.y;
                dz = g_BattleStageData->points[low2].first.z;
            } else if (high == 0xF4) {
                dx = g_BattleStageData->points[low2].second.x;
                pointY += g_BattleStageData->points[low2].second.y;
                dz = g_BattleStageData->points[low2].second.z;
            } else if (g_BattleActors[dx] != NULL) {
                pointY = BattleGetActorHeight(dx) * pointY / 4096;
                kind = 0;
                dz = -1;
                if (high == 0xF9) {
                    for (dz = 0; dz < 13; dz++) {
                        if ((g_BattleCommandActorMask >> dz) & 1) {
                            break;
                        }
                    }
                }
            } else {
                pointY = pointY / 64;
                kind = 0;
                dz = -1;
            }
            BattleSetCameraTween(pPool, opcode - 0x5E, arg + kind, low, x, y, z, dx, pointY, dz, high2);
            break;
        }
        case 0x67: {
            s16 delta;
            s16 base;
            s16 start;
            s16 end;

            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            low2 = (u8)param;
            high2 = param >> 8;
            delta = *pScript++;
            param = *pScript++;
            if (arg & 0x20) {
                base = 0;
            } else {
                base = pActor->pSprites->rot[1];
            }
            arg &= 0x1F;
            if (high == 0) {
                start = g_BattleCameraTweenYaw & 0xFFF;
            } else if (high == 1) {
                start = g_BattleCameraTweenLookAtYaw & 0xFFF;
            } else if (high == 2) {
                start = g_BattleCameraTweenPitch & 0xFFF;
            } else {
                if (high == 3) {
                    start = g_BattleCameraTweenDistance;
                } else if (high == 4) {
                    start = g_BattleCameraTweenLookAtDistance;
                } else if (high == 5) {
                    start = g_BattleCameraTweenLookAtHeight;
                } else if (high == 6) {
                    start = g_BattleCameraTweenHeight;
                }
                delta = delta * g_BattleStageData->distanceScale >> 12;
                param = param * g_BattleStageData->distanceScale >> 12;
            }
            if (low2 & 0x20) {
                end = start;
                start = end + delta;
            } else {
                if (high < 2) {
                    start = (delta + base) & 0xFFF;
                } else if (high < 3) {
                    start = delta & 0xFFF;
                } else {
                    start = delta;
                }
                end = start;
            }
            if (low2 & 0x40) {
                end += param;
            } else if (high < 3) {
                s16 origin;
                s16 turn;

                if (high < 2) {
                    origin = (delta + base) & 0xFFF;
                } else {
                    origin = delta & 0xFFF;
                }
                turn = (param - delta) & 0xFFF;
                end = turn;
                if (turn >= 0x800) {
                    end = turn | 0xF000;
                }
                end += origin;
            } else {
                end = param;
            }
            BattleSetCameraTween(pPool, high, arg + 2, low, start, 0, 0, end, 0, 0, high2);
            break;
        }
        case 0x68: {
            s32 dx = g_BattleCameraLookAt.vx - g_BattleCameraEye.vx;
            s32 dz = g_BattleCameraLookAt.vz - g_BattleCameraEye.vz;

            BattleReleaseCameraTweens(pPool);
            BattleHoldCamera();
            g_BattleCameraTweensActive = 1;
            g_BattleCameraTweenTag = 0xFF;
            g_BattleCameraTweenLookAtYaw = g_BattleCameraTweenYaw = ratan2(dx, dz) & 0xFFF;
            g_BattleCameraTweenPitch = 0;
            g_BattleCameraTweenDistance = 0;
            g_BattleCameraTweenHeight = 0;
            g_BattleCameraTweenSnap = 0;
            g_BattleCameraTweenLookAtHeight = 0;
            g_BattleCameraTweenLookAtDistance = 0;
            break;
        }
        case 0x69:
            if (g_BattleCameraTweenTag != 0xFF) {
                if (g_BattleCameraTweenStatus & 1) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    g_BattleCameraTweenTag = 0xFF;
                }
            } else {
                g_BattleCameraTweenTag = arg;
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x6A:
            g_BattleCameraTweenSnap = 1;
            break;
        case 0x6B:
            param = *pScript++;
            pActor->pSprites[param].rotDirection = arg;
            break;
        case 0x6C:
            if (ArchiveDataSync() != 0) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x6D:
            pActor->isBusy = arg & 1;
            break;
        case 0x6E: {
            u8 slot;

            slot = BattleResolveTargetSlot(pActor, arg, &param);
            param = *pScript++;
            if (g_BattleActors[slot] != NULL && g_BattleActors[slot]->isBusy == (param & 1)) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        }
        case 0x6F:
            if (arg != 0) {
                pActor->savedActorMask = g_BattleCommandActorMask;
            } else {
                pActor->savedActorMask = -1;
            }
            break;
        case 0x70:
            param = *pScript++;
            if (pActor->savedActorMask == g_BattleCommandActorMask) {
                pScript = (s16 *)((s32)pStart + param);
                isRunning = FALSE;
            }
            break;
        case 0x71:
            param = *pScript++;
            if (arg == 0) {
                g_BattleQueuedStageFileIndex = param;
            }
            break;
        case 0x72:
            if (g_BattleStageLoadQueued == 0) {
                pScript = pStart;
            }
            isRunning = FALSE;
            break;
        case 0x73:
            isRunning = FALSE;
            BattleRequestStageLoad(g_BattleQueuedStageFileIndex);
            break;
        case 0x74:
            BattleTickCountersAndFreeExtraActor();
            return;
        case 0x75:
            param = *pScript++;
            if ((ratan2(pActor->pSprites->pos[0] - pActor->targetX, pActor->pSprites->pos[2] - pActor->targetZ) & 0xFFF) ==
                (pActor->pSprites->rot[1] & 0xFFF)) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        default:
            pScript--;
            isRunning = FALSE;
            break;
        }
    }
    pActor->pScript = (s32)pScript;
    if (tickState != 0) {
        BattleRequestGearCommandRow();
    }
}
void BattleQueueSpriteRotationTween(u8 *pPool, BattleSprite *pSprite, s32 duration, s32 x, s32 y, s32 z) {
    BattleBlock *pBlock;

    if (duration < 2) {
        pSprite->rot[0] = x;
        pSprite->rot[1] = y;
        pSprite->rot[2] = z;
        pSprite->doRotate = 1;
    } else if (pSprite->rot[0] != x || pSprite->rot[1] != y ||
               pSprite->rot[2] != z) {
        if (pSprite->pRotTween == NULL) {
            pBlock = BattleAllocBlock(pPool);
        } else {
            pBlock = pSprite->pRotTween;
        }
        if (pBlock != NULL) {
            pBlock->inUse = 1;
            pBlock->opcode = 3;
            pBlock->flags = 0;
            pBlock->tag = 0xFE;
            pBlock->startX = pSprite->rot[0];
            pBlock->startY = pSprite->rot[1];
            pBlock->startZ = pSprite->rot[2];
            x = (x - pSprite->rot[0]) & 0xFFF;
            if (x >= 0x800) {
                x -= 0x1000;
            }
            pBlock->targetX = x;
            y = (y - pSprite->rot[1]) & 0xFFF;
            if (y >= 0x800) {
                y -= 0x1000;
            }
            pBlock->targetY = y;
            z = (z - pSprite->rot[2]) & 0xFFF;
            if (z >= 0x800) {
                z -= 0x1000;
            }
            pBlock->targetZ = z;
            pBlock->curFrame = 0;
            pBlock->endFrame = duration;
            pSprite->pRotTween = pBlock;
        }
    }
}
void BattleQueueSpriteHomingTween(u8 *pPool, BattleSprite *pSprite, s32 mode, s32 turnRate, s32 turnGain,
                                     s32 duration, s32 targetX, s32 targetY, s32 targetZ) {
    BattleBlock *pBlock;
    s32 dx;
    s32 dy;
    s32 dz;

    if (pSprite->pRotTween == NULL) {
        pBlock = BattleAllocBlock(pPool);
    } else {
        pBlock = pSprite->pRotTween;
    }
    if (pBlock != NULL) {
        pBlock->inUse = 1;
        pBlock->opcode = mode + 7;
        pBlock->flags = 0;
        pBlock->tag = 0xFE;
        dx = targetX - pSprite->pos[0];
        dy = targetY - pSprite->pos[1];
        dz = targetZ - pSprite->pos[2];
        pBlock->startX = SquareRoot0(dx * dx + dy * dy + dz * dz) + 1;
        pBlock->startY = turnRate;
        pBlock->startZ = turnGain;
        pBlock->targetX = targetX;
        pBlock->targetY = targetY;
        pBlock->targetZ = targetZ;
        pBlock->curFrame = 0;
        pBlock->endFrame = duration;
        pSprite->pRotTween = pBlock;
    }
}
void BattleSetupActorStepScript(BattleActor *pActor, BattleAnimation *pCommand, s32 useStepCount) {
    if (pCommand->numCommands != 0) {
        pActor->frame = 0;
        if (useStepCount != 0) {
            pActor->frameCount = pCommand->frameCount;
        } else {
            pActor->frameCount = -1;
        }
        pActor->commandIndex = 0;
        pActor->numCommands = pCommand->numCommands;
        pActor->pScriptCursor = (mem_addr)pCommand + pCommand->dataOffset;
        pActor->pScriptStart = pActor->pScriptCursor;
    } else {
        pActor->frame = -1;
    }
}
s32 BattleGetSoundBankId(BattleActor *pActor, s32 bank) {
    Temp8 *pBank;

    if (bank == 0) {
        return g_BattleSoundBankMain->angle << 16;
    }
    if (bank == 1) {
        pBank = ((Temp8 *)pActor->pSoundBank1)->pStartPixels;
        return pBank->angle << 16;
    }
    if (bank == 2) {
        pBank = ((Temp8 *)pActor->pSoundBank2)->pStartPixels;
        return pBank->angle << 16;
    }
    if (bank == 3) {
        return g_BattleSoundBankSecondary->angle << 16;
    }
}
// The commands of an actor's step script, the list BattleSetupActorStepScript installs and
// BattleRunActorStepScript runs. Every one opens with the step it belongs to and its opcode; the opcode
// decides the length.
typedef struct {
    /* 0x0 */ s16 frame; // run when BattleActor.frame reaches it
    /* 0x2 */ u8 opcode;
    /* 0x3 */ u8 index;
    /* 0x4 */ u8 enable; // most opcodes release or switch off entry `index` when this is 0
    /* 0x5 */ u8 unk5;
} BattleStepHeader; // Size: 0x6

// Opcode 1: start one of the actor's sprite animations at a point of its model.
typedef struct {
    /* 0x00 */ s16 frame;
    /* 0x02 */ u8 opcode;
    /* 0x03 */ u8 animIndex;
    /* 0x04 */ u8 targetFlags; // the BattleIsActorResultAllowed bits; 0x80 places it on the first actor in the mask
    /* 0x05 */ u8 partIndex;
    /* 0x06 */ u16 offsetX;
    /* 0x08 */ u16 offsetY;
    /* 0x0A */ u16 offsetZ;
    /* 0x0C */ u8 groundMode; // low 7 bits: 1 = the actor's ground height, 2 = the stage's point
    /* 0x0D */ u8 isDirectionAbsolute;
    /* 0x0E */ s16 direction;
    /* 0x10 */ s16 scale;
    /* 0x12 */ u8 useSecondPackage;
    /* 0x13 */ u8 followPart; // non-zero: the sprite keeps following that part
} BattleStepAnimCommand; // Size: 0x14

// Opcode 2: set up one of the g_BattleLights lights.
typedef struct {
    /* 0x00 */ s16 frame;
    /* 0x02 */ u8 opcode;
    /* 0x03 */ u8 index;
    /* 0x04 */ u8 enable;
    /* 0x05 */ u8 isDetached;
    /* 0x06 */ u8 jointIndex;
    /* 0x07 */ u8 red;
    /* 0x08 */ u8 green;
    /* 0x09 */ u8 blue;
    /* 0x0A */ u16 x;
    /* 0x0C */ u16 y;
    /* 0x0E */ u16 z;
    /* 0x10 */ u16 strength;
} BattleStepLightCommand; // Size: 0x12

// Opcodes 3 and 4: start a sprite trail (BattleSetupSpriteTrail).
typedef struct {
    /* 0x00 */ s16 frame;
    /* 0x02 */ u8 opcode;
    /* 0x03 */ u8 index;
    /* 0x04 */ u8 enable;
    /* 0x05 */ u8 spriteIndex;
    /* 0x06 */ u8 count;
    /* 0x07 */ u8 lifetime;
    /* 0x08 */ u8 startColor[3];
    /* 0x0B */ u8 endColor[3];
    /* 0x0E */ s16 start[3];
    /* 0x14 */ s16 end[3];
    /* 0x1A */ u8 semiTrans;
    /* 0x1B */ u8 unk1B;
} BattleStepTrailCommand; // Size: 0x1C

// Opcode 5: play one or two sound effects.
typedef struct {
    /* 0x0 */ s16 frame;
    /* 0x2 */ u8 opcode;
    /* 0x3 */ u8 sound;
    /* 0x4 */ u8 targetFlags;
    /* 0x5 */ u8 bank;
    /* 0x6 */ u8 secondSound; // 0 = none
    /* 0x7 */ u8 stageMode;
} BattleStepSoundCommand; // Size: 0x8

// Opcode 8: queue an action on every actor the command hits, by the result it got.
typedef struct {
    /* 0x0 */ s16 frame;
    /* 0x2 */ u8 opcode;
    /* 0x3 */ u8 targetFlags;
    /* 0x4 */ u8 useActorTable;
    /* 0x5 */ u8 hitAction;
    /* 0x6 */ u8 alternateHitAction; // instead of hitAction for an actor with flags4A bit 2
    /* 0x7 */ u8 result5Action;
    /* 0x8 */ u8 result4Action;
    /* 0x9 */ u8 result2Action;
} BattleStepReactionCommand; // Size: 0xA

// Opcode 9: start a texture blend (BattleInitializeTextureAnimation).
typedef struct {
    /* 0x00 */ s16 frame;
    /* 0x02 */ u8 opcode;
    /* 0x03 */ u8 index;
    /* 0x04 */ u8 enable;
    /* 0x05 */ u8 sourceIndex; // 0xFF = none
    /* 0x06 */ u8 mode; // bit 7: add the actor's blend offset
    /* 0x07 */ u8 interpolation;
    /* 0x08 */ u16 x0;
    /* 0x0A */ u16 y0;
    /* 0x0C */ u16 x1;
    /* 0x0E */ u16 y1;
    /* 0x10 */ u16 color1;
    /* 0x12 */ u8 effects;
    /* 0x13 */ u8 width;
    /* 0x14 */ u8 height;
    /* 0x15 */ u8 unk15;
    /* 0x16 */ s16 angleStep;
    /* 0x18 */ s16 divisor;
    /* 0x1A */ s16 offset;
} BattleStepTextureCommand; // Size: 0x1C

typedef union {
    BattleStepHeader header;
    BattleStepAnimCommand anim;
    BattleStepLightCommand light;
    BattleStepTrailCommand trail;
    BattleStepSoundCommand sound;
    BattleStepReactionCommand reaction;
    BattleStepTextureCommand texture;
} BattleStepCommand;

typedef struct {
    /* 0x000 */ u8 fileCount;
    /* 0x001 */ u8 animIndexBase[0x16F]; // 1-based animation index of each of the slot's files
} BattleSlotFiles; // Size: 0x170

// One entry of the battle light table: misc21's BattleLight with the part it hangs off.
typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 y;
    /* 0x04 */ u16 z;
    /* 0x06 */ s16 strength;
    /* 0x08 */ u16 offsetX;
    /* 0x0A */ u16 offsetY;
    /* 0x0C */ u16 offsetZ;
    /* 0x0E */ u16 unk0E;
    /* 0x10 */ s16 actorSlot;
    /* 0x12 */ s16 jointIndex;
} BattleLight; // Size: 0x14

extern BattleSlotFiles g_BattleSlotFileCount[];
extern BattleLight g_BattleLights[];
extern u8 g_BattleTrailQuadPool[];
extern SpriteAnimPackage g_SpriteAnimPackageDirs5;
extern s32 BattleIsActorResultAllowed(s32 arg0, s32 arg1);
extern void BattleCreateModelPartTask(void *pAnimFile, s32 animIndex, void *pOffset, s16 direction, s16 scale,
                                      BattleStepAnimCommand *pInfo, BattleActor *pModel);
extern void BattleStopSpriteTrail(); // called without a prototype
extern s32 BattleSetupSpriteTrail(BattleTrail *pEntry, void *pPool, s16 spriteIndex, s32 project3D, s16 count,
                                    u16 divisor, u8 a, u8 b, u8 c, u8 d, u8 e, u8 f, s16 x0, s16 y0, s16 z0,
                                    s16 x1, s16 y1, s16 z1, u16 semiTrans);
extern void SoundPlaySoundEffectOnFreePair(s32 sound);
extern void SoundSetElementVolumeById(s32 sound, s32 volume);
extern void BattleQueueActorCommandPreservingSelection(u16 slot, u16 mask, s32 action);

void BattleRunActorStepScript(BattleActor *pActor, u8 *pPool, u8 *quadIndex) {
    BattleStepCommand *pCommand;
    SVECTOR vec;
    s32 mac[4];
    s32 projected[4];

    if (pActor->frame < 0) {
        return;
    }
    while (pActor->commandIndex < pActor->numCommands) {
        pCommand = (BattleStepCommand *)pActor->pScriptCursor;
        if (pActor->frame != pCommand->header.frame) {
            break;
        }
        switch (pCommand->header.opcode) {
        case 1: {
            s16 slotNumber = 0;
            MATRIX *pMatrix = (MATRIX *)PSX_SCRATCH;
            BattleStepAnimCommand *pAnim = &pCommand->anim;
            s16 animIndex;
            s32 direction;
            s16 scale;
            BattleActor *pTarget;
            BattleSprite *pSprites;
            SpriteAnimPackage *pPackage;

            if (pAnim->targetFlags & 0x80) {
                s16 base = g_BattleSlotFileCount[pActor->actorSlot].animIndexBase[pAnim->animIndex] - 1;

                animIndex = pAnim->animIndex + base;
            } else {
                animIndex = pAnim->animIndex;
            }
            if ((pAnim->groundMode & 0x80) || (pAnim->targetFlags & 0x80)) {
                pTarget = g_BattleActors[BattleFindFirstActorInMask()];
                if (pTarget == NULL) {
                    slotNumber = BattleFindFirstActorInMask() + 1;
                    pTarget = pActor;
                }
            } else {
                pTarget = pActor;
            }
            if (animIndex >= 0) {
                if (pAnim->partIndex != 0) {
                    pSprites = pTarget->pSprites;
                    CompMatrix(&pSprites->localTransform,
                               &((BattleSprite *)(pAnim->partIndex * sizeof(BattleSprite) + (s32)pSprites))
                                    ->globalTransform,
                               pMatrix);
                } else {
                    *pMatrix = pTarget->pSprites->localTransform;
                }
                if (slotNumber != 0) {
                    pMatrix->t[0] = g_BattleSlotPositions[slotNumber - 1].x;
                    pMatrix->t[1] = g_BattleSlotPositions[slotNumber - 1].y;
                    pMatrix->t[2] = g_BattleSlotPositions[slotNumber - 1].z;
                }
                SetRotMatrix(pMatrix);
                SetTransMatrix(pMatrix);
                vec.vx = pAnim->offsetX;
                vec.vy = pAnim->offsetY;
                vec.vz = pAnim->offsetZ;
                gte_ldv0(&vec);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(mac);
                vec.vx = mac[0];
                vec.vz = mac[2];
                if ((pAnim->groundMode & 0x7F) == 1) {
                    vec.vy = pActor->groundY;
                } else if ((pAnim->groundMode & 0x7F) == 2) {
                    vec.vx = g_BattleStageData->points[8].first.x;
                    vec.vy = g_BattleStageData->points[8].first.y;
                    vec.vz = g_BattleStageData->points[8].first.z;
                    BattleProjectPointOntoIndexedTriangle(&vec, BattleFindTriangleContainingPoint(&vec), projected);
                } else {
                    vec.vy = mac[1];
                }
                if (pAnim->isDirectionAbsolute != 0) {
                    direction = pAnim->direction;
                } else {
                    s32 offset = pAnim->direction + 0x400;

                    direction = pActor->pSprites->rot[1] + offset;
                }
                scale = (pAnim->scale * pActor->scale) >> 8;
                pPackage = &g_SpriteAnimPackageDirs5;
                if (pAnim->useSecondPackage != 0) {
                    pPackage = &g_SpriteAnimPackageDirs6;
                }
                if (BattleIsActorResultAllowed(BattleFindFirstActorInMask(), pAnim->targetFlags) != 0) {
                    BattleCreateModelPartTask(pPackage, animIndex, &vec, direction, scale, pAnim, pActor);
                }
            }
            pActor->pScriptCursor += sizeof(BattleStepAnimCommand);
            break;
        }
        case 2:
            if (pCommand->header.enable != 0) {
                u32 index = pCommand->light.index;

                if (index < 2) {
                    BattleStepLightCommand *pLight = &pCommand->light;

                    if (pCommand->light.isDetached != 0) {
                        g_BattleLights[index].actorSlot = -1;
                    } else {
                        g_BattleLights[index].actorSlot = pActor->actorSlot;
                    }
                    g_BattleLights[pLight->index].jointIndex = pLight->jointIndex;
                    g_BattleColorMatrix->m[0][pLight->index + 1] = pLight->red * 16;
                    g_BattleColorMatrix->m[1][pLight->index + 1] = pLight->green * 16;
                    g_BattleColorMatrix->m[2][pLight->index + 1] = pLight->blue * 16;
                    g_BattleLights[pLight->index].offsetX = pLight->x;
                    g_BattleLights[pLight->index].offsetY = pLight->y;
                    g_BattleLights[pLight->index].offsetZ = pLight->z;
                    g_BattleLights[pLight->index].strength = pLight->strength;
                }
                pActor->pScriptCursor += sizeof(BattleStepLightCommand);
            } else {
                g_BattleLights[pCommand->header.index].strength = 0;
                pActor->pScriptCursor += sizeof(BattleStepHeader);
            }
            break;
        case 3:
        case 4: {
            BattleStopSpriteTrail(&((BattleTrail *)pActor->pTrails)[pCommand->trail.index], quadIndex);
            if (pCommand->trail.enable != 0) {
                if (pCommand->trail.index < pActor->numTrails) {
                    BattleSetupSpriteTrail(&((BattleTrail *)pActor->pTrails)[pCommand->trail.index],
                                             g_BattleTrailQuadPool, pCommand->trail.spriteIndex, pCommand->trail.opcode - 3,
                                             pCommand->trail.count, pCommand->trail.lifetime, pCommand->trail.startColor[0],
                                             pCommand->trail.startColor[1], pCommand->trail.startColor[2], pCommand->trail.endColor[0],
                                             pCommand->trail.endColor[1], pCommand->trail.endColor[2], pCommand->trail.start[0],
                                             pCommand->trail.start[1], pCommand->trail.start[2], pCommand->trail.end[0], pCommand->trail.end[1],
                                             pCommand->trail.end[2], pCommand->trail.semiTrans);
                }
                pActor->pScriptCursor += sizeof(BattleStepTrailCommand);
            } else {
                pActor->pScriptCursor += sizeof(BattleStepHeader);
            }
            break;
        }
        case 5: {
            BattleStepSoundCommand *pSound = &pCommand->sound;
            s32 bankId;
            s32 soundOffset;
            s16 volume;

            if (BattleIsActorResultAllowed(BattleFindFirstActorInMask(), pSound->targetFlags) != 0) {
                soundOffset = 0;
                if (pSound->stageMode == 1 && g_BattleStageData->soundMode != 0) {
                    SoundPlaySoundEffectOnFreePair(
                        (((Temp8 *)((Temp8 *)pActor->pSoundBank1)->pStartPixels)->angle << 16) |
                        (g_BattleStageData->soundMode + 10));
                }
                bankId = BattleGetSoundBankId(pActor, pSound->bank);
                if (g_BattleStageData->soundMode == 3 && pSound->stageMode == 2) {
                    soundOffset = 8;
                }
                SoundPlaySoundEffectOnFreePair(bankId + pSound->sound + soundOffset);
                if (pSound->secondSound != 0) {
                    SoundPlaySoundEffectOnFreePair(bankId + pSound->secondSound + soundOffset);
                }
                volume = pActor->depthShade;
                if (g_BattleStageData->soundMode == 3 && pSound->stageMode != 2) {
                    volume = volume * 60 / 107;
                }
                SoundSetElementVolumeById(bankId + pSound->sound + soundOffset, volume);
                if (pSound->secondSound != 0) {
                    SoundSetElementVolumeById(bankId + pSound->secondSound + soundOffset, volume);
                }
            }
            pActor->pScriptCursor += sizeof(BattleStepSoundCommand);
            break;
        }
        case 6:
            BattleShowCommandResultsIfStateExists();
            pActor->pScriptCursor += 4;
            break;
        case 7:
            pActor->pSprites[pCommand->header.enable].isVisible = pCommand->header.unk5 & 1;
            pActor->pScriptCursor += sizeof(BattleStepHeader);
            break;
        case 8: {
            BattleStepReactionCommand *pReaction = &pCommand->reaction;
            s32 i;
            s32 action;
            s32 useActorTable;
            s16 savedSlot = g_BattleCurrentActorSlot;
            u16 savedMask = g_BattleCommandActorMask;

            for (i = 0; i < 13; i++) {
                if ((pActor->modelBitMask >> i) & 1) {
                    action = -1;
                    useActorTable = pReaction->useActorTable;
                    if (g_BattleActors[i] != NULL && (g_BattleActors[i]->flags4A & 2)) {
                        useActorTable = 0;
                    }
                    switch (g_BattleActorCommandIds[g_BattleCommandRowIndex - 1].slotResults[i]) {
                    case 0:
                    case 1:
                        if (g_BattleActors[i] != NULL && (g_BattleActors[i]->flags4A & 2)) {
                            action = pReaction->alternateHitAction;
                        } else {
                            action = pReaction->hitAction;
                        }
                        break;
                    case 5:
                        action = pReaction->result5Action;
                        break;
                    case 4:
                        action = pReaction->result4Action;
                        break;
                    case 2:
                    case 3:
                        action = pReaction->result2Action;
                        break;
                    }
                    if (BattleIsActorResultAllowed(i, pReaction->targetFlags) == 0) {
                        action = -1;
                    }
                    if (g_BattleActors[i] != NULL && action > 0) {
                        if (useActorTable != 0) {
                            BattleSetCurrentActorAndQueueCommand((u8 *)pActor, i, 1 << savedSlot, (void *)action);
                        } else {
                            BattleQueueActorCommandPreservingSelection(i, 1 << savedSlot, action);
                        }
                    }
                }
            }
            g_BattleCurrentActorSlot = savedSlot;
            g_BattleCommandActorMask = savedMask;
            pActor->pScriptCursor += sizeof(BattleStepReactionCommand);
            break;
        }
        case 9: {
            Temp8 *pSource;
            MATRIX *pRows;
            s16 (*pInterpolate)(s16, s16, s16);
            s16 x0;
            s16 y0;
            s16 x1;
            s16 y1;
            s16 color1;

            if (pCommand->texture.enable != 0) {
                if (pCommand->texture.index < pActor->numTextures) {
                    if (pCommand->texture.sourceIndex != 0xFF && pCommand->texture.sourceIndex < pActor->numTextures) {
                        pSource = &pActor->pTextures[pCommand->texture.sourceIndex];
                    } else {
                        pSource = NULL;
                    }
                    pRows = NULL;
                    if ((pCommand->texture.mode & 0x7F) >= 4) {
                        pRows = g_BattleColorMatrix;
                    }
                    pInterpolate = BattleGetAngleOffsetFunction(pCommand->texture.interpolation);
                    x0 = pCommand->texture.x0;
                    y0 = pCommand->texture.y0;
                    x1 = pCommand->texture.x1;
                    y1 = pCommand->texture.y1;
                    color1 = pCommand->texture.color1;
                    if (pCommand->texture.mode & 0x80) {
                        if (pActor->textureOffsetX < 0) {
                            break;
                        }
                        x0 += pActor->blendOffsetX;
                        y0 += pActor->blendOffsetY;
                        if ((pCommand->texture.effects >> 4) == 1) {
                            x1 += pActor->blendOffsetX;
                            y1 += pActor->blendOffsetY;
                        }
                    }
                    BattleInitializeTextureAnimation(&pActor->pTextures[pCommand->texture.index], pSource, pCommand->texture.mode & 0x7F,
                                  pCommand->texture.effects | 0x700, pRows, x0, y0, 0, x1, y1, color1, x0, y0,
                                  pCommand->texture.width, pCommand->texture.height, pCommand->texture.angleStep, pCommand->texture.divisor,
                                  pCommand->texture.offset, pInterpolate);
                }
                pActor->pScriptCursor += sizeof(BattleStepTextureCommand);
            } else {
                BattleFreeTextureAnimation(&pActor->pTextures[pCommand->texture.index]);
                pActor->pScriptCursor += sizeof(BattleStepHeader);
            }
            break;
        }
        }
        pActor->commandIndex++;
    }
    pActor->frame++;
    if (pActor->frameCount >= 0 && pActor->frame >= pActor->frameCount) {
        pActor->frame = 0;
        pActor->commandIndex = 0;
        pActor->pScriptCursor = pActor->pScriptStart;
    }
}
void BattleStopActorStepScript(BattleActor *pActor) {
    pActor->frame = -1;
}
s32 BattleGetActorTargetDistance(BattleActor *pActor) {
    s32 dx;
    s32 dy;
    s32 dz;

    dx = pActor->targetX - pActor->pSprites->pos[0];
    dy = pActor->targetY - pActor->pSprites->pos[1];
    dz = pActor->targetZ - pActor->pSprites->pos[2];
    return SquareRoot0(dx * dx + dy * dy + dz * dz);
}
void BattleUpdateActorFollowTarget(BattleActor *pActor) {
    BattleActor *pTarget;
    BattleSprite *pSprites;
    MATRIX *pMatrix;
    s32 position[4];
    s32 slot;
    s32 jointIndex;
    BattleBlock *pBlock;

    slot = 0;
    if (pActor->followTargetId == 0xFF) {
        for (slot = 0; slot < 13; slot++) {
            if ((pActor->modelBitMask >> slot) & 1) {
                break;
            }
        }
    }
    if (pActor->followTargetId == 0xFE) {
        slot = g_BattleCurrentActorSlot;
    }
    if (pActor->followTargetId == 0xFD) {
        slot = pActor->actorSlot;
    }
    if (pActor->followTargetId == 0xFC) {
        slot = pActor->linkedActorSlot;
    }
    if (pActor->followTargetId == 0xFA) {
        slot = 0x1F;
    }
    if (pActor->followTargetId > 0 && pActor->followTargetId < 0x80) {
        slot = pActor->followTargetId - 1;
    }
    pTarget = g_BattleActors[slot];
    if (pTarget != NULL && slot != pActor->actorSlot) {
        jointIndex = pActor->followJointIndex;
        pMatrix = (MATRIX *)PSX_SCRATCH;
        if (jointIndex != 0) {
            pSprites = pTarget->pSprites;
            CompMatrix(&pSprites->localTransform, &((BattleSprite *)(jointIndex * sizeof(BattleSprite) + (s32)pSprites))->globalTransform, pMatrix);
        } else {
            pMatrix = &pTarget->pSprites->localTransform;
        }
        SetRotMatrix(pMatrix);
        SetTransMatrix(pMatrix);
        gte_ldv0((SVECTOR *)&pActor->targetOffsetX);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(position);
        pActor->targetX = position[0];
        pActor->targetY = position[1];
        pActor->targetZ = position[2];
        pBlock = pActor->pSprites->pRotTween;
        if (pBlock != NULL) {
            if (pBlock->opcode == 7 || pBlock->opcode == 8) {
                pBlock->targetX = position[0];
                pBlock->targetY = position[1];
                pBlock->targetZ = position[2];
            }
        }
    } else {
        pActor->targetX = g_BattleSlotPositions[slot].x;
        pActor->targetY = g_BattleSlotPositions[slot].y;
        pActor->targetZ = g_BattleSlotPositions[slot].z;
    }
}
void BattleTransferPartSubtree(void *pPool, s32 index, BattleSprite *pSprites, BattleSprite *pOther) {
    BattleSprite* pChild;
    s32 numChildren;
    s32 i;

    pChild = pSprites;
    numChildren = pSprites->count;
    pSprites[index].isVisible = 0;
    pOther[index].isVisible = 1;
    BattleFreeBlock(pPool, pSprites[index].pRotTween);
    pSprites[index].pRotTween = NULL;
    BattleFreeBlock(pPool, pSprites[index].pPosTween);
    pSprites[index].pPosTween = NULL;
    BattleFreeBlock(pPool, pSprites[index].pScaleTween);
    pSprites[index].pScaleTween = NULL;
    for (i = 1; i < numChildren; i++) {
        pChild++;
        if (pChild->pParent == &pSprites[index]) {
            BattleTransferPartSubtree(pPool, pChild->count, pSprites, pOther);
        }
    }
}
void BattleReturnVisibleParts(BattleSprite *pParts, BattleSprite *pOther) {
    s32 count;
    s32 i;
    u8 *pVisible;
    u8 visible;

    count = pParts->count;
    i = 1;
    // retail's guard plus the bottom test: a single for loop compiles to a countdown (74.52%)
    if (i < count) {
        visible = TRUE;
        pVisible = &pParts->isVisible;
        do {
            pVisible += sizeof(BattleSprite);
            pOther++;
            if (*pVisible != 0) {
                *pVisible = 0;
                pOther->isVisible = visible;
            }
            i++;
        } while (i < count);
    }
}
