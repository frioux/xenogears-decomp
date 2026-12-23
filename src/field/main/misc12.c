#include "common.h"
#include "main/game.h"
#include "system/math.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/camera.h"
#include "field/script_vm.h"
#include "field/text_box.h"
#include "field/world.h"
#include "field/state.h"
#include "psyq/libgte.h"

extern u16 g_FieldCameraRelativeAngleLUT[];
extern u16 g_FieldFacingAngleLUT[];
extern s16 g_FieldCameraDirectionDelta[];

#define FIELD_WALK_STUCK_FRAME_LIMIT 65

// FieldScene.flags: the two interpolations started below, beside
// FIELD_SCENE_INTERPOLATING_SCREEN_Z in include/field/main.h
#define FIELD_SCENE_INTERPOLATING_SCALE 0x1
#define FIELD_SCENE_INTERPOLATING_DIP 0x8

// Frames the camera takes to snap when a script asks for a zero-length interpolation
#define FIELD_CAMERA_SNAP_FRAME_COUNT 2
// Frames FieldScriptRestoreCameraState gives each of its three interpolations
#define FIELD_CAMERA_RESTORE_FRAME_COUNT 32

// ActorData::animationOverride value that means "no override"
#define FIELD_ANIMATION_OVERRIDE_NONE 0xFF

// FieldWalkPartyActorToPoint's direction argument that keeps the actor's current facing
#define FIELD_WALK_DIRECTION_NONE 0xFF

