#include "common.h"
#include "system/archive.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/memory.h"
#include "battle/actor.h"
#include "battle/state.h"
#include "libgear/main.h"
#include "battle/menu.h"
#include "battle/model.h"
#include "battle/scene.h"
#include "system/animation.h"
#include "psyq/rand.h"

// BattleRunActorStepScript's opcodes (BattleStepHeader.opcode).
#define BATTLE_STEP_OP_SPRITE_ANIM 1
#define BATTLE_STEP_OP_LIGHT 2
#define BATTLE_STEP_OP_TRAIL_2D 3
#define BATTLE_STEP_OP_TRAIL_3D 4
#define BATTLE_STEP_OP_SOUND 5
#define BATTLE_STEP_OP_SHOW_RESULTS 6
#define BATTLE_STEP_OP_SPRITE_VISIBILITY 7
#define BATTLE_STEP_OP_REACTION 8
#define BATTLE_STEP_OP_TEXTURE 9

// BattleRunActorScript's opcodes: the low byte of a script word, whose high byte is the argument.
#define BATTLE_ANIM_OP_END 0x00
#define BATTLE_ANIM_OP_WAIT_FRAMES 0x01
#define BATTLE_ANIM_OP_WAIT_TASKS_OR_REQUEST_GEAR_ROW 0x02
#define BATTLE_ANIM_OP_WAIT_PENDING_COUNTDOWN 0x03
#define BATTLE_ANIM_OP_LOAD_ACTION_FILE 0x04
#define BATTLE_ANIM_OP_WAIT_ACTION_FILE 0x05
#define BATTLE_ANIM_OP_FREE_ACTOR_BUFFER 0x06
#define BATTLE_ANIM_OP_STOP_TRANSFER 0x07
#define BATTLE_ANIM_OP_RELEASE_SKELETON_OBJECTS 0x08
#define BATTLE_ANIM_OP_RELEASE_SKELETON_OBJECTS_BY_TYPE 0x09
#define BATTLE_ANIM_OP_RELEASE_JOINT_OBJECTS 0x0A
#define BATTLE_ANIM_OP_RESET_POSE 0x0B
#define BATTLE_ANIM_OP_CLEAR_OFFSETS 0x0C
#define BATTLE_ANIM_OP_RELEASE_JOINT_OBJECTS_1 0x0D
#define BATTLE_ANIM_OP_RELEASE_JOINT_OBJECTS_2 0x0E
#define BATTLE_ANIM_OP_RELEASE_CAMERA_TWEENS 0x0F
#define BATTLE_ANIM_OP_APPLY_KEYFRAME 0x10
#define BATTLE_ANIM_OP_PLAY_KEYFRAMES_KEEP_POSE 0x11
#define BATTLE_ANIM_OP_PLAY_KEYFRAMES 0x12
#define BATTLE_ANIM_OP_TWEEN_TO_POSE 0x13
#define BATTLE_ANIM_OP_START_ANIMATION_ON_SLOTS 0x14
#define BATTLE_ANIM_OP_SPAWN_ACTOR_FROM_JOINTS 0x15
#define BATTLE_ANIM_OP_REJOIN_PARENT 0x16
#define BATTLE_ANIM_OP_FREE_ACTOR 0x17
#define BATTLE_ANIM_OP_PLAY_STEP_SCRIPT 0x18
#define BATTLE_ANIM_OP_STOP_STEP_SCRIPT 0x19
#define BATTLE_ANIM_OP_MOVE_IMAGE 0x1A
#define BATTLE_ANIM_OP_START_TEXTURE_BLEND 0x1B
#define BATTLE_ANIM_OP_FREE_TEXTURE_BLEND 0x1C
#define BATTLE_ANIM_OP_QUEUE_JOINT_TRANSFORM 0x1D
#define BATTLE_ANIM_OP_SET_SCALED_MATRICES 0x1E
#define BATTLE_ANIM_OP_SWITCH_ACTOR 0x1F
#define BATTLE_ANIM_OP_WAIT_JOINTS 0x20
#define BATTLE_ANIM_OP_WAIT_TAG_JOINTS 0x21
#define BATTLE_ANIM_OP_WAIT_JOINT_LOOPS 0x22
#define BATTLE_ANIM_OP_SET_JOINT_VISIBILITY 0x23
#define BATTLE_ANIM_OP_SET_UPDATE 0x24
#define BATTLE_ANIM_OP_ATTACH_ACTORS 0x25
#define BATTLE_ANIM_OP_DETACH_ACTORS 0x26
#define BATTLE_ANIM_OP_COMPUTE_JOINT_MATRICES 0x27
#define BATTLE_ANIM_OP_WAIT_APPROACH_NEAR 0x28
#define BATTLE_ANIM_OP_WAIT_APPROACH_FAR 0x29
#define BATTLE_ANIM_OP_WAIT_NEAR_TARGET 0x2A
#define BATTLE_ANIM_OP_WAIT_LEAVE_TARGET 0x2B
#define BATTLE_ANIM_OP_WAIT_NEAR_POINT 0x2C
#define BATTLE_ANIM_OP_WAIT_LEAVE_POINT 0x2D
#define BATTLE_ANIM_OP_SET_ARRIVAL_SCRIPT 0x2E
#define BATTLE_ANIM_OP_WAIT_TASKS 0x2F
#define BATTLE_ANIM_OP_CLEAR_OPERAND 0x30
#define BATTLE_ANIM_OP_LOOP 0x31
#define BATTLE_ANIM_OP_JUMP 0x32
#define BATTLE_ANIM_OP_JUMP_IF_STAGE_INDEX 0x33
#define BATTLE_ANIM_OP_JUMP_IF_NOT_FROM_ARCHIVE 0x34
#define BATTLE_ANIM_OP_JUMP_RANDOM 0x35
#define BATTLE_ANIM_OP_SET_WAIT_SCRIPT 0x36
#define BATTLE_ANIM_OP_SET_GROUND_SCRIPT 0x37
#define BATTLE_ANIM_OP_TURN_JOINT_TO_TARGET 0x38
#define BATTLE_ANIM_OP_TURN_JOINT_TO_TARGET_MODE1 0x39
#define BATTLE_ANIM_OP_WAIT_COMMAND_TASKS 0x3A
#define BATTLE_ANIM_OP_JUMP_IF_DEAD 0x3B
#define BATTLE_ANIM_OP_FADE_OUT_SOUND 0x3C
#define BATTLE_ANIM_OP_RUN_QUEUED_IF_LISTED 0x3D
#define BATTLE_ANIM_OP_JUMP_IF_RESULTS 0x3E
#define BATTLE_ANIM_OP_SHOW_RESULTS 0x3F
#define BATTLE_ANIM_OP_SET_JOINT_ROTATION 0x40
#define BATTLE_ANIM_OP_ADD_JOINT_ROTATION 0x41
#define BATTLE_ANIM_OP_FACE_TARGET 0x42
#define BATTLE_ANIM_OP_FACE_TARGET_LEVEL 0x43
#define BATTLE_ANIM_OP_SET_ROT_OFFSET 0x44
#define BATTLE_ANIM_OP_ADD_ROT_OFFSET 0x45
#define BATTLE_ANIM_OP_SET_ROT_STEP 0x46
#define BATTLE_ANIM_OP_ADD_ROT_STEP 0x47
#define BATTLE_ANIM_OP_SET_SKIP_GROUND_SNAP 0x48
#define BATTLE_ANIM_OP_SET_POSITION 0x49
#define BATTLE_ANIM_OP_MOVE_TO 0x4A
#define BATTLE_ANIM_OP_SET_POS_OFFSET 0x4B
#define BATTLE_ANIM_OP_ADD_POS_OFFSET 0x4C
#define BATTLE_ANIM_OP_SET_POS_STEP 0x4D
#define BATTLE_ANIM_OP_ADD_POS_STEP 0x4E
#define BATTLE_ANIM_OP_SET_APPROACH_SPEED 0x4F
#define BATTLE_ANIM_OP_SET_TARGET_POINT 0x50
#define BATTLE_ANIM_OP_SET_TARGET_SLOT 0x51
#define BATTLE_ANIM_OP_FOLLOW_JOINT 0x52
#define BATTLE_ANIM_OP_SNAP_TARGET_TO_GROUND 0x53
#define BATTLE_ANIM_OP_SET_MOVE_DISTANCE 0x54
#define BATTLE_ANIM_OP_ADD_SCALED_MOVE_DISTANCE 0x55
#define BATTLE_ANIM_OP_ADD_MOVE_DISTANCE 0x56
#define BATTLE_ANIM_OP_ADD_RADIUS_TO_MOVE_DISTANCE 0x57
#define BATTLE_ANIM_OP_FOLLOW_ACTOR 0x58
#define BATTLE_ANIM_OP_TARGET_STAGE_CAMERA_EYE 0x59
#define BATTLE_ANIM_OP_TARGET_STAGE_CAMERA_TARGET 0x5A
#define BATTLE_ANIM_OP_SET_QUEUE_MODE 0x5B
#define BATTLE_ANIM_OP_JUMP_IF_AT_TARGET 0x5C
#define BATTLE_ANIM_OP_SET_JOINT_DRAW_MODE 0x5D
#define BATTLE_ANIM_OP_SET_SCALE 0x5E
#define BATTLE_ANIM_OP_SET_FLAGS4A 0x5F
#define BATTLE_ANIM_OP_TARGET_AREA_CENTER 0x60
#define BATTLE_ANIM_OP_JUMP_IF_ENEMY_GEAR_IN_AREA 0x61
#define BATTLE_ANIM_OP_SET_JOINT_TRANSFORM 0x62
#define BATTLE_ANIM_OP_CALL_STEP_SCRIPT 0x63
#define BATTLE_ANIM_OP_SET_SWING_OFFSET_Y 0x64
#define BATTLE_ANIM_OP_TWEEN_CAMERA_LOOK_AT 0x65
#define BATTLE_ANIM_OP_TWEEN_CAMERA_EYE 0x66
#define BATTLE_ANIM_OP_TWEEN_CAMERA_ORBIT 0x67
#define BATTLE_ANIM_OP_BEGIN_CAMERA_ORBIT 0x68
#define BATTLE_ANIM_OP_WAIT_CAMERA_TWEEN 0x69
#define BATTLE_ANIM_OP_SNAP_CAMERA_TWEEN 0x6A
#define BATTLE_ANIM_OP_SET_JOINT_ROTATION_ORDER 0x6B
#define BATTLE_ANIM_OP_WAIT_ARCHIVE 0x6C
#define BATTLE_ANIM_OP_SET_BUSY 0x6D
#define BATTLE_ANIM_OP_WAIT_ACTOR_BUSY 0x6E
#define BATTLE_ANIM_OP_SAVE_ACTOR_MASK 0x6F
#define BATTLE_ANIM_OP_JUMP_IF_SAME_ACTOR_MASK 0x70
#define BATTLE_ANIM_OP_QUEUE_STAGE_FILE 0x71
#define BATTLE_ANIM_OP_WAIT_STAGE_LOAD_QUEUED 0x72
#define BATTLE_ANIM_OP_REQUEST_STAGE_LOAD 0x73
#define BATTLE_ANIM_OP_FREE_EXTRA_ACTOR 0x74
#define BATTLE_ANIM_OP_JUMP_IF_FACING_TARGET 0x75