// PARKED 99.39%, 1076 bytes against retail's 1080. Only case 2 differs: retail keeps g_FieldActors in a0
// (v0 here) and the current actor in a1 (a2 here), and has a nop after 'lw s0,0x4C(v1)'.
// A second derivation, made from the assembly without this body, came out the same everywhere else.
// Mechanism (from the scheduler dumps, cc1 -dS -dR; this cc1 runs both scheduling passes at -O2): retail has a
// scheduling boundary right after 'lw s0,0x4C(v1)', so sched2 cannot lift the current actor's lhu into the load
// delay slot. The current actor's pointer was loaded before that boundary and is live across it, which makes it a
// multi-block pseudo and gives it a1; a short-lived temporary held v0 while the table pointer was live, which
// pushes the table to a0. The boundary is either a conditional jump that exists at flow and is deleted by the last
// jump pass (sched2 keeps flow's block ends), or a loop note in the middle of the block.
// Lead: it matches
// exactly without the pTailActor copy in case 2 and with a test of one low-16 bit of a word of the current actor
// (flags, scriptFlags or the 0x12C bitfields) before the radius line, when the test has no effect: a dead
// assignment under it, or the radius line in both arms. The last jump pass deletes it. That is a probe: the bytes
// show neither the bit nor what it guarded. Halfword fields, a high bit, tests of the target, its index or the
// player index do not match, nor do arms that also hold the x and z lines.
// FieldScriptVMStepActorMove (misc7.c) has the same case 2 with no such test.
// Where the test sat (from the sched1 dumps): retail reads BOTH ranges after the branch and adds them straight
// into a0, so the whole call was under the test, once per arm:
//   if (g_FieldScriptVMCurActor->flags & 0x2000) { radius = FieldGetVec1Magnitude(target + cur); }
//   else { radius = FieldGetVec1Magnitude(target + cur); }
// matches, and so does any pair of arms that differ in source and compile alike (the same offset under another
// name, a margin constant that is 0 in both). Narrower placements do not: the select inside the argument
// ('Magnitude(test ? a + b : a + c)') is 6 lines off (the sum gets its own register: lhu v1 / lhu v0 / addu a0,v1,v0);
// the select on the current actor's range alone, as an accessor macro or a local, reads the target's range
// before the branch and puts the table back in v0 (10 to 12 lines off, right size); the test through pActorData
// instead of the global is 272 instructions. 0x2000 is the bit this function tests at the top (it doubles the
// speed), which makes it the natural guess, but the bytes do not show it. An earlier or other-region build in
// which the two arms still differ would settle it. xenogears-pc's body for this function is the second lead below.
// Second lead (idea from xenogears-ex-machina), also a probe: case 2 matches with the actor index in its own int,
// the current actor held in rotation ('rotation = (s32)g_FieldScriptVMCurActor;'), the actor table held in
// pSpriteData ('pSpriteData = (SpriteData*)g_FieldActors;') and a loop note right after pTargetActor is loaded:
// an empty do-while(0) there, or one do-while(0) from the index line to the pTargetActor line, or from the radius
// line to the end of the case. Each part is needed. Without the do-while: 9 lines off (the lhu fills the nop).
// pActorData instead of rotation: 2. The table inline or in a FieldActor* local: 3. So retail's a0 and a1 are
// variables set more than once and something ends a scheduling region after the target load.
// Compiled-out debug forms (about 130 shapes, at this place, on either actor or its flags): most leave nothing
// after the first jump pass or cse. An arm survives to flow only if it sets a variable used elsewhere, or holds a
// const call, a float or long long conversion, or a zero-count loop; those match only on a flag bit of the current
// actor. 'if (DEBUG && !(x)) while (1);' with DEBUG 0 survives too, and is 3 lines off at best.
// Ruled out without a test: static inline helpers for the target, the sum or the current actor; copies of either
// pointer or of the ranges in any type or order.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc12", FieldScriptVMStepActorWalk);
#else
int FieldScriptVMStepActorWalk(int arg0) {
    ActorData* pActorData;
    SpriteData* pSpriteData;
    ActorData* pTargetActor;
    ActorData* pTailActor;
    IVEC3 delta;
    int magnitude;
    int distance;
    int rotation;
    int angle;
    int curX;
    int curZ;
    int radius = 0;
    int z = 0;
    int x = 0;

    pActorData = g_FieldActors[g_FieldCurActorIndex].pActorData;
    pSpriteData = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    if (pActorData->flags & 0x2000) {
        pSpriteData->moveSpeed = 0x8000000 / g_FieldScriptVMCurActor->moveSpeed;
    } else if (pSpriteData->moveSpeed == 0) {
        pSpriteData->moveSpeed = 0x4000000 / g_FieldScriptVMCurActor->moveSpeed;
    }
    magnitude = FieldGetVec1Magnitude(pSpriteData->moveSpeed >> 15) + 1;
    curX = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
    curZ = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);

    switch (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode) {
    case 1:
        x = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5)) + g_FieldScriptVMCurActor->moveStep.vx;
        z = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5)) + g_FieldScriptVMCurActor->moveStep.vz;
        break;

    case 2:
        if (FieldScriptVMGetActorIndex(1) == ACTOR_ID_INVALID) {
            return 0;
        }
        pTargetActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        pTailActor = g_FieldScriptVMCurActor;
        radius = FieldGetVec1Magnitude(pTargetActor->solidRange + pTailActor->solidRange);
        x = CONV_TO_GTE(pTargetActor->position.vx);
        z = CONV_TO_GTE(pTargetActor->position.vz);
        if (SCRIPT_READ_U8_REL(1) == g_PlayerActorIndex) {
            g_FieldScriptVMCurActor->scriptFlags.flags |= 0x200000;
        }
        break;

    case 3:
        angle = FieldScriptVMGetArgument(1) & 0xFFF;
        x = g_FieldScriptVMCurActor->moveStep.vx + ((rsin(angle) * 0x1000) >> 12);
        z = g_FieldScriptVMCurActor->moveStep.vz + (-(rcos(angle) * 0x1000) >> 12);
        break;

    case 0:
    case 4:
        x = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5));
        z = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
        break;
    }

    delta.x = x - curX;
    delta.y = 0;
    delta.z = z - curZ;
    distance = FieldGetVec2Magnitude(delta.x, delta.z);
    pTailActor = g_FieldScriptVMCurActor;
    pTailActor->scriptFlags.flags |= 0x400000;

    if (pTailActor->scripts[pTailActor->curScriptIndex].moveFramesLeft == 0
        || magnitude + radius >= distance) {
        if (arg0 != 0) {
            if (!(pTailActor->scriptFlags.flags & 0x8000)) {
                pTailActor->rotation.vy = pTailActor->rotation.vx = (u_short)pTailActor->rotation.vy | 0x8000;
            } else {
                pTailActor->rotation.vy = pTailActor->rotation.vx = (u_short)pTailActor->lockedRotationY | 0x8000;
            }
        } else {
            g_FieldScriptVMCurActor->rotation.vy = g_FieldScriptVMCurActor->rotation.vx = FieldGetVec2Angle(&delta);
        }

        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = 0xFFFF;
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = 0;
        g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x02200800;
        return 0;
    }

    pTailActor->scripts[pTailActor->curScriptIndex].moveFramesLeft--;
    rotation = FieldGetVec2Angle(&delta);
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->rotation.vx = rotation;
    g_FieldScriptVMCurActor->rotation.vy = rotation;
    return -1;
}
#endif