// The interpolation a texture animation step names; any other value is the sine one.
#define BATTLE_INTERPOLATION_RISE 1
#define BATTLE_INTERPOLATION_FALL 2
#define BATTLE_INTERPOLATION_FALL_CLAMPED 3
// The camera tween opcode's special origins; any other value selects an actor.
#define BATTLE_TWEEN_ORIGIN_STAGE_EYE 0xF4
#define BATTLE_TWEEN_ORIGIN_STAGE_TARGET 0xF5
#define BATTLE_TWEEN_ORIGIN_ACTOR_TARGET 0xF6
#define BATTLE_TWEEN_ORIGIN_COMMAND_ACTOR 0xF9
// The camera value an orbit tween starts from.
#define BATTLE_TWEEN_START_YAW 0
#define BATTLE_TWEEN_START_LOOK_AT_YAW 1
#define BATTLE_TWEEN_START_PITCH 2
#define BATTLE_TWEEN_START_DISTANCE 3
#define BATTLE_TWEEN_START_LOOK_AT_DISTANCE 4
#define BATTLE_TWEEN_START_LOOK_AT_HEIGHT 5
#define BATTLE_TWEEN_START_HEIGHT 6

extern BattleActor *g_BattleActors[];
extern u16 g_BattleCurrentActorSlot;
extern void BattleRunActorScript(BattleActor *pActor, BattleBlockPool *pPool, s32 result, s32 frames, s32 steps);
// Some declarations here name an object by this unit's own view type, where the definition has another.
extern void BattleRunActorStepScript(BattleActor *pActor, BattleBlockPool *pPool, u8 *quadIndex);
extern BattleBlock *BattleAllocJointObject(BattleBlockPool *pPool);
extern s32 BattleFreeJointObject(BattleBlockPool *pPool, BattleBlock *pBlock);