void FieldScriptVMWriteCurCharacterID(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_FieldScriptVMCurActor->characterId);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMWritePartyLeaderCharacterID(void) {
    ActorData* pActor = g_FieldActors[g_PlayerActorIndex].pActorData;

    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), pActor->characterId);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerGetActorDirection(void) {
    int delta = PSX_DEGREES(22.5);

    // The direction is likely offset by two due to how g_FieldAngleToDirectionLUT is set up.
    FieldScriptMemoryWriteU16(
        SCRIPT_IMM_ARG(1),
        (PSX_ANGLE_TO_DIRECTION_8(g_FieldScriptVMCurActor->rotation.vy + delta) + 2) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS
    );
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerGetActorPosition(void) {
    int nActorIndex = FieldScriptVMGetActorIndex(1);
    if (nActorIndex != ACTOR_ID_INVALID) {
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(1), g_FieldActors[nActorIndex].childMatrix.t[0]);
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(2), g_FieldActors[nActorIndex].childMatrix.t[2]);
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(3), g_FieldActors[nActorIndex].childMatrix.t[1]);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptSetDefaultAnimationId(void) {
    u_char animationID = SCRIPT_READ_U8_REL(1);

    g_FieldScriptVMCurActor->defaultAnimationId = animationID;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerPlayAnimation(void) {
    u8 animationID;

    g_FieldScriptVMCurActor->flags &= 0xFEFFFFFF;
    animationID = SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->animationOverride = animationID;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptPlayAnimationAndClearFlag16(void) {
    FieldScriptVMHandlerPlayAnimation();
    g_FieldScriptVMCurActor->flags &= 0xFFFEFFFF;
}

void FieldScriptClearAnimationOverrideIfFlag16(void) {
    if (g_FieldScriptVMCurActor->flags & 0x10000) {
        g_FieldScriptVMCurActor->animationOverride = FIELD_ANIMATION_OVERRIDE_NONE;
        g_FieldScriptVMCurActor->scriptInstructionPointer++;
    }
}

void FieldScriptSetCurActorRotationTowardPartySlot(void) {
    int actorIndex = g_FieldPartyActorSlots[SCRIPT_READ_U8_REL(1)];

    if (actorIndex != ACTOR_ID_INVALID) {
        ActorData* pActor = g_FieldActors[actorIndex].pActorData;
        short rotation = -ratan2(
            pActor->position.vz - g_FieldScriptVMCurActor->position.vz,
            pActor->position.vx - g_FieldScriptVMCurActor->position.vx
        ) | 0x8000;

        g_FieldScriptVMCurActor->rotation.vx = rotation;
        g_FieldScriptVMCurActor->rotation.vy = rotation;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetCurActorRotationTowardActor(void) {
    int actorIndex = FieldScriptVMGetActorIndex(1);

    if (actorIndex != ACTOR_ID_INVALID) {
        ActorData* pActor = g_FieldActors[actorIndex].pActorData;
        short rotation = -ratan2(
            pActor->position.vz - g_FieldScriptVMCurActor->position.vz,
            pActor->position.vx - g_FieldScriptVMCurActor->position.vx
        ) | 0x8000;

        g_FieldScriptVMCurActor->rotation.vx = rotation;
        g_FieldScriptVMCurActor->rotation.vy = rotation;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetSceneScaleInterpolation(void) {
    g_Scene.sceneScaleFrames = SCRIPT_READ_U8_REL(3);
    if (g_Scene.sceneScaleFrames == 0) {
        g_FieldCameraSnapFrames += FIELD_CAMERA_SNAP_FRAME_COUNT;
        g_Scene.sceneScaleFrames++;
    }
    g_Scene.sceneScaleStep = -((g_Scene.sceneScale - FieldScriptVMGetArgument(1)) << 16) / g_Scene.sceneScaleFrames;
    g_Scene.sceneScaleCurrent = g_Scene.sceneScale << 16;
    g_Scene.flags |= FIELD_SCENE_INTERPOLATING_SCALE;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldSceneStartDIPInterpolation(int start, int duration) {
    if (duration == 0) {
        g_FieldCameraSnapFrames = FIELD_CAMERA_SNAP_FRAME_COUNT;
        duration = 1;
    }
    g_Scene.sceneDIPStep = -((g_Scene.sceneDIP - start) << 16) / duration;
    g_Scene.sceneDIPFrames = duration;
    g_Scene.sceneDIPCurrent = g_Scene.sceneDIP << 16;
    g_Scene.flags |= FIELD_SCENE_INTERPOLATING_DIP;
}

void FieldScriptSetSceneDIPInterpolation(void) {
    int start = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(3));

    FieldSceneStartDIPInterpolation(start, SCRIPT_READ_U8_REL(3) & 0x7F);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

int FieldGetCameraDirection(void) {
    int halfDirection = PSX_DEGREES(22.5);
    return (MASK_8DIR_MOVEMENT_NUM_DIRECTIONS - PSX_ANGLE_TO_DIRECTION_8(g_CamInterpolation.targetAngleY - halfDirection))
        & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS;
}

void FieldScriptWriteCameraDirection(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), FieldGetCameraDirection() & 0xFFFF);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMWaitWhileSceneFlagSet(void) {
    if (!(g_Scene.flags & SCRIPT_READ_U8_REL(1))) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    } else {
        g_FieldScriptVMStopFlag = 1;
    }
}

void FieldScriptVMWaitWhileSceneFlagSet2(void) {
    if (!(g_Scene.flags & SCRIPT_READ_U8_REL(1))) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    } else {
        g_FieldScriptVMStopFlag = 1;
    }
}

void FieldScriptSetAutoRotateDirections(void) {
    g_Scene.autoRotateDirections = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetBlockedDirections(void) {
    g_Scene.blockedDirections = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptCos(void) {
    int nValue;
    int angle;
    int nFactor;
    int address;

    address = SCRIPT_IMM_ARG(1);
    angle = FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7));
    nFactor = FieldScriptArgument3(ARG(3),  SCRIPT_READ_U8_REL(7)); // ?
    nValue = rcos(angle) * nFactor;
    FieldScriptMemoryWriteU16(address, nValue >> 12);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptSin(void) {
    int nValue;
    int angle;
    int nFactor;
    int address;

    address = SCRIPT_IMM_ARG(1);
    angle = FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7));
    nFactor = FieldScriptArgument3(ARG(3),  SCRIPT_READ_U8_REL(7));
    nValue = rsin(angle) * nFactor;
    FieldScriptMemoryWriteU16(address, nValue >> 12);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptAtan2(void) {
    int x;
    int y;
    int address;

    address = SCRIPT_IMM_ARG(1);
    y = FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7));
    x = FieldScriptArgument3(ARG(3), SCRIPT_READ_U8_REL(7));

    FieldScriptMemoryWriteU16(
        address & 0xFFFF,
        (s16) ratan2(y, x)
    );
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

int FieldScriptGetCurActorDirection(void) {
    // The direction is likely offset by two due to how g_FieldAngleToDirectionLUT is set up.
    int halfDirection = PSX_DEGREES(22.5);
    return (PSX_ANGLE_TO_DIRECTION_8(g_FieldScriptVMCurActor->rotation.vy + halfDirection) + 2) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS;
}

void FieldSetCurrentActorRotation(int rotation) {
    short rotationValue2D;
    short rotationValue3D;

    if (g_FieldEntryRoutineFinished == 0) {
        rotationValue3D = rotation | 0x8000;
        g_FieldScriptVMCurActor->rotation.vx = rotationValue3D;
        g_FieldScriptVMCurActor->rotation.vy = rotationValue3D;
        g_FieldScriptVMCurActor->rotation.vz = rotationValue3D;
    }
    rotationValue2D = rotation | 0x8000;
    g_FieldScriptVMCurActor->rotation.vx = rotationValue2D;
    g_FieldScriptVMCurActor->rotation.vy = rotationValue2D;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetActorRotation(int angle) {
    ActorData* pActor;
    int actorIndex;
    int rotAngle3D;
    int rotAngle2D;

    actorIndex = FieldScriptVMGetActorIndex(1);
    if (actorIndex != ACTOR_ID_INVALID) {
        pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        if (g_FieldEntryRoutineFinished == 0) {
            rotAngle3D = angle | 0x8000;
            pActor->rotation.vx = rotAngle3D;
            pActor->rotation.vy = rotAngle3D;
            pActor->rotation.vz = rotAngle3D;

        }
        rotAngle2D = angle | 0x8000;
        pActor->rotation.vx = rotAngle2D;
        pActor->rotation.vy = rotAngle2D;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptSetActorRotationTowardActor(void) {
    ActorData* pTargetActor;
    ActorData* pActor;
    short rotation;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        if (FieldScriptVMGetActorIndex(2) != ACTOR_ID_INVALID) {
            pTargetActor = g_FieldActors[FieldScriptVMGetActorIndex(2)].pActorData;
            pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
            rotation = -ratan2(
                pTargetActor->position.vz - pActor->position.vz,
                pTargetActor->position.vx - pActor->position.vx
            ) | 0x8000;

            if (g_FieldEntryRoutineFinished == 0) {
                pActor->rotation.vx = rotation;
                pActor->rotation.vy = rotation;
                pActor->rotation.vz = rotation;
            }
            pActor->rotation.vx = rotation;
            pActor->rotation.vy = rotation;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldSetCurrentActorRotationFromCameraRelativeAngle(int rotation) {
    short rotationValue;

    rotationValue = PSX_ANGLE(rotation - g_CamInterpolation.targetAngleY) | 0x8000;
    g_FieldScriptVMCurActor->rotation.vx = rotationValue;
    g_FieldScriptVMCurActor->rotation.vy = rotationValue;

    // 3D Actor?
    if (g_FieldEntryRoutineFinished == 0) {
        g_FieldScriptVMCurActor->rotation.vz = rotationValue;
    }

    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern u16 g_FieldAngleToDirectionLUT[
    // PSX_DEGREES(270) | 0x8000,
    // PSX_DEGREES(315) | 0x8000,
    // PSX_DEGREES(0) | 0x8000,
    // PSX_DEGREES(45) | 0x8000,
    // PSX_DEGREES(90) | 0x8000,
    // PSX_DEGREES(135) | 0x8000,
    // PSX_DEGREES(180) | 0x8000,
    // PSX_DEGREES(225) | 0x8000,
];

// Rotate current actor N turns clockwise, where 1 turn is 45 degrees
void FieldScriptRotateActorClockwise(void) {
    int numTurns = FieldScriptVMGetArgument(1);
    FieldSetCurrentActorRotation(g_FieldAngleToDirectionLUT[
        numTurns + FieldScriptGetCurActorDirection() & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS
    ]);
}

// Rotate current actor N turns counter-clockwise, where 1 turn is 45 degrees
void FieldScriptRotateActorCounterClockwise(void) {
    int numTurns = FieldScriptVMGetArgument(1);
    FieldSetCurrentActorRotation(g_FieldAngleToDirectionLUT[
        FieldScriptGetCurActorDirection() - numTurns & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS
    ]);
}

void FieldScriptSetActorDirection(void) {
    int directionIndex = FieldScriptVMGetArgument(2);
    FieldScriptSetActorRotation(g_FieldAngleToDirectionLUT[directionIndex]);
}

void FieldScriptSetActorDirectionRelativeToCamera(void) {
    FieldScriptSetActorRotation(
        (g_FieldAngleToDirectionLUT[FieldScriptVMGetArgument(2)] - (u_short)g_CamInterpolation.targetAngleY) & FIELD_ANGLE_MASK
    );
}

void FieldScriptVMHandlerSetCurActorRotation(void) {
    int directionIndex = FieldScriptVMGetArgument(1);
    FieldSetCurrentActorRotation(g_FieldAngleToDirectionLUT[directionIndex]);
}

void FieldScriptSetCurActorDirectionRelativeToCamera(void) {
    int directionIndex = FieldScriptVMGetArgument(1);
    FieldSetCurrentActorRotationFromCameraRelativeAngle(g_FieldAngleToDirectionLUT[directionIndex]);
}

void FieldScriptSetCurActorRotationFromTableRelativeToCamera(void) {
    short rotationValue = PSX_ANGLE(g_FieldCameraRelativeAngleLUT[SCRIPT_READ_U8_REL(1)] - g_CamInterpolation.targetAngleY) | 0x8000;

    g_FieldScriptVMCurActor->rotation.vx = rotationValue;
    g_FieldScriptVMCurActor->rotation.vy = rotationValue;

    // 3D Actor?
    if (g_FieldEntryRoutineFinished == 0) {
        g_FieldScriptVMCurActor->rotation.vz = rotationValue;
    }

    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetCurActorRotationFromTable(void) {
    short rotationValue = g_FieldFacingAngleLUT[SCRIPT_READ_U8_REL(1)] | 0x8000;

    g_FieldScriptVMCurActor->rotation.vx = rotationValue;
    g_FieldScriptVMCurActor->rotation.vy = rotationValue;

    // 3D Actor?
    if (g_FieldEntryRoutineFinished == 0) {
        g_FieldScriptVMCurActor->rotation.vz = rotationValue;
    }

    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMDisableCameraFloorClamp(void) {
    g_Scene.flags |= 0x4000;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMEnableCameraFloorClamp(void) {
    g_Scene.flags &= 0xBFFF;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldSceneStartScreenZInterpolation(s32 start, s32 duration) {
    if (duration != 0) {
        g_Scene.flags |= FIELD_SCENE_INTERPOLATING_SCREEN_Z;
        g_Scene.sceneScrZStep = -(s32)((g_Scene.sceneScrZ - start) << 16) / duration;
        g_Scene.sceneScrZFrames = duration;
        g_Scene.sceneScrZCurrent = g_Scene.sceneScrZ << 16;
    } else {
        g_FieldCameraSnapFrames += 2;
        g_Scene.sceneScrZ = start;
        g_Scene.sceneScrZFrames = 0;
    }
    g_Scene.flags &= 0xDFFF;
}

int FieldWalkPartyActorToPoint(int actorSlotId, int x, int z, int direction) {
    ActorData* pActor;
    SpriteData* pSpriteData;
    ActorData* pCurActor;
    IVEC3 delta;
    int prevActorIndex;
    int actorIndex;
    int walkRotation;
    int distance;
    int magnitude;
    int positionX;
    int positionZ;

    actorIndex = g_FieldPartyActorSlots[actorSlotId];
    if (actorIndex == ACTOR_ID_INVALID) {
        return 0;
    }
    if (g_FieldActors[actorIndex].status & ACTOR_STATUS_INVISIBLE) {
        return 0;
    }
    pSpriteData = g_FieldActors[actorIndex].pSpriteData;
    pActor = g_FieldActors[actorIndex].pActorData;
    if (pSpriteData->moveSpeed == 0) {
        pSpriteData->moveSpeed = 0x4000000 / pActor->moveSpeed;
    }
    magnitude = FieldGetVec1Magnitude(pSpriteData->moveSpeed >> 15) + 1;
    positionX = CONV_TO_GTE(pActor->position.vx);
    positionZ = CONV_TO_GTE(pActor->position.vz);
    delta.x = x - positionX;
    delta.y = 0;
    delta.z = z - positionZ;
    distance = FieldGetVec2Magnitude(delta.x, delta.z);
    pActor->scriptFlags.flags |= 0x400000;
    if (magnitude >= distance) {
arrived:
        if (!(pActor->scriptFlags.flags & 0x8000)) {
            if (direction == FIELD_WALK_DIRECTION_NONE) {
                pActor->rotation.vy = pActor->rotation.vx = (u_short)pActor->rotation.vy | 0x8000;
            } else {
                pActor->rotation.vy = pActor->rotation.vx = g_FieldAngleToDirectionLUT[direction] | 0x8000;
            }
        } else {
            pActor->rotation.vy = pActor->rotation.vx = (u_short)pActor->lockedRotationY | 0x8000;
        }
        pActor->position.vx = x << 16;
        pActor->position.vz = z << 16;
        pActor->stuckFrameCount = 0;
        pActor->scriptFlags.flags &= ~0x02200800;
        return 0;
    }

    if (pActor->prevPosition.x == CONV_TO_GTE(pActor->position.vx)
        && pActor->prevPosition.y == CONV_TO_GTE(pActor->position.vy)
        && pActor->prevPosition.z == CONV_TO_GTE(pActor->position.vz)) {
        pActor->stuckFrameCount++;
    } else {
        pActor->stuckFrameCount = 0;
    }
    walkRotation = FieldGetVec2Angle(&delta);
    pActor->rotation.vx = walkRotation;
    pActor->rotation.vy = walkRotation;

    // Stuck for too long: take the step that is left, then settle on the target
    if ((short)pActor->stuckFrameCount >= FIELD_WALK_STUCK_FRAME_LIMIT || g_FieldWalkAbortCount != 0) {
        pCurActor = g_FieldScriptVMCurActor;
        prevActorIndex = g_FieldCurActorIndex;
        g_FieldScriptVMCurActor = pActor;
        g_FieldCurActorIndex = g_FieldPartyActorSlots[actorSlotId];
        FieldScriptPlaceActorOnWalkmesh(x, z);
        g_FieldScriptVMCurActor = pCurActor;
        g_FieldCurActorIndex = prevActorIndex;
        goto arrived;
    }
    return -1;
}

void FieldScriptVMForcePlayerWalk(void) {
    g_FieldPlayerWalkForced = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMResetPartyMovement(void) {
    int i;

    g_FieldPlayerWalkForced = 0;
    g_FieldPartyMoveInProgress = 0;
    g_FieldPartyTrailIndices[2] = 0;
    g_FieldPartyTrailIndices[1] = 0;
    g_FieldPartyTrailIndices[0] = 0;
    g_FieldPartyMoveStepRan = 0;

    for (i = 0; i < 32; i++) {
        FieldRecordLeaderTrail(g_PlayerActorIndex);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMMovePartyToLeader(void) {
    ActorData* pActor;
    int x;
    int z;
    int mask;

    pActor = g_FieldActors[g_FieldPartyActorSlots[0]].pActorData;
    x = CONV_TO_GTE(pActor->position.vx);
    z = CONV_TO_GTE(pActor->position.vz);
    mask = FieldWalkPartyActorToPoint(0, x, z, FIELD_WALK_DIRECTION_NONE) == 0;
    if (FieldWalkPartyActorToPoint(1, x, z, FIELD_WALK_DIRECTION_NONE) == 0) {
        mask |= 2;
    }
    if (FieldWalkPartyActorToPoint(2, x, z, FIELD_WALK_DIRECTION_NONE) == 0) {
        mask |= 4;
    }
    g_FieldScriptVMStopFlag = 1;
    if (mask == 7) {
        g_FieldScriptVMCurActor->scriptInstructionPointer++;
        g_FieldPartyMoveInProgress = 0;
        g_FieldWalkAbortCount = 0;
        FieldScriptVMResetActorHistory();
    } else {
        g_FieldPartyMoveInProgress = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer--;
    }
}

void FieldScriptVMResetActorHistory(void) {
    int i;

    g_FieldPartyTrailIndices[2] = 0;
    g_FieldPartyTrailIndices[1] = 0;
    g_FieldPartyTrailIndices[0] = 0;
    g_FieldPartyMoveStepRan = 0;

    for (i = 0; i < 32; i++) {
        FieldRecordLeaderTrail(g_PlayerActorIndex);
    }
}

void FieldScriptVMMovePartyToTargets(void) {
    ActorData* pActor;
    short rotation;
    int i;
    int mask;

    if (FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0xD)) == 0x7FFF) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 0x14;
        g_FieldPartyMoveStepRan = 1;

        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_FieldPartyActorSlots[i] != ACTOR_ID_INVALID) {
                pActor = g_FieldActors[g_FieldPartyActorSlots[i]].pActorData;
                rotation = pActor->rotation.vy | ~0x7FFF;
                pActor->rotation.vx = rotation;
                pActor->rotation.vy = rotation;
            }
        }
    } else {
        mask = FieldWalkPartyActorToPoint(
                   0,
                   FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0xD)),
                   FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xD)),
                   FieldScriptVMGetArgument(0xE)
               ) == 0;
        if (FieldWalkPartyActorToPoint(
                1,
                FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xD)),
                FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xD)),
                FieldScriptVMGetArgument(0x10)
            ) == 0) {
            mask |= 2;
        }
        if (FieldWalkPartyActorToPoint(
                2,
                FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xD)),
                FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0xD)),
                FieldScriptVMGetArgument(0x12)
            ) == 0) {
            mask |= 4;
        }
        g_FieldScriptVMStopFlag = 1;
        if (mask == 7) {
            g_FieldWalkAbortCount = 0;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 0x14;
            g_FieldPartyMoveInProgress = 0;
        } else {
            g_FieldPartyMoveInProgress = 1;
            g_FieldScriptVMCurActor->scriptInstructionPointer--;
        }
        g_FieldPartyMoveStepRan = 1;
    }
}

void FieldScriptWriteSceneScreenZ(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_Scene.sceneScrZ);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetSceneScreenZInterpolation(void) {
    int screenZ = FieldScriptVMGetArgument(1);
    int duration = FieldScriptVMGetArgument(3);

    FieldSceneStartScreenZInterpolation(screenZ, duration);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldSceneStartSceneAngleInterpolation(int direction, int duration) {
    int cameraDirection = FieldGetCameraDirection() & 0xFFFF;

    if (duration == 0) {
        g_FieldCameraSnapFrames += FIELD_CAMERA_SNAP_FRAME_COUNT;
        duration = 1;
    }
    g_Scene.sceneAngleStep = (g_FieldCameraDirectionDelta[cameraDirection * NUM_8DIR_MOVEMENT_DIRECTIONS + direction] * 0x2000000) / duration;
    g_Scene.sceneAngleFrames = duration;
    g_Scene.sceneAngleYTarget = ((direction + 4) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) << 9;
}

void FieldSceneStartSceneAngleRotation(int direction, int duration) {
    if (duration == 0) {
        g_FieldCameraSnapFrames += FIELD_CAMERA_SNAP_FRAME_COUNT;
        duration = 1;
    }
    if (direction == 0) {
        g_Scene.sceneAngleStep = 0x2000000 / duration;
        g_Scene.sceneAngleYTarget += 0x200;
    } else {
        g_Scene.sceneAngleStep = -0x2000000 / duration;
        g_Scene.sceneAngleYTarget -= 0x200;
    }
    g_Scene.sceneAngleFrames = duration;
}

void FieldScriptVMStartSceneAngleRotation(void) {
    if (g_Scene.sceneAngleFrames == 0) {
        FieldSceneStartSceneAngleRotation(0, FieldScriptVMGetArgument(1));
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptVMStartSceneAngleRotation2(void) {
    if (g_Scene.sceneAngleFrames == 0) {
        FieldSceneStartSceneAngleRotation(0, FieldScriptVMGetArgument(1));
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptSetSceneAngleInterpolation(void) {
    int direction = FieldScriptVMGetArgument(1);
    int duration = FieldScriptVMGetArgument(3);

    if (g_FieldEntryRoutineFinished == 0) {
        u_char angle = (direction + 4) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS;

        g_Scene.sceneAngle.vy = angle << 9;
        g_Scene.sceneAngleYTarget = angle << 9;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else if (g_Scene.sceneAngleFrames == 0) {
        FieldSceneStartSceneAngleInterpolation(direction, duration);
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptSaveCameraState(void) {
    if (g_Scene.sceneAngleFrames == 0) {
        g_Scene.savedCameraDirection = FieldGetCameraDirection();
        g_Scene.savedSceneScrZ = g_Scene.sceneScrZ;
        g_Scene.savedSceneDIP = g_Scene.sceneDIP;
        g_FieldScriptVMCurActor->scriptInstructionPointer++;
    }
}

void FieldScriptRestoreCameraState(void) {
    if (g_Scene.sceneAngleFrames == 0) {
        FieldSceneStartSceneAngleInterpolation(g_Scene.savedCameraDirection, FIELD_CAMERA_RESTORE_FRAME_COUNT);
        FieldSceneStartScreenZInterpolation(g_Scene.savedSceneScrZ, FIELD_CAMERA_RESTORE_FRAME_COUNT);
        FieldSceneStartDIPInterpolation(g_Scene.savedSceneDIP, FIELD_CAMERA_RESTORE_FRAME_COUNT);
        g_FieldScriptVMCurActor->scriptInstructionPointer++;
    }
}

void FieldScriptSetSceneProjection(void) {
    int direction;
    int angle;
    int screenZ;

    g_Scene.sceneDIP = FieldScriptVMGetArgument(3);
    direction = (FieldScriptVMGetArgument(1) + 4) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS;
    angle = (g_Scene.sceneAngle.vy = direction << 9);
    g_Scene.sceneAngleYTarget = angle;
    angle = angle << 16;
    g_Scene.sceneAngleCurrent = angle;
    screenZ = FieldScriptVMGetArgument(5);
    g_Scene.sceneScrZ = screenZ;
    SetGeomScreen(screenZ);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}