u8 BattleClampScaledByte(s16 factor, s16 value, s32 base) {
    s16 result;

    result = base + value * factor / 256;
    if (result >= 0x100) {
        result = 0xFF;
    }
    return result;
}
void BattleSetActorAnimationFrom(u8 *pSource, u16 slot, u16 mask, void *command) {
    BattleActor *pActor;

    pActor = g_BattleActors[slot];
    g_BattleCurrentActorSlot = slot;
    g_BattleCommandActorMask = mask;
    pActor->isCountdownPending = 0;
    if (g_BattleActors[slot] != 0) {
        if (!(slot == BattleFindFirstActorInMask())) {
            BattleStartOrQueueAnimation(g_BattleActors[slot], (BattleActor *)pSource, &g_BattleBlockPool, command);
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
void BattleAllocateTrails(BattleActor *pActor) {
    LibGearTrail *pTrails;
    s32 i;

    if (pActor->numTrails != 0) {
        pTrails = HeapAlloc(pActor->numTrails * sizeof(LibGearTrail), 0);
        for (i = 0; i < pActor->numTrails; i++) {
            pTrails[i].jointIndex = -1;
            pTrails[i].pQuad = 0;
        }
        pActor->pTrails = pTrails;
    }
}
void BattleSetActorDefaultAnimation(s32 slot, u16 animation) {
    BattleActor *pActor;

    pActor = g_BattleActors[slot];
    if (pActor != 0) {
        pActor->defaultAnimation = animation;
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
        code = g_BattleStateWork.commands[row].command;
        row++;
    } while (code == pending);
    if (code == 0xFF) {
        code = 0xFE;
    }
    return code;
}
s16 (*BattleGetInterpolationFunc(s32 interpolation))(s16 angle, s16 divisor, s16 base) {
    switch (interpolation) {
    case BATTLE_INTERPOLATION_RISE:
        return BattleInterpolateRise;
    case BATTLE_INTERPOLATION_FALL:
        return BattleInterpolateFall;
    case BATTLE_INTERPOLATION_FALL_CLAMPED:
        return BattleInterpolateFallClamped;
    }
    return BattleInterpolateSine;
}

// Resets an actor's script state and points it at its action tables.
// (lib_gear LibGearResetModelScriptState is the twin).
void BattleResetActorScriptState(BattleActor *pActor, BattleBlockPool *pPool, s32 actionTable, s32 actionTableLow) {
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

// Starts an animation of the source actor on pActor, or queues it while the actor's commandCount
// asks for that (LibGearStartOrQueueAnimation).
void BattleStartOrQueueAnimation(BattleActor *pActor, BattleActor *pSource, BattleBlockPool *pPool, s32 animId) {
    s32 *pGroupTable;
    u16 mask;

    if (pActor != 0) {
        if (pSource != 0) {
            if (pActor->commandCount != 0) {
                if (pActor->commandCount < LIBGEAR_MODEL_COMMAND_COUNT_MAX) {
                    pActor->commandCount = pActor->commandCount + 1;
                }
                pActor->queuedActorSlots[pActor->commandCount - 2] = pSource->actorSlot;
                pActor->queuedAnimIds[pActor->commandCount - 2] = animId;
            } else {
                if (animId < LIBGEAR_ANIM_ID_WAD_BASE) {
                    pActor->pScript = ((s32 *)(u32)pSource->pScriptTable)[animId];
                } else {
                    pGroupTable = ((ResolvedArchive *)pSource->pBuffer)->entries[0];
                    pActor->pScript = pGroupTable[animId - LIBGEAR_ANIM_WAD_INDEX_OFFSET];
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
s32 BattleStepActorAnimation(BattleActor *pActor, BattleBlockPool *pPool, s32 frames, u8 *quadIndex, s32 stepIncrement) {
    s32 result;
    s32 i;

    if (pActor->pMesh != 0) {
        result = 0;
        if (pActor->doUpdate != 0) {
            BattleSnapActorToGround(pActor);
            if (pActor->useScaledMatrices != 0) {
                BattleComputeScaledJointMatrices(pActor->pSprites, pActor->scale);
            } else {
                BattleComputeJointMatrices(pActor->pSprites, pActor->scale);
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
extern u8 g_BattleActorActionFileBases[];
extern void BattleSetJointTransform(BattleActor *pActor, BattleSprite *pSprite, char flags, s16 x, s16 y, s16 z);
extern void BattleReleaseSkeletonObjects(BattleBlockPool *pPool, BattleSprite *pSprites);
extern void BattleReleaseJointObjects(BattleBlockPool *pPool, BattleSprite *pSprites, s32 index, u32 flags);
extern void BattleReleaseSkeletonObjectsByType(BattleBlockPool *pPool, BattleSprite *pSprites, u8 tag);
extern void BattleQueueJointTransformCommand(BattleActor *pActor, BattleBlockPool *pPool, BattleSprite *pSprite, u8 flags,
                                             u8 command, u8 tag, u8 blockFlags, s16 x, s16 y, s16 z, s16 dx, s16 dy, s16 dz,
                                             s16 duration);
extern void BattleSetCameraTween(BattleBlockPool *pPool, s32 index, s32 opcode, s32 tag, s16 x, s16 y, s16 z, s16 dx, s16 dy,
                                      s16 dz, s16 duration);
extern void BattleSetJointVisibility(BattleActor *pActor, BattleSprite *pSprite, s32 flags);
extern int abs(int value);
extern LibGearTextureAnimation *BattleInitializeTextureAnimation(LibGearTextureAnimation *pImage, void *pTarget, u16 mode, u32 flags, s16 (*pRows)[3], s16 x0, s16 y0, s16 colour0, s16 x1, s16 y1, s16 colour1, s16 x, s16 y, u32 requestedWidth, u32 requestedHeight, s16 angleStep, s16 divisor, s16 offset, s16 (*pInterpolate)(u16 angle, s16 divisor, s16 offset));
void BattleUpdateActorFollowTarget(BattleActor *pActor);
void BattleSetJointRotation(BattleBlockPool *pPool, BattleSprite *pSprite, s32 duration, s32 x, s32 y, s32 z);
void BattleTurnJointToPoint(BattleBlockPool *pPool, BattleSprite *pSprite, s32 mode, s32 turnRate, s32 turnGain, s32 duration,
                                     s32 targetX, s32 targetY, s32 targetZ);
void BattlePlayAnimationScript(BattleActor *pActor, LibGearAnimation *pCommand, s32 useStepCount);
s32 BattleGetSoundBankId(BattleActor *pActor, s32 bank);
void BattleStopActorStepScript(BattleActor *pActor);
s32 BattleGetActorTargetDistance(BattleActor *pActor);
void BattleTransferJointSubtree(BattleBlockPool *pPool, s32 index, BattleSprite *pSprites, BattleSprite *pOther);
void BattleTransferJointRenderFlags(BattleSprite *pParts, BattleSprite *pOther);

// The actor script interpreter: runs pActor's bytecode until an opcode waits or ends it.
// low, high, low2, high2 and even opcode are shared by many cases on purpose: gcc's global
// allocator ranks them by reference count, and a separate local in any of the cases that use
// them (0x11, 0x12, 0x1B, 0x25, 0x29, 0x38, 0x39, 0x51, 0x60) changes every saved register.
void BattleRunActorScript(BattleActor *pActor, BattleBlockPool *pPool, s32 result, s32 frames, s32 steps) {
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
    LibGearAnimation *pEntry;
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
        case BATTLE_ANIM_OP_END:
            pScript = pStart;
            isRunning = FALSE;
            break;
        case BATTLE_ANIM_OP_WAIT_FRAMES:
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
        case BATTLE_ANIM_OP_WAIT_TASKS_OR_REQUEST_GEAR_ROW:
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
        case BATTLE_ANIM_OP_WAIT_PENDING_COUNTDOWN:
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
        case BATTLE_ANIM_OP_LOAD_ACTION_FILE:
            param = *pScript++;
            if (pActor->pBuffer == 0) {
                s32 archiveIndex;
                s32 archiveRemainder;
                s32 entryIndex;

                ArchiveGetArchiveOffsetIndices(&archiveIndex, &archiveRemainder);
                ArchiveSetIndex(ARCHIVE_DIR_BATTLE_ACTORS, 2);
                entryIndex = arg + g_BattleActorActionFileBases[param];
                pActor->pBuffer = (s32)HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 0);
                ArchiveReadFileToBuffer(entryIndex, (u8 *)pActor->pBuffer, 0, 0);
                ArchiveSetIndex(archiveIndex, archiveRemainder);
            }
            break;
        case BATTLE_ANIM_OP_WAIT_ACTION_FILE:
            if (pActor->isModelLoading == 0) {
                if (pActor->pBuffer != 0 && pActor->pActionTableHigh == 0) {
                    if (ArchiveDataSync() == 0) {
                        ResolvedArchive *pFile;
                        SVEC2 tex;
                        SVEC2 clut;

                        ResolveArchiveEntryPointers((void *)pActor->pBuffer);
                        pFile = ((ResolvedArchive *)pActor->pBuffer)->entries[1];
                        ResolveArchiveEntryPointers(pFile);
                        pActor->pSoundBank2 = pFile;
                        if (pFile->entries[5] != pFile->entries[4]) {
                            ModelLoadImageList(pFile->entries[4], 1, 0x380, 0x100, 1, 0, 0x1D0);
                        }
                        if (pActor->pSoundBank2->entries[2] !=
                                pActor->pSoundBank2->entries[1] &&
                            SoundFindSedsEntry(pActor->pSoundBank2->entries[1], 0) == NULL) {
                            SoundAddSedsEntry(pActor->pSoundBank2->entries[1]);
                            pActor->hasSedsEntry2 = 1;
                        } else {
                            pActor->hasSedsEntry2 = 0;
                        }
                        pFile = ((ResolvedArchive *)pActor->pBuffer)->entries[0];
                        ResolveArchiveEntryPointers(pFile);
                        pFile = pFile->entries[0];
                        ResolveArchiveEntryPointers(pFile);
                        pActor->pActionTableHigh = (s32)pFile;
                        DrawSync(0);
                        HeapInsertAlloc((void *)pActor->pBuffer,
                                        (s32)pActor->pSoundBank2->entries[2] - pActor->pBuffer);
                        if (pActor->pSoundBank2->entries[1] !=
                            pActor->pSoundBank2->entries[0]) {
                            tex.x = 0x380;
                            tex.y = 0x100;
                            clut.x = 0;
                            clut.y = 0x1D0;
                            SpriteSetupAnimPackage(g_SpriteAnimPackageDirs6,
                                                   pActor->pSoundBank2->entries[0], tex, clut, 0);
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
        case BATTLE_ANIM_OP_FREE_ACTOR_BUFFER:
            BattleFreeActorBuffer(pActor);
            break;
        case BATTLE_ANIM_OP_STOP_TRANSFER:
            ArchiveStopTransfer(0);
            break;
        case BATTLE_ANIM_OP_RELEASE_SKELETON_OBJECTS:
            BattleReleaseSkeletonObjects(pPool, pActor->pSprites);
            BattleStopActorStepScript(pActor);
            break;
        case BATTLE_ANIM_OP_RELEASE_SKELETON_OBJECTS_BY_TYPE:
            BattleReleaseSkeletonObjectsByType(pPool, pActor->pSprites, arg);
            break;
        case BATTLE_ANIM_OP_RELEASE_JOINT_OBJECTS:
            BattleReleaseJointObjects(pPool, pActor->pSprites, arg, BATTLE_JOINT_TWEEN_ROTATION | BATTLE_JOINT_TWEEN_POSITION | BATTLE_JOINT_TWEEN_SCALE);
            break;
        case BATTLE_ANIM_OP_RESET_POSE: {
            BattleSprite *pSprite = pActor->pSprites;
            s32 count;
            s32 n;

            BattleReleaseSkeletonObjects(pPool, pSprite);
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
        case BATTLE_ANIM_OP_CLEAR_OFFSETS:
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
        case BATTLE_ANIM_OP_RELEASE_JOINT_OBJECTS_1:
            BattleReleaseJointObjects(pPool, pActor->pSprites, arg, BATTLE_JOINT_TWEEN_ROTATION);
            break;
        case BATTLE_ANIM_OP_RELEASE_JOINT_OBJECTS_2:
            BattleReleaseJointObjects(pPool, pActor->pSprites, arg, BATTLE_JOINT_TWEEN_POSITION);
            break;
        case BATTLE_ANIM_OP_RELEASE_CAMERA_TWEENS:
            BattleFollowSlotsWithCamera();
            BattleReleaseCameraTweens(pPool);
            g_BattleCameraTweensActive = 0;
            break;
        case BATTLE_ANIM_OP_APPLY_KEYFRAME: {
            LibGearAnimation *pEntry = BattleGetActorActionEntry(pActor, arg, &i);

            BattleApplyKeyframeFrame(pActor->pSprites, pEntry);
            break;
        }
        case BATTLE_ANIM_OP_PLAY_KEYFRAMES_KEEP_POSE:
            pEntry = BattleGetActorActionEntry(pActor, arg, &i);
            param = *pScript++;
            if (i == 0) {
                u8 flags = param >> 8;

                low = (u8)param;
                BattleSetupKeyframeObjectsKeepPose(pPool, pActor->pSprites, pEntry, flags, low);
                result = -1;
                pActor->moveDistance = abs(pEntry->moveDistance * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12);
                BattlePlayAnimationScript(pActor, pEntry, flags);
            }
            break;
        case BATTLE_ANIM_OP_PLAY_KEYFRAMES:
            pEntry = BattleGetActorActionEntry(pActor, arg, &i);
            param = *pScript++;
            if (i == 0) {
                low = (u8)param;
                high = param >> 8;
                BattleSetupKeyframeObjects(pPool, pActor->pSprites, pEntry, high, low);
                result = -1;
                pActor->moveDistance = abs(pEntry->moveDistance * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12);
            }
            break;
        case BATTLE_ANIM_OP_TWEEN_TO_POSE:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            low2 = (u8)param;
            high2 = param >> 8;
            BattleSetupPoseTween(pPool, pActor->pSprites, BattleGetActorActionEntry(pActor, low, &i), high2, arg, low2, high);
            result = -1;
            BattleStopActorStepScript(pActor);
            break;
        case BATTLE_ANIM_OP_START_ANIMATION_ON_SLOTS: {
            u8 sourceId;

            param = *pScript++;
            sourceId = param;
            high = param >> 8;
            high2 = BattleResolveTargetSlot(pActor, sourceId, &param);
            BattleResolveTargetSlot(pActor, arg, &param);
            low2 = pActor->commandCount;
            if (arg == BATTLE_ACTOR_SELECT_SELF) {
                pActor->commandCount = 0;
            }
            for (i = 0; i < BATTLE_MASKED_ACTOR_COUNT; i++) {
                if ((param >> i) & 1) {
                    if (sourceId == BATTLE_ACTOR_SELECT_FIRST_TARGET) {
                        BattleStartOrQueueAnimation(g_BattleActors[i], g_BattleActors[i], pPool, high);
                    } else {
                        BattleStartOrQueueAnimation(g_BattleActors[i], g_BattleActors[high2], pPool, high);
                    }
                }
            }
            pActor->commandCount = low2;
            if (arg == BATTLE_ACTOR_SELECT_SELF) {
                return;
            }
            break;
        }
        case BATTLE_ANIM_OP_SPAWN_ACTOR_FROM_JOINTS: {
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
            BattleAllocateTrails(pNew);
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
            BattleTransferJointSubtree(pPool, param, pActor->pSprites, pNewSprites);
            if (arg != 0xFF) {
                BattleStartOrQueueAnimation(pNew, pNew, pPool, arg);
            }
            break;
        }
        case BATTLE_ANIM_OP_REJOIN_PARENT:
            BattleTransferJointRenderFlags(pActor->pSprites, g_BattleActors[pActor->linkedActorSlot]->pSprites);
            BattleFreeActor(pActor->actorSlot);
            if (arg != 0xFF) {
                BattleStartOrQueueAnimation(g_BattleActors[pActor->linkedActorSlot],
                                              g_BattleActors[pActor->linkedActorSlot], pPool, arg);
            }
            return;
        case BATTLE_ANIM_OP_FREE_ACTOR:
            BattleFreeActor(pActor->actorSlot);
            return;
        case BATTLE_ANIM_OP_PLAY_STEP_SCRIPT: {
            LibGearAnimation *pEntry = BattleGetActorActionEntry(pActor, arg, &i);

            BattlePlayAnimationScript(pActor, pEntry, *pScript++);
            break;
        }
        case BATTLE_ANIM_OP_STOP_STEP_SCRIPT:
            BattleStopActorStepScript(pActor);
            break;
        case BATTLE_ANIM_OP_MOVE_IMAGE: {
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
        case BATTLE_ANIM_OP_START_TEXTURE_BLEND:
            if (arg < pActor->numTextures) {
                LibGearTextureAnimation *pSource;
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
                pInterpolate = BattleGetInterpolationFunc(high2);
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
        case BATTLE_ANIM_OP_FREE_TEXTURE_BLEND:
            if (arg < pActor->numTextures) {
                BattleFreeTextureAnimation(&pActor->pTextures[arg]);
            }
            break;
        case BATTLE_ANIM_OP_QUEUE_JOINT_TRANSFORM:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            BattleQueueJointTransformCommand(pActor, pPool, &pActor->pSprites[arg], low, high, (u8)param, param >> 8,
                                             *pScript++, *pScript++, *pScript++, *pScript++, *pScript++, *pScript++,
                                             *pScript++);
            result = -1;
            break;
        case BATTLE_ANIM_OP_SET_SCALED_MATRICES:
            pActor->useScaledMatrices = arg;
            break;
        case BATTLE_ANIM_OP_SWITCH_ACTOR: {
            BattleActor *pOther = g_BattleActors[(u8)BattleResolveTargetSlot(pSelf, arg, &param)];

            if (pOther != NULL) {
                pActor = pOther;
            }
            break;
        }
        case BATTLE_ANIM_OP_WAIT_JOINTS:
            if (result != -1) {
                if (result & LIBGEAR_JOINT_UPDATE_ADVANCED_ANY) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case BATTLE_ANIM_OP_WAIT_TAG_JOINTS:
            pActor->blockTag = arg;
            if (result != -1) {
                if (result & LIBGEAR_JOINT_UPDATE_ADVANCED) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case BATTLE_ANIM_OP_WAIT_JOINT_LOOPS:
            if (result != -1) {
                param = *pScript++;
                if (arg == 0xFF) {
                    if (!(result & LIBGEAR_JOINT_UPDATE_LOOPED_ANY)) {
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
                    if (!(result & LIBGEAR_JOINT_UPDATE_LOOPED)) {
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
        case BATTLE_ANIM_OP_SET_JOINT_VISIBILITY:
            BattleSetJointVisibility(pActor, &pActor->pSprites[*pScript++], arg);
            break;
        case BATTLE_ANIM_OP_SET_UPDATE:
            if (pActor != NULL) {
                pActor->doUpdate = arg & 1;
            }
            break;
        case BATTLE_ANIM_OP_ATTACH_ACTORS: {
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
            for (i = 0; i < BATTLE_MASKED_ACTOR_COUNT; i++) {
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
                            BattleProjectOntoAxis((s32 *)&delta, &axisY, &axisZ, pActor->scale);
                        g_BattleActors[i]->attachOffsetY =
                            BattleProjectOntoAxis((s32 *)&delta, &axisZ, &axisX, pActor->scale);
                        g_BattleActors[i]->attachOffsetZ =
                            BattleProjectOntoAxis((s32 *)&delta, &axisX, &axisY, pActor->scale);
                    } else {
                        g_BattleActors[i]->attachOffsetX = x;
                        g_BattleActors[i]->attachOffsetY = y;
                        g_BattleActors[i]->attachOffsetZ = z;
                    }
                }
            }
            break;
        }
        case BATTLE_ANIM_OP_DETACH_ACTORS:
            BattleResolveTargetSlot(pActor, arg, &param);
            for (i = 0; i < BATTLE_MASKED_ACTOR_COUNT; i++) {
                if (((param >> i) & 1) && g_BattleActors[i] != NULL) {
                    g_BattleActors[i]->parentActorSlot = 0xFF;
                }
            }
            break;
        case BATTLE_ANIM_OP_COMPUTE_JOINT_MATRICES:
            if (pActor->useScaledMatrices != 0) {
                BattleComputeScaledJointMatrices(pActor->pSprites, pActor->scale);
            } else {
                BattleComputeJointMatrices(pActor->pSprites, pActor->scale);
            }
            break;
        case BATTLE_ANIM_OP_WAIT_APPROACH_NEAR:
        case BATTLE_ANIM_OP_WAIT_APPROACH_FAR: {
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
                if (opcode == BATTLE_ANIM_OP_WAIT_APPROACH_NEAR) {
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
        case BATTLE_ANIM_OP_WAIT_NEAR_TARGET:
            if (BattleGetActorTargetDistance(pActor) >= pActor->moveDistance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case BATTLE_ANIM_OP_WAIT_LEAVE_TARGET:
            if (BattleGetActorTargetDistance(pActor) <= pActor->moveDistance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case BATTLE_ANIM_OP_WAIT_NEAR_POINT:
        case BATTLE_ANIM_OP_WAIT_LEAVE_POINT: {
            s32 dx = *pScript++ - pActor->pSprites->pos[0];
            s32 dy = *pScript++ - pActor->pSprites->pos[1];
            s32 dz = *pScript++ - pActor->pSprites->pos[2];
            s32 distance = SquareRoot0(dx * dx + dy * dy + dz * dz);

            if (opcode == BATTLE_ANIM_OP_WAIT_NEAR_POINT) {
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
        case BATTLE_ANIM_OP_SET_ARRIVAL_SCRIPT:
            pActor->arrivalDistance = pActor->moveDistance;
            param = *pScript++;
            if (arg != 0) {
                pActor->pArrivalScript = (s32)pStart + param;
            } else {
                pActor->pArrivalScript = 0;
            }
            break;
        case BATTLE_ANIM_OP_WAIT_TASKS:
            if (BattleGetPendingTaskCount() != 0) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case BATTLE_ANIM_OP_CLEAR_OPERAND:
            *pScript++ = 0;
            break;
        case BATTLE_ANIM_OP_LOOP: {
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
        case BATTLE_ANIM_OP_JUMP:
            param = *pScript;
            pScript = (s16 *)((s32)pStart + param);
            break;
        case BATTLE_ANIM_OP_JUMP_IF_STAGE_INDEX:
            param = *pScript++;
            if (g_BattleStageIndex != 0) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case BATTLE_ANIM_OP_JUMP_IF_NOT_FROM_ARCHIVE:
            param = *pScript++;
            if (pActor->isFromArchive == 0) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case BATTLE_ANIM_OP_JUMP_RANDOM:
            param = *pScript++;
            if (rand() >= 0x4000) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case BATTLE_ANIM_OP_SET_WAIT_SCRIPT:
            pActor->waitTimer = 0;
            pActor->waitFrames = *pScript++;
            param = *pScript++;
            if (arg != 0) {
                pActor->pWaitScript = (s32)pStart + param;
            } else {
                pActor->pWaitScript = 0;
            }
            break;
        case BATTLE_ANIM_OP_SET_GROUND_SCRIPT:
            param = *pScript++;
            if (arg != 0) {
                pActor->pGroundScript = (s32)pStart + param;
            } else {
                pActor->pGroundScript = 0;
            }
            break;
        case BATTLE_ANIM_OP_TURN_JOINT_TO_TARGET:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            BattleTurnJointToPoint(pPool, pActor->pSprites, 0, arg, low, high, pActor->targetX,
                                            pActor->targetY, pActor->targetZ);
            break;
        case BATTLE_ANIM_OP_TURN_JOINT_TO_TARGET_MODE1:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            BattleTurnJointToPoint(pPool, pActor->pSprites, 1, arg, low, high, pActor->targetX,
                                            pActor->targetY, pActor->targetZ);
            break;
        case BATTLE_ANIM_OP_WAIT_COMMAND_TASKS:
            if (BattleGetQueuedCommandCode(2) == 0xFE || pActor->isFromArchive == 0 || pActor->isCountdownPending != 0) {
                if (BattleGetPendingTaskCount() != 0) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            }
            break;
        case BATTLE_ANIM_OP_JUMP_IF_DEAD:
            param = *pScript++;
            if ((g_BattleDeadSlotMask >> pActor->actorSlot) & 1) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case BATTLE_ANIM_OP_FADE_OUT_SOUND:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            SoundFadeElementVolumeById(low + BattleGetSoundBankId(pActor, arg), 0, high);
            break;
        case BATTLE_ANIM_OP_RUN_QUEUED_IF_LISTED:
            param = pActor->commandCount;
            if (param >= 2) {
                for (i = 1; i < param; i++) {
                    if (pActor->queuedAnimIds[i - 1] == arg) {
                        goto runQueuedCommands;
                    }
                }
            }
            break;
        case BATTLE_ANIM_OP_JUMP_IF_RESULTS:
            low = TRUE;
            for (i = 0; i < BATTLE_MASKED_ACTOR_COUNT; i++) {
                if ((g_BattleCommandActorMask >> i) & 1) {
                    switch (g_BattleStateWork.commands[g_BattleCommandRowIndex - 1].kinds[i]) {
                    case BATTLE_SLOT_STATE_HP_DAMAGE:
                    case BATTLE_SLOT_STATE_MP_DAMAGE:
                        high = 0;
                        break;
                    case BATTLE_SLOT_STATE_HP_HEAL:
                    case BATTLE_SLOT_STATE_MP_HEAL:
                    case BATTLE_SLOT_STATE_GUARDED:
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
        case BATTLE_ANIM_OP_SHOW_RESULTS:
            BattleShowCommandResultsIfStateExists();
            break;
        case BATTLE_ANIM_OP_SET_JOINT_ROTATION: {
            s16 x = *pScript++;
            s16 y = *pScript++;
            s16 z = *pScript++;

            BattleSetJointRotation(pPool, pActor->pSprites, arg, x, y, z);
            result = -1;
            break;
        }
        case BATTLE_ANIM_OP_ADD_JOINT_ROTATION: {
            s16 x = pActor->pSprites->rot[0] + *pScript++;
            s16 y = pActor->pSprites->rot[1] + *pScript++;
            s16 z = pActor->pSprites->rot[2] + *pScript++;

            BattleSetJointRotation(pPool, pActor->pSprites, arg, x, y, z);
            result = -1;
            break;
        }
        case BATTLE_ANIM_OP_FACE_TARGET:
        case BATTLE_ANIM_OP_FACE_TARGET_LEVEL: {
            s32 dx = pActor->targetX - pActor->pSprites->pos[0];
            s32 dy = pActor->targetY - pActor->pSprites->pos[1];
            s32 dz = pActor->targetZ - pActor->pSprites->pos[2];
            s16 pitch;
            s16 yaw;
            s16 roll;

            if (opcode == BATTLE_ANIM_OP_FACE_TARGET_LEVEL) {
                pitch = 0;
                dy = 0;
            } else {
                pitch = ratan2(dy, SquareRoot0(dx * dx + dz * dz));
            }
            yaw = ratan2(-dx, -dz);
            roll = 0;
            if (dx != 0 || dy != 0 || dz != 0) {
                BattleSetJointRotation(pPool, pActor->pSprites, arg, pitch, yaw, roll);
                result = -1;
            }
            break;
        }
        case BATTLE_ANIM_OP_SET_ROT_OFFSET:
            pActor->rotOffset[0] = *pScript++;
            pActor->rotOffset[1] = *pScript++;
            pActor->rotOffset[2] = *pScript++;
            break;
        case BATTLE_ANIM_OP_ADD_ROT_OFFSET:
            pActor->rotOffset[0] += *pScript++;
            pActor->rotOffset[1] += *pScript++;
            pActor->rotOffset[2] += *pScript++;
            break;
        case BATTLE_ANIM_OP_SET_ROT_STEP:
            pActor->rotStep[0] = *pScript++;
            pActor->rotStep[1] = *pScript++;
            pActor->rotStep[2] = *pScript++;
            break;
        case BATTLE_ANIM_OP_ADD_ROT_STEP:
            pActor->rotStep[0] += *pScript++;
            pActor->rotStep[1] += *pScript++;
            pActor->rotStep[2] += *pScript++;
            break;
        case BATTLE_ANIM_OP_SET_SKIP_GROUND_SNAP:
            pActor->skipGroundSnap = arg;
            break;
        case BATTLE_ANIM_OP_SET_POSITION:
            pActor->pSprites->pos[0] = *pScript++;
            pActor->pSprites->pos[1] = *pScript++;
            pActor->pSprites->pos[2] = *pScript++;
            break;
        case BATTLE_ANIM_OP_MOVE_TO:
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

                pActor->pSprites->pos[0] = g_BattleStateWork.slots[slot].x;
                pActor->pSprites->pos[2] = g_BattleStateWork.slots[slot].z;
            }
            break;
        case BATTLE_ANIM_OP_SET_POS_OFFSET:
            pActor->posOffset[0] = *pScript++;
            pActor->posOffset[1] = *pScript++;
            pActor->posOffset[2] = *pScript++;
            break;
        case BATTLE_ANIM_OP_ADD_POS_OFFSET:
            pActor->posOffset[0] += *pScript++;
            pActor->posOffset[1] += *pScript++;
            pActor->posOffset[2] += *pScript++;
            break;
        case BATTLE_ANIM_OP_SET_POS_STEP:
            pActor->posStep[0] = *pScript++;
            pActor->posStep[1] = *pScript++;
            pActor->posStep[2] = *pScript++;
            break;
        case BATTLE_ANIM_OP_ADD_POS_STEP:
            pActor->posStep[0] += *pScript++;
            pActor->posStep[1] += *pScript++;
            pActor->posStep[2] += *pScript++;
            break;
        case BATTLE_ANIM_OP_SET_APPROACH_SPEED: {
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
        case BATTLE_ANIM_OP_SET_TARGET_POINT:
            pActor->followTargetId = 0;
            pActor->targetX = *pScript++;
            pActor->targetY = *pScript++;
            pActor->targetZ = *pScript++;
            break;
        case BATTLE_ANIM_OP_SET_TARGET_SLOT:
            pActor->followTargetId = 0;
            opcode = BattleResolveTargetSlot(pActor, arg, &param);
            pActor->targetX = g_BattleStateWork.slots[opcode].x;
            pActor->targetY = g_BattleStateWork.slots[opcode].y;
            pActor->targetZ = g_BattleStateWork.slots[opcode].z;
            break;
        case BATTLE_ANIM_OP_FOLLOW_JOINT:
            pActor->followTargetId = arg;
            pActor->followJointIndex = *pScript++;
            pActor->targetOffsetX = *pScript++;
            pActor->targetOffsetY = *pScript++;
            pActor->targetOffsetZ = *pScript++;
            if (arg != 0) {
                BattleUpdateActorFollowTarget(pActor);
            }
            break;
        case BATTLE_ANIM_OP_SNAP_TARGET_TO_GROUND: {
            VECTOR pointHit;
            SVECTOR point;

            point.vx = pActor->targetX;
            point.vy = 0;
            point.vz = pActor->targetZ;
            BattleProjectPointOntoIndexedTriangle(&point, BattleFindTriangleContainingPoint(&point), &pointHit);
            pActor->targetY = point.vy;
            break;
        }
        case BATTLE_ANIM_OP_SET_MOVE_DISTANCE:
            pActor->moveDistance = *pScript++ * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12;
            break;
        case BATTLE_ANIM_OP_ADD_SCALED_MOVE_DISTANCE:
            pActor->moveDistance += *pScript++ * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12;
            break;
        case BATTLE_ANIM_OP_ADD_MOVE_DISTANCE:
            pActor->moveDistance += *pScript++;
            break;
        case BATTLE_ANIM_OP_ADD_RADIUS_TO_MOVE_DISTANCE:
            i = (u8)BattleResolveTargetSlot(pActor, arg, &param);
            pActor->moveDistance += BattleGetActorRadius(i);
            break;
        case BATTLE_ANIM_OP_FOLLOW_ACTOR:
            pActor->followTargetId = arg;
            pActor->followJointIndex = 0;
            pActor->targetOffsetX = 0;
            pActor->targetOffsetY = 0;
            pActor->targetOffsetZ = 0;
            if (arg != 0) {
                BattleUpdateActorFollowTarget(pActor);
            }
            break;
        case BATTLE_ANIM_OP_TARGET_STAGE_CAMERA_EYE:
            pActor->followTargetId = 0;
            pActor->targetX = g_BattleStageData->cameras[arg].eye.x;
            pActor->targetY = g_BattleStageData->cameras[arg].eye.y;
            pActor->targetZ = g_BattleStageData->cameras[arg].eye.z;
            break;
        case BATTLE_ANIM_OP_TARGET_STAGE_CAMERA_TARGET:
            pActor->followTargetId = 0;
            pActor->targetX = g_BattleStageData->cameras[arg].target.x;
            pActor->targetY = g_BattleStageData->cameras[arg].target.y;
            pActor->targetZ = g_BattleStageData->cameras[arg].target.z;
            break;
        case BATTLE_ANIM_OP_SET_QUEUE_MODE:
            param = pActor->commandCount;
            if (arg != 1 || param < 2) {
                pActor->commandCount = arg;
                if (arg == 2) {
                runQueuedCommands:
                    pActor->commandCount = 0;
                    if (param >= 2) {
                        for (i = 1; i < param; i++) {
                            BattleStartOrQueueAnimation(pActor, g_BattleActors[pActor->queuedActorSlots[i - 1]], pPool,
                                                          pActor->queuedAnimIds[i - 1]);
                        }
                        return;
                    }
                }
            }
            break;
        case BATTLE_ANIM_OP_JUMP_IF_AT_TARGET:
            param = *pScript++;
            if (pActor->targetX == pActor->pSprites->pos[0] && pActor->targetY == pActor->pSprites->pos[1] &&
                pActor->targetZ == pActor->pSprites->pos[2]) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case BATTLE_ANIM_OP_SET_JOINT_DRAW_MODE:
            param = *pScript++;
            pActor->pSprites[param].scale.pad = arg;
            break;
        case BATTLE_ANIM_OP_SET_SCALE:
            param = *pScript++;
            pActor->scale = param;
            break;
        case BATTLE_ANIM_OP_SET_FLAGS4A:
            param = *pScript++;
            pActor->flags4A = param;
            break;
        case BATTLE_ANIM_OP_TARGET_AREA_CENTER:
            low = g_BattleStateWork.slots[pActor->actorSlot].area;
            pActor->targetX = (g_BattleStageData->areas[low].x0 + g_BattleStageData->areas[low].x1) >> 1;
            pActor->targetY = 0;
            pActor->targetZ = (g_BattleStageData->areas[low].z0 + g_BattleStageData->areas[low].z1) >> 1;
            break;
        case BATTLE_ANIM_OP_JUMP_IF_ENEMY_GEAR_IN_AREA:
            param = *pScript++;
            if (BattleIsEnemyGearInSlotArea(pActor->actorSlot) != 0) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case BATTLE_ANIM_OP_SET_JOINT_TRANSFORM:
            BattleSetJointTransform(pActor, &pActor->pSprites[*pScript++], arg, *pScript++, *pScript++, *pScript++);
            break;
        case BATTLE_ANIM_OP_CALL_STEP_SCRIPT:
            param = *pScript++;
            pActor->frame = 0;
            pActor->frameCount = -1;
            pActor->commandIndex = 0;
            pActor->numCommands = arg;
            pActor->pScriptCursor = (mem_addr)pScript;
            pScript = (s16 *)((s32)pStart + param);
            break;
        case BATTLE_ANIM_OP_SET_SWING_OFFSET_Y:
            pActor->swingOffsetY = *pScript++;
            break;
        case BATTLE_ANIM_OP_TWEEN_CAMERA_LOOK_AT:
        case BATTLE_ANIM_OP_TWEEN_CAMERA_EYE: {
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
            if (opcode == BATTLE_ANIM_OP_TWEEN_CAMERA_LOOK_AT) {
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
            if (high == BATTLE_TWEEN_ORIGIN_ACTOR_TARGET) {
                dx = pActor->targetX;
                pointY += pActor->targetY;
                dz = pActor->targetZ;
            } else if (high == BATTLE_TWEEN_ORIGIN_STAGE_TARGET) {
                dx = g_BattleStageData->cameras[low2].target.x;
                pointY += g_BattleStageData->cameras[low2].target.y;
                dz = g_BattleStageData->cameras[low2].target.z;
            } else if (high == BATTLE_TWEEN_ORIGIN_STAGE_EYE) {
                dx = g_BattleStageData->cameras[low2].eye.x;
                pointY += g_BattleStageData->cameras[low2].eye.y;
                dz = g_BattleStageData->cameras[low2].eye.z;
            } else if (g_BattleActors[dx] != NULL) {
                pointY = BattleGetActorHeight(dx) * pointY / 4096;
                kind = 0;
                dz = -1;
                if (high == BATTLE_TWEEN_ORIGIN_COMMAND_ACTOR) {
                    for (dz = 0; dz < BATTLE_MASKED_ACTOR_COUNT; dz++) {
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
        case BATTLE_ANIM_OP_TWEEN_CAMERA_ORBIT: {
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
            if (high == BATTLE_TWEEN_START_YAW) {
                start = g_BattleCameraTweenYaw & 0xFFF;
            } else if (high == BATTLE_TWEEN_START_LOOK_AT_YAW) {
                start = g_BattleCameraTweenLookAtYaw & 0xFFF;
            } else if (high == BATTLE_TWEEN_START_PITCH) {
                start = g_BattleCameraTweenPitch & 0xFFF;
            } else {
                if (high == BATTLE_TWEEN_START_DISTANCE) {
                    start = g_BattleCameraTweenDistance;
                } else if (high == BATTLE_TWEEN_START_LOOK_AT_DISTANCE) {
                    start = g_BattleCameraTweenLookAtDistance;
                } else if (high == BATTLE_TWEEN_START_LOOK_AT_HEIGHT) {
                    start = g_BattleCameraTweenLookAtHeight;
                } else if (high == BATTLE_TWEEN_START_HEIGHT) {
                    start = g_BattleCameraTweenHeight;
                }
                delta = delta * g_BattleStageData->modelScale >> 12;
                param = param * g_BattleStageData->modelScale >> 12;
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
        case BATTLE_ANIM_OP_BEGIN_CAMERA_ORBIT: {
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
        case BATTLE_ANIM_OP_WAIT_CAMERA_TWEEN:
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
        case BATTLE_ANIM_OP_SNAP_CAMERA_TWEEN:
            g_BattleCameraTweenSnap = 1;
            break;
        case BATTLE_ANIM_OP_SET_JOINT_ROTATION_ORDER:
            param = *pScript++;
            pActor->pSprites[param].rotationOrder = arg;
            break;
        case BATTLE_ANIM_OP_WAIT_ARCHIVE:
            if (ArchiveDataSync() != 0) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case BATTLE_ANIM_OP_SET_BUSY:
            pActor->isBusy = arg & 1;
            break;
        case BATTLE_ANIM_OP_WAIT_ACTOR_BUSY: {
            u8 slot;

            slot = BattleResolveTargetSlot(pActor, arg, &param);
            param = *pScript++;
            if (g_BattleActors[slot] != NULL && g_BattleActors[slot]->isBusy == (param & 1)) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        }
        case BATTLE_ANIM_OP_SAVE_ACTOR_MASK:
            if (arg != 0) {
                pActor->savedActorMask = g_BattleCommandActorMask;
            } else {
                pActor->savedActorMask = -1;
            }
            break;
        case BATTLE_ANIM_OP_JUMP_IF_SAME_ACTOR_MASK:
            param = *pScript++;
            if (pActor->savedActorMask == g_BattleCommandActorMask) {
                pScript = (s16 *)((s32)pStart + param);
                isRunning = FALSE;
            }
            break;
        case BATTLE_ANIM_OP_QUEUE_STAGE_FILE:
            param = *pScript++;
            if (arg == 0) {
                g_BattleQueuedStageFileIndex = param;
            }
            break;
        case BATTLE_ANIM_OP_WAIT_STAGE_LOAD_QUEUED:
            if (g_BattleStageLoadQueued == 0) {
                pScript = pStart;
            }
            isRunning = FALSE;
            break;
        case BATTLE_ANIM_OP_REQUEST_STAGE_LOAD:
            isRunning = FALSE;
            BattleRequestStageLoad(g_BattleQueuedStageFileIndex);
            break;
        case BATTLE_ANIM_OP_FREE_EXTRA_ACTOR:
            BattleTickCountersAndFreeExtraActor();
            return;
        case BATTLE_ANIM_OP_JUMP_IF_FACING_TARGET:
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
void BattleSetJointRotation(BattleBlockPool *pPool, BattleSprite *pSprite, s32 duration, s32 x, s32 y, s32 z) {
    BattleBlock *pBlock;

    if (duration < 2) {
        pSprite->rot[0] = x;
        pSprite->rot[1] = y;
        pSprite->rot[2] = z;
        pSprite->doRotate = 1;
    } else if (pSprite->rot[0] != x || pSprite->rot[1] != y ||
               pSprite->rot[2] != z) {
        if (pSprite->pRotTween == NULL) {
            pBlock = BattleAllocJointObject(pPool);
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
void BattleTurnJointToPoint(BattleBlockPool *pPool, BattleSprite *pSprite, s32 mode, s32 turnRate, s32 turnGain,
                                     s32 duration, s32 targetX, s32 targetY, s32 targetZ) {
    BattleBlock *pBlock;
    s32 dx;
    s32 dy;
    s32 dz;

    if (pSprite->pRotTween == NULL) {
        pBlock = BattleAllocJointObject(pPool);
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
void BattlePlayAnimationScript(BattleActor *pActor, LibGearAnimation *pCommand, s32 useStepCount) {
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
    SoundFile *pBank;

    if (bank == 0) {
        return g_BattleSoundBankMain->sedId << 16;
    }
    if (bank == 1) {
        pBank = pActor->pSoundBank1->entries[1];
        return pBank->sedId << 16;
    }
    if (bank == 2) {
        pBank = pActor->pSoundBank2->entries[1];
        return pBank->sedId << 16;
    }
    if (bank == 3) {
        return g_BattleSoundBankSecondary->sedId << 16;
    }
}
// The commands of an actor's step script, the list BattlePlayAnimationScript installs and
// BattleRunActorStepScript runs. Every one opens with the step it belongs to and its opcode; the opcode
// decides the length.
typedef struct {
    /* 0x0 */ s16 frame; // run when BattleActor.frame reaches it
    /* 0x2 */ u8 opcode;
    /* 0x3 */ u8 index;
    /* 0x4 */ u8 enable; // most opcodes release or switch off entry `index` when this is 0
    /* 0x5 */ u8 isVisible; // opcode 7: bit 0 becomes the visibility of sprite `enable`
} BattleStepHeader; // Size: 0x6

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

// Opcodes 3 and 4: start a sprite trail (BattleInitializeTrail).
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

extern void BattleCreateJointTask(void *pAnimFile, s32 animIndex, void *pOffset, s16 direction, s16 scale,
                                      BattleStepAnimCommand *pInfo, BattleActor *pModel);
extern void BattleStopSpriteTrail(s16 *pSpriteIndex, s32 quadIndex);
extern s32 BattleInitializeTrail(LibGearTrail *pEntry, LibGearTrailPool *pQuadPool, s16 spriteIndex, s32 project3D, s16 count,
                                    u16 divisor, u8 a, u8 b, u8 c, u8 d, u8 e, u8 f, s16 x0, s16 y0, s16 z0,
                                    s16 x1, s16 y1, s16 z1, u16 semiTrans);

void BattleRunActorStepScript(BattleActor *pActor, BattleBlockPool *pPool, u8 *quadIndex) {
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
        case BATTLE_STEP_OP_SPRITE_ANIM: {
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
                s16 base = g_BattleWorkBlock.slots[pActor->actorSlot].state.weaponAnimIndexBase[pAnim->animIndex] - 1;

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
                    pMatrix->t[0] = g_BattleStateWork.slots[slotNumber - 1].x;
                    pMatrix->t[1] = g_BattleStateWork.slots[slotNumber - 1].y;
                    pMatrix->t[2] = g_BattleStateWork.slots[slotNumber - 1].z;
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
                    vec.vx = g_BattleStageData->cameras[8].target.x;
                    vec.vy = g_BattleStageData->cameras[8].target.y;
                    vec.vz = g_BattleStageData->cameras[8].target.z;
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
                pPackage = g_SpriteAnimPackageDirs5;
                if (pAnim->useSecondPackage != 0) {
                    pPackage = g_SpriteAnimPackageDirs6;
                }
                if (BattleIsActorResultAllowed(BattleFindFirstActorInMask(), pAnim->targetFlags) != 0) {
                    BattleCreateJointTask(pPackage, animIndex, &vec, direction, scale, pAnim, pActor);
                }
            }
            pActor->pScriptCursor += sizeof(BattleStepAnimCommand);
            break;
        }
        case BATTLE_STEP_OP_LIGHT:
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
                    g_BattleLights[pLight->index].offset.vx = pLight->x;
                    g_BattleLights[pLight->index].offset.vy = pLight->y;
                    g_BattleLights[pLight->index].offset.vz = pLight->z;
                    g_BattleLights[pLight->index].strength = pLight->strength;
                }
                pActor->pScriptCursor += sizeof(BattleStepLightCommand);
            } else {
                g_BattleLights[pCommand->header.index].strength = 0;
                pActor->pScriptCursor += sizeof(BattleStepHeader);
            }
            break;
        case BATTLE_STEP_OP_TRAIL_2D:
        case BATTLE_STEP_OP_TRAIL_3D: {
            BattleStopSpriteTrail(&pActor->pTrails[pCommand->trail.index], quadIndex);
            if (pCommand->trail.enable != 0) {
                if (pCommand->trail.index < pActor->numTrails) {
                    BattleInitializeTrail(&pActor->pTrails[pCommand->trail.index],
                                             &g_BattleTrailQuadPool, pCommand->trail.spriteIndex, pCommand->trail.opcode - BATTLE_STEP_OP_TRAIL_2D,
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
        case BATTLE_STEP_OP_SOUND: {
            BattleStepSoundCommand *pSound = &pCommand->sound;
            s32 bankId;
            s32 soundOffset;
            s16 volume;

            if (BattleIsActorResultAllowed(BattleFindFirstActorInMask(), pSound->targetFlags) != 0) {
                soundOffset = 0;
                if (pSound->stageMode == 1 && g_BattleStageData->soundMode != 0) {
                    SoundPlaySoundEffectOnFreePair(
                        (((SoundFile *)pActor->pSoundBank1->entries[1])->sedId << 16) |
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
        case BATTLE_STEP_OP_SHOW_RESULTS:
            BattleShowCommandResultsIfStateExists();
            pActor->pScriptCursor += 4;
            break;
        case BATTLE_STEP_OP_SPRITE_VISIBILITY:
            pActor->pSprites[pCommand->header.enable].isVisible = pCommand->header.isVisible & 1;
            pActor->pScriptCursor += sizeof(BattleStepHeader);
            break;
        case BATTLE_STEP_OP_REACTION: {
            BattleStepReactionCommand *pReaction = &pCommand->reaction;
            s32 i;
            s32 action;
            s32 useActorTable;
            s16 savedSlot = g_BattleCurrentActorSlot;
            u16 savedMask = g_BattleCommandActorMask;

            for (i = 0; i < BATTLE_MASKED_ACTOR_COUNT; i++) {
                if ((pActor->modelBitMask >> i) & 1) {
                    action = -1;
                    useActorTable = pReaction->useActorTable;
                    if (g_BattleActors[i] != NULL && (g_BattleActors[i]->flags4A & 2)) {
                        useActorTable = 0;
                    }
                    switch (g_BattleStateWork.commands[g_BattleCommandRowIndex - 1].kinds[i]) {
                    case BATTLE_SLOT_STATE_HP_DAMAGE:
                    case BATTLE_SLOT_STATE_MP_DAMAGE:
                        if (g_BattleActors[i] != NULL && (g_BattleActors[i]->flags4A & 2)) {
                            action = pReaction->alternateHitAction;
                        } else {
                            action = pReaction->hitAction;
                        }
                        break;
                    case BATTLE_SLOT_STATE_GUARDED:
                        action = pReaction->result5Action;
                        break;
                    case BATTLE_SLOT_STATE_MISS:
                        action = pReaction->result4Action;
                        break;
                    case BATTLE_SLOT_STATE_HP_HEAL:
                    case BATTLE_SLOT_STATE_MP_HEAL:
                        action = pReaction->result2Action;
                        break;
                    }
                    if (BattleIsActorResultAllowed(i, pReaction->targetFlags) == 0) {
                        action = -1;
                    }
                    if (g_BattleActors[i] != NULL && action > 0) {
                        if (useActorTable != 0) {
                            BattleSetActorAnimationFrom((u8 *)pActor, i, 1 << savedSlot, (void *)action);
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
        case BATTLE_STEP_OP_TEXTURE: {
            LibGearTextureAnimation *pSource;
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
                    pInterpolate = BattleGetInterpolationFunc(pCommand->texture.interpolation);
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
    if (pActor->followTargetId == BATTLE_ACTOR_SELECT_FIRST_TARGET) {
        for (slot = 0; slot < BATTLE_MASKED_ACTOR_COUNT; slot++) {
            if ((pActor->modelBitMask >> slot) & 1) {
                break;
            }
        }
    }
    if (pActor->followTargetId == BATTLE_ACTOR_SELECT_CURRENT) {
        slot = g_BattleCurrentActorSlot;
    }
    if (pActor->followTargetId == BATTLE_ACTOR_SELECT_SELF) {
        slot = pActor->actorSlot;
    }
    if (pActor->followTargetId == BATTLE_ACTOR_SELECT_LINKED) {
        slot = pActor->linkedActorSlot;
    }
    if (pActor->followTargetId == BATTLE_ACTOR_SELECT_EXTRA) {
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
        pActor->targetX = g_BattleStateWork.slots[slot].x;
        pActor->targetY = g_BattleStateWork.slots[slot].y;
        pActor->targetZ = g_BattleStateWork.slots[slot].z;
    }
}
void BattleTransferJointSubtree(BattleBlockPool *pPool, s32 index, BattleSprite *pSprites, BattleSprite *pOther) {
    BattleSprite* pChild;
    s32 numChildren;
    s32 i;

    pChild = pSprites;
    numChildren = pSprites->count;
    pSprites[index].isVisible = 0;
    pOther[index].isVisible = 1;
    BattleFreeJointObject(pPool, pSprites[index].pRotTween);
    pSprites[index].pRotTween = NULL;
    BattleFreeJointObject(pPool, pSprites[index].pPosTween);
    pSprites[index].pPosTween = NULL;
    BattleFreeJointObject(pPool, pSprites[index].pScaleTween);
    pSprites[index].pScaleTween = NULL;
    for (i = 1; i < numChildren; i++) {
        pChild++;
        if (pChild->pParent == &pSprites[index]) {
            BattleTransferJointSubtree(pPool, pChild->count, pSprites, pOther);
        }
    }
}
void BattleTransferJointRenderFlags(BattleSprite *pParts, BattleSprite *pOther) {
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
