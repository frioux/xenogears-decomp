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
#include "field/effects.h"
#include "system/archive.h"
#include "system/font.h"
#include "psyq/libgte.h"

// FieldScriptVMHandlerJumpActor's first byte: how the jump is given in the low
// bits, and a flag for taking the height from a walkmesh layer
#define FIELD_JUMP_TYPE_MASK 0x3
#define FIELD_JUMP_TYPE_FRAMES 0
#define FIELD_JUMP_TYPE_SPEED 1
#define FIELD_JUMP_TYPE_HEIGHT 2
#define FIELD_JUMP_TYPE_STEP 3 // moves the actor along the jump
#define FIELD_JUMP_ON_WALKMESH 0x80

void FieldScriptVMHandlerStopVM(void) {
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptFadeIn(void) {
    int duration;
    
    FieldFadeInitializePrimitives(0);
    duration = FieldScriptVMGetArgument(1);
    FieldFadeIn(duration);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptFadeOut(void) {
    int duration = FieldScriptVMGetArgument(1);
    FieldFadeOut(duration);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerWaitForFileLoad(void) {
    if (ArchiveLoadStagedFileIfChanged(FieldScriptVMGetInstructionArgument(2) & 0xFFFF, SCRIPT_READ_U8_REL(1)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
    }
}

void FieldScriptVMHandlerSkipInstructions(void) {
    g_FieldScriptVMCurActor->scriptInstructionPointer += FieldScriptVMGetArgument(1) * 3 + 3;
}

int FieldGetPlayerActorDirection(void) {
    int halfDirection = PSX_DEGREES(22.5);
    return (PSX_ANGLE_TO_DIRECTION_8(g_FieldActors[g_PlayerActorIndex].pActorData->rotation.vy + halfDirection) + 2) 
        & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS;
}

void FieldScriptVMHandlerMoveToActor(void) {
    ActorData* pActorData;

    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_ACTOR;
    pActorData = g_FieldActors[SCRIPT_READ_U8_REL(1)].pActorData;
    g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(pActorData->position.vx);
    g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(pActorData->position.vz);
    g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(pActorData->position.vy);
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft == FIELD_MOVE_FRAMES_UNSET) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FieldScriptVMGetArgument(5);
    }
    if (FieldScriptVMStepActorMove(FieldScriptVMGetArgument(5)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
    }
}

void FieldScriptVMHandlerMoveToActorUnbounded(void) {
    ActorData* pActorData;

    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_ACTOR;
    pActorData = g_FieldActors[SCRIPT_READ_U8_REL(1)].pActorData;
    g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(pActorData->position.vx);
    g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(pActorData->position.vz);
    g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(pActorData->position.vy);
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
    if (FieldScriptVMStepActorMove(FIELD_MOVE_FRAMES_UNSET) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    }
}

void FieldScriptVMHandlerMoveByOffset(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode == FIELD_MOVE_MODE_POSITION) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_OFFSET;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft == FIELD_MOVE_FRAMES_UNSET) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FieldScriptVMGetArgument(8);
    }
    if (FieldScriptVMStepActorMove(FieldScriptVMGetArgument(8)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
    }
}

void FieldScriptVMHandlerMoveByOffsetUnbounded(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode == FIELD_MOVE_MODE_POSITION) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_OFFSET;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
    if (FieldScriptVMStepActorMove(FIELD_MOVE_FRAMES_UNSET) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    }
}

void FieldScriptVMHandlerMoveInDirection(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode == FIELD_MOVE_MODE_POSITION) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_ANGLE;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft == FIELD_MOVE_FRAMES_UNSET) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FieldScriptVMGetArgument(5);
    }
    if (FieldScriptVMStepActorMove(FieldScriptVMGetArgument(5)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    }
}

void FieldScriptVMHandlerContinueMovement(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft == FIELD_MOVE_FRAMES_UNSET) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FieldScriptVMGetArgument(8);
    }
    if (FieldScriptVMStepActorMove(FieldScriptVMGetArgument(8)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
    }
}

void FieldScriptVMHandlerContinueMovementUnbounded(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
    if (FieldScriptVMStepActorMove(FIELD_MOVE_FRAMES_UNSET) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    }
}

int FieldScriptVMStepActorMove(int frameLimit) {
    FieldActor* pFieldActor;
    ActorData* pActorData;
    ActorData* pTargetActor;
    SpriteData* pSpriteData;
    VECTOR unused; // never referenced: it is what makes the frame 0x88
    VECTOR delta;
    VECTOR normal;
    VECTOR move;
    s32 stepLength;
    s32 magnitude;
    s32 distance;
    s32 curX;
    s32 curY;
    s32 curZ;
    s32 angle;
    s32 rotationAngle;
    ActorData* pActor;
    s32 state = -1;
    s32 y = 0;
    s32 z = 0;
    s32 x = 0;
    s32 radius = 0;

    pFieldActor = g_FieldActors;
    pActorData = pFieldActor[g_FieldCurActorIndex].pActorData;
    pSpriteData = pFieldActor[g_FieldCurActorIndex].pSpriteData;
    if (pActorData->flags & ACTOR_FLAG_GEAR_MODEL) {
        pSpriteData->moveSpeed = 0x8000000 / g_FieldScriptVMCurActor->moveSpeed;
    } else {
        pSpriteData->moveSpeed = 0x4000000 / g_FieldScriptVMCurActor->moveSpeed;
    }
    magnitude = FieldGetVec1Magnitude(pSpriteData->moveSpeed >> 15) + 1;
    radius = 0; // a declaration initialiser would put this zero in the prologue

    switch (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode) {
    case FIELD_MOVE_MODE_POSITION:
        x = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5));
        z = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
        y = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(5));
        break;

    case FIELD_MOVE_MODE_OFFSET:
        x = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5)) + g_FieldScriptVMCurActor->moveStep.vx;
        z = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5)) + g_FieldScriptVMCurActor->moveStep.vz;
        y = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(5)) + g_FieldScriptVMCurActor->moveStep.vy;
        break;

    case FIELD_MOVE_MODE_ACTOR:
        if (FieldScriptVMGetActorIndex(1) == ACTOR_ID_INVALID) {
            return 0;
        }
        pTargetActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        radius = FieldGetVec1Magnitude(pTargetActor->solidRange + g_FieldScriptVMCurActor->solidRange);
        x = g_FieldScriptVMCurActor->moveStep.vx;
        z = g_FieldScriptVMCurActor->moveStep.vz;
        y = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(4));
        break;

    case FIELD_MOVE_MODE_ANGLE:
        angle = FieldScriptVMGetArgument(1) & 0xFFF;
        x = (g_FieldScriptVMCurActor->moveStep.vx + rsin(angle) * 0x20) >> 12;
        z = g_FieldScriptVMCurActor->moveStep.vz + (-(rcos(angle) << 5) >> 12);
        y = g_FieldScriptVMCurActor->moveStep.vy + FieldScriptArgument1(3, SCRIPT_READ_U8_REL(7));
        break;
    }

    curX = ((s16*)&g_FieldScriptVMCurActor->position.vx)[1];
    curZ = ((s16*)&g_FieldScriptVMCurActor->position.vz)[1];
    curY = ((s16*)&g_FieldScriptVMCurActor->position.vy)[1];
    delta.vx = curX - x;
    delta.vy = curY - y;
    delta.vz = curZ - z;
    VectorNormal(&delta, &normal);
    stepLength = pSpriteData->moveSpeed >> 8;
    move.vx = -((normal.vx * stepLength) >> 4);
    move.vy = -((normal.vy * stepLength) >> 4);
    move.vz = -((normal.vz * stepLength) >> 4);
    g_FieldScriptVMCurActor->move.vx = move.vx;
    g_FieldScriptVMCurActor->move.vy = move.vy;
    g_FieldScriptVMCurActor->move.vz = move.vz;
    g_FieldScriptVMCurActor->move.vy = 0;
    distance = FieldGetVec3Magnitude(x - curX, y - curY, z - curZ);
    if (((s16*)&g_FieldScriptVMCurActor->move.vx)[1] == 0
        && ((s16*)&g_FieldScriptVMCurActor->move.vz)[1] == 0) {
        state = 0;
    }
    pActor = g_FieldScriptVMCurActor;
    pActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_AWAITING_LANDING;

    if (pActor->scripts[pActor->curScriptIndex].moveFramesLeft == 0
        || magnitude + radius >= distance) {
        if (state == -1) {
            if (frameLimit != 0) {
                if (!(pActor->scriptFlags.flags & FIELD_SCRIPT_FLAG_ROTATION_LOCKED)) {
                    pActor->rotation.vy = pActor->rotation.vx = (u_short)pActor->rotation.vy | ACTOR_HEADING_STOPPED;
                } else {
                    pActor->rotation.vy = pActor->rotation.vx = (u_short)pActor->lockedRotationY | ACTOR_HEADING_STOPPED;
                }
            } else {
                rotationAngle = FieldGetVec2Angle((IVEC3*)&move) | ACTOR_HEADING_STOPPED;
                g_FieldScriptVMCurActor->rotation.vx = rotationAngle;
                g_FieldScriptVMCurActor->rotation.vy = rotationAngle;
            }
        }
        g_FieldScriptVMCurActor->scriptYPos = (g_FieldScriptVMCurActor->position.vy + move.vy) >> 16;
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_POSITION;
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
        return 0;
    }
    if (state == -1) {
        rotationAngle = FieldGetVec2Angle((IVEC3*)&move) | ACTOR_HEADING_STOPPED;
        g_FieldScriptVMCurActor->rotation.vx = rotationAngle;
        g_FieldScriptVMCurActor->rotation.vy = rotationAngle;
    }
    g_FieldScriptVMCurActor->scriptYPos = (g_FieldScriptVMCurActor->position.vy + move.vy) >> 16;
    g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_SCRIPT_Y_POS;
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft--;
    g_FieldScriptVMStopFlag = 1;
    return -1;
}

void FieldScriptVMHandlerWalkToActor(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_ACTOR;
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft == FIELD_MOVE_FRAMES_UNSET) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FieldScriptVMGetArgument(2);
    }
    if (FieldScriptVMStepActorWalk(FieldScriptVMGetArgument(2)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
    }
}

void FieldScriptVMHandlerWalkToActorUnbounded(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_ACTOR;
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
    if (FieldScriptVMStepActorWalk(FIELD_MOVE_FRAMES_UNSET) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    }
}

void FieldScriptVMHandlerWalkInDirection(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode == FIELD_MOVE_MODE_POSITION) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_ANGLE;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft == FIELD_MOVE_FRAMES_UNSET) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FieldScriptVMGetArgument(3);
    }
    if (FieldScriptVMStepActorWalk(FieldScriptVMGetArgument(3)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    }
}

void FieldScriptVMHandlerWalkByOffset(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode == FIELD_MOVE_MODE_POSITION) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_OFFSET;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft == FIELD_MOVE_FRAMES_UNSET) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FieldScriptVMGetArgument(6);
    }
    if (FieldScriptVMStepActorWalk(FieldScriptVMGetArgument(6)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    }
}

void FieldScriptVMHandlerWalkByOffsetUnbounded(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode == FIELD_MOVE_MODE_POSITION) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_OFFSET;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
    if (FieldScriptVMStepActorWalk(FIELD_MOVE_FRAMES_UNSET) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
    }
}

void FieldScriptVMHandlerWalkToPosition(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_POSITION;
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft == FIELD_MOVE_FRAMES_UNSET) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FieldScriptVMGetArgument(6);
    }
    if (FieldScriptVMStepActorWalk(FieldScriptVMGetArgument(6)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    }
}

void FieldScriptVMHandlerSetScreenShakeSteps(void) {
    g_FieldState.screenShakeStepX = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(7));
    g_FieldState.screenShakeStepZ = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(7));
    g_FieldState.screenShakeStepY = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(7));
    g_FieldScreenShakeMode |= 0x80;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptVMHandlerDebugPrintVariable(void) {
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        int nValue = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(1) & 0xFFFF);

        FontPrintfThunk("DEB=%xh %d \n", nValue, nValue);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerWriteDistance2D(void) {
    s32 x0;
    s32 z0;
    s32 x1;
    s32 z1;
    s32 address;

    x0 = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xB));
    z0 = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xB));
    x1 = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xB));
    z1 = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xB));
    address = SCRIPT_IMM_ARG(1);
    FieldScriptMemoryWriteU16(address, FieldGetVec2Magnitude(x1 - x0, z1 - z0));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xC;
}

void FieldScriptVMHandlerWriteDistance3D(void) {
    s32 x0;
    s32 z0;
    s32 y0;
    s32 x1;
    s32 z1;
    s32 y1;
    s32 address;

    x0 = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xF));
    z0 = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xF));
    y0 = FieldScriptArgument3(7, SCRIPT_READ_U8_REL(0xF));
    x1 = FieldScriptArgument4(9, SCRIPT_READ_U8_REL(0xF));
    z1 = FieldScriptArgument5(0xB, SCRIPT_READ_U8_REL(0xF));
    y1 = FieldScriptArgument5(0xD, SCRIPT_READ_U8_REL(0xF));
    address = SCRIPT_IMM_ARG(1);
    FieldScriptMemoryWriteU16(address, FieldGetVec3Magnitude(x1 - x0, y1 - y0, z1 - z0));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x10;
}

void FieldScriptVMHandlerWriteInterpolatedAngle(void) {
    s32 angle0;
    s32 angle1;
    s32 angle2;
    s32 value;

    angle0 = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(9));
    angle1 = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(9));
    angle2 = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(9));
    value = FieldMathInterpolateAngle(angle0, angle1, angle2);
    FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(1) & 0xFFFF, value);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
}

void FieldScriptVMHandlerWriteActorRotation(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_FieldScriptVMCurActor->rotation.vy & 0xFFF);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerWriteActorRotationByIndex(void) {
    ActorData* pActorData;
    int actorIndex;

    actorIndex = FieldScriptVMGetActorIndex(1);
    if (actorIndex != ACTOR_ID_INVALID) {
        pActorData = g_FieldActors[actorIndex].pActorData;
        FieldScriptMemoryWriteU16(
            FieldScriptVMGetInstructionArgument(2) & 0xFFFF,
            pActorData->rotation.vy & 0xFFF
        );
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptVMHandlerTeleportActor(void) {
    SpriteData* pSpriteData;

    pSpriteData = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_OFF_WALKMESH;
    g_FieldScriptVMCurActor->flags |= 0x200000;
    g_FieldScriptVMCurActor->position.vx = CONV_FROM_GTE(FieldScriptArgument1(1, SCRIPT_READ_U8_REL(7)));
    g_FieldScriptVMCurActor->position.vz = CONV_FROM_GTE(FieldScriptArgument2(3, SCRIPT_READ_U8_REL(7)));
    g_FieldScriptVMCurActor->position.vy = CONV_FROM_GTE(FieldScriptArgument3(5, SCRIPT_READ_U8_REL(7)));
    g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[0] = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
    g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[1] = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
    g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[2] = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    pSpriteData->position.x = g_FieldScriptVMCurActor->position.vx;
    pSpriteData->position.y = g_FieldScriptVMCurActor->position.vy;
    pSpriteData->position.z = g_FieldScriptVMCurActor->position.vz;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptVMHandlerMoveActorAtSpeedUnbounded(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
    FieldScriptVMHandlerMoveActorAtSpeed(0);
}

void FieldScriptVMHandlerMoveActorAtSpeedWithFrameCount(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft == FIELD_MOVE_FRAMES_UNSET) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FieldScriptVMGetArgument(0xB);
    }
    FieldScriptVMHandlerMoveActorAtSpeed(1);
}

void FieldScriptVMHandlerMoveActorAtSpeed(s32 hasFrameCount) {
    IVEC3 prevPosition;
    s16 rotation;
    s32 animationId;
    s32 targetZ;
    s32 targetX;
    s32 targetY;
    s32 speed;
    SpriteData* pSprite;
    FieldActor* pFieldActor;
    ActorData *pActorData;

    pFieldActor = g_FieldActors;
    pActorData = pFieldActor[g_FieldCurActorIndex].pActorData;
    pSprite = pFieldActor[g_FieldCurActorIndex].pSpriteData;
    if (pActorData->flags & ACTOR_FLAG_GEAR_MODEL) {
        speed = CONV_TO_GTE(0x8000000 / g_FieldScriptVMCurActor->moveSpeed);
    } else {
        speed = CONV_TO_GTE(0x4000000 / g_FieldScriptVMCurActor->moveSpeed);
    }
    if (speed == 0) {
        speed = 1;
    }
    
    animationId = 1;
    g_FieldScriptVMCurActor->scriptFlags.fields.isOffWalkmesh = 1;
    if (SCRIPT_READ_U8_REL(1) == 0) {
        targetX = CONV_FROM_GTE(FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0x8)));
        targetZ = CONV_FROM_GTE(FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0x8)));
        targetY = CONV_FROM_GTE(FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0x8)));
        g_FieldScriptVMCurActor->frameCounter = FieldGetVec3Magnitude(
            CONV_TO_GTE(targetX - g_FieldScriptVMCurActor->position.vx), 
            CONV_TO_GTE(targetY - g_FieldScriptVMCurActor->position.vy), 
            CONV_TO_GTE(targetZ - g_FieldScriptVMCurActor->position.vz)
        ) / speed;

        if (CONV_FROM_GTE(g_FieldScriptVMCurActor->frameCounter) == 0) {
            g_FieldScriptVMCurActor->frameCounter++;
        }
        
        g_FieldScriptVMCurActor->moveStep.vx = (targetX - g_FieldScriptVMCurActor->position.vx) / g_FieldScriptVMCurActor->frameCounter;
        g_FieldScriptVMCurActor->moveStep.vy = (targetY - g_FieldScriptVMCurActor->position.vy) / g_FieldScriptVMCurActor->frameCounter;
        g_FieldScriptVMCurActor->moveStep.vz = (targetZ - g_FieldScriptVMCurActor->position.vz) / g_FieldScriptVMCurActor->frameCounter;
        if (CONV_TO_GTE(targetX) != CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx) || 
            CONV_TO_GTE(targetZ) != CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz)
        ) {
            rotation = -ratan2(
                CONV_TO_GTE(g_FieldScriptVMCurActor->moveStep.vz), 
                CONV_TO_GTE(g_FieldScriptVMCurActor->moveStep.vx)
            );
            g_FieldScriptVMCurActor->rotation.vx = rotation;
            g_FieldScriptVMCurActor->rotation.vy = rotation;
        }
        g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
    } else {
        if (g_FieldScriptVMCurActor->frameCounter <= 0 || g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft == 0) {
            g_FieldScriptVMCurActor->scriptInstructionPointer -= 9;
            if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft != 0) {
                prevPosition.x = g_FieldScriptVMCurActor->position.vx;
                prevPosition.y = g_FieldScriptVMCurActor->position.vy;
                prevPosition.z = g_FieldScriptVMCurActor->position.vz;
                g_FieldScriptVMCurActor->position.vx = CONV_FROM_GTE(FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0x8)));
                g_FieldScriptVMCurActor->position.vz = CONV_FROM_GTE(FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0x8)));
                g_FieldScriptVMCurActor->position.vy = CONV_FROM_GTE(FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0x8)));
                g_FieldScriptVMCurActor->moveModified.vx = g_FieldScriptVMCurActor->position.vx - prevPosition.x;
                g_FieldScriptVMCurActor->moveModified.vy = g_FieldScriptVMCurActor->position.vy - prevPosition.y;
                g_FieldScriptVMCurActor->moveModified.vz = g_FieldScriptVMCurActor->position.vz - prevPosition.z;
            }
            animationId = g_FieldScriptVMCurActor->defaultAnimationId;
            if (hasFrameCount == 0) {
                g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
            } else {
                g_FieldScriptVMCurActor->scriptInstructionPointer += 0xD;
            }
            g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
        } else {
            g_FieldScriptVMCurActor->position.vx += g_FieldScriptVMCurActor->moveStep.vx;
            g_FieldScriptVMCurActor->position.vz += g_FieldScriptVMCurActor->moveStep.vz;
            g_FieldScriptVMCurActor->position.vy +=  g_FieldScriptVMCurActor->moveStep.vy;
            g_FieldScriptVMCurActor->moveModified.vx = g_FieldScriptVMCurActor->moveStep.vx;
            g_FieldScriptVMCurActor->moveModified.vy = g_FieldScriptVMCurActor->moveStep.vy;
            g_FieldScriptVMCurActor->moveModified.vz = g_FieldScriptVMCurActor->moveStep.vz;
            g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft--;
            g_FieldScriptVMStopFlag = 1;
        }
        g_FieldScriptVMCurActor->frameCounter--;
        g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[0] = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[1] = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[2] = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
        pSprite->position.x = g_FieldScriptVMCurActor->position.vx;
        pSprite->position.y = g_FieldScriptVMCurActor->position.vy;
        pSprite->position.z = g_FieldScriptVMCurActor->position.vz;
    }
    
    if (g_FieldScriptVMCurActor->animationOverride != FIELD_ANIMATION_OVERRIDE_NONE) {
        animationId = g_FieldScriptVMCurActor->animationOverride;
    }
    
    if (g_FieldScriptVMCurActor->curAnimationId != animationId &&  
        !g_FieldScriptVMCurActor->scriptFlags.fields.isAnimationLocked
    ) {
        g_FieldScriptVMCurActor->curAnimationId = animationId;
        // one argument more than FieldSetActorAnimation takes
        ((void (*)(SpriteData*, int, FieldActor*, ActorData*))FieldSetActorAnimation)(pSprite, animationId, g_FieldScriptVMCurFieldActor, g_FieldScriptVMCurActor);
    }
    FieldSetSpriteStepFromAngle(pSprite, g_FieldScriptVMCurActor->rotation.vx, g_FieldScriptVMCurFieldActor);
}

// Jumps the script actor to a target over a number of frames: the first byte's
// low two bits pick how the duration is given, and case 3 steps the jump
void FieldScriptVMHandlerJumpActor(void) {
    VECTOR normals[4];
    SVECTOR points[4];
    VECTOR normal;
    VECTOR point;
    SpriteData* pSprite;
    s32 doubleNegativeHeight;
    s32 frameCount;
    s32 targetX;
    s32 targetZ;
    s32 targetY;
    s32 walkmesh;
    s32 negativeHeight;
    s32 angle;
    s32 stepX;
    s32 stepZ;

    pSprite = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_OFF_WALKMESH;
    switch (SCRIPT_READ_U8_REL(1) & FIELD_JUMP_TYPE_MASK) {
    case FIELD_JUMP_TYPE_FRAMES:
        frameCount = FieldScriptArgument4(8, SCRIPT_READ_U8_REL(0xA));
launch:
        if (frameCount == 0) {
            frameCount = 1;
        }
        targetX = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0xA));
        targetZ = FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0xA));
        if ((SCRIPT_READ_U8_REL(1) & FIELD_JUMP_ON_WALKMESH) == 0) {
            targetY = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
        } else {
            walkmesh = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
            FieldWalkmeshFindTriangle(targetX, targetZ, walkmesh, &points[walkmesh], &normals[walkmesh]);
            targetY = points[walkmesh].vy;
            g_FieldScriptVMCurActor->walkmeshId = walkmesh;
        }
        pSprite->step.y = -((s32)pSprite->gravity * frameCount / 2);
        pSprite->step.y += ((targetY << 16) - g_FieldScriptVMCurActor->position.vy) / frameCount;
        stepX = ((targetX << 16) - g_FieldScriptVMCurActor->position.vx) / (frameCount + 1);
        stepZ = ((targetZ << 16) - g_FieldScriptVMCurActor->position.vz) / (frameCount + 1);
        g_FieldScriptVMCurActor->moveStep.vy = 0;
        g_FieldScriptVMCurActor->moveFrameTotal = frameCount;
        g_FieldScriptVMCurActor->frameCounter = 0;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
        g_FieldScriptVMCurActor->moveStep.vx = stepX;
        g_FieldScriptVMCurActor->moveStep.vz = stepZ;
        break;
    case FIELD_JUMP_TYPE_SPEED:
        targetX = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0xA));
        targetZ = FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0xA));
        targetX = (targetX << 16) - g_FieldScriptVMCurActor->position.vx;
        targetZ = (targetZ << 16) - g_FieldScriptVMCurActor->position.vz;
        frameCount = FieldScriptArgument4(8, SCRIPT_READ_U8_REL(0xA));
        frameCount = FieldGetVec2Magnitude(targetX >> 16, targetZ >> 16) / frameCount;
        goto launch;
    case FIELD_JUMP_TYPE_HEIGHT:
        FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0xA));
        FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0xA));
        targetY = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
        negativeHeight = -FieldScriptArgument4(8, SCRIPT_READ_U8_REL(0xA));
        doubleNegativeHeight = negativeHeight * 2;
        targetY = (targetY << 16) - g_FieldScriptVMCurActor->position.vy;
        pSprite->step.y = -CONV_FROM_GTE(SquareRoot0(((s16*)&pSprite->gravity)[1] * doubleNegativeHeight));
        SquareRoot0(negativeHeight);
        frameCount = SquareRoot0((angle = negativeHeight - (targetY >> 16)) >= 0 ? angle : -angle);
        if (frameCount < 0) {
            frameCount = -frameCount;
        }
        goto launch;
    case FIELD_JUMP_TYPE_STEP:
        if (SCRIPT_READ_U8_REL(1) == 0xF) {
            for (walkmesh = 0; walkmesh < g_FieldWalkmeshTriCount - 1; walkmesh++) {
                g_FieldScriptVMCurActor->walkmeshTriIds[walkmesh] = FieldWalkmeshFindTriangle(
                    ((s16*)&g_FieldScriptVMCurActor->position)[1],
                    ((s16*)&g_FieldScriptVMCurActor->position)[5],
                    walkmesh, &points[walkmesh], &normals[walkmesh]);
            }
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~FIELD_SCRIPT_FLAG_OFF_WALKMESH;
            g_FieldScriptVMCurActor->flags &= ~0x200000;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;
        }
        if (g_FieldScriptVMCurActor->frameCounter < g_FieldScriptVMCurActor->moveFrameTotal) {
            g_FieldScriptVMCurActor->position.vx += g_FieldScriptVMCurActor->moveStep.vx;
            g_FieldScriptVMCurActor->position.vz += g_FieldScriptVMCurActor->moveStep.vz;
            g_FieldScriptVMCurActor->position.vy += pSprite->step.y;
            pSprite->step.y += pSprite->gravity;
            if (g_FieldScriptVMCurActor->moveStep.vx != 0 || g_FieldScriptVMCurActor->moveStep.vz != 0) {
                if ((g_FieldScriptVMCurActor->scriptFlags.flags & FIELD_SCRIPT_FLAG_ROTATION_LOCKED) == 0) {
                    angle = FieldGetVec2Angle((IVEC3*)&g_FieldScriptVMCurActor->moveStep) | ACTOR_HEADING_STOPPED;
                    g_FieldScriptVMCurActor->rotation.vx = angle;
                    g_FieldScriptVMCurActor->rotation.vy = angle;
                }
            }
        } else {
            g_FieldScriptVMCurActor->scriptInstructionPointer -= 0xB;
            targetX = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0xA));
            targetZ = FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0xA));
            if ((SCRIPT_READ_U8_REL(1) & FIELD_JUMP_ON_WALKMESH) != 0) {
                walkmesh = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
                g_FieldScriptVMCurActor->walkmeshTriIds[walkmesh] =
                    FieldWalkmeshFindTriangle(targetX, targetZ, walkmesh, &points[walkmesh], &normals[walkmesh]);
                targetY = points[walkmesh].vy;
            } else {
                targetY = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
            }
            pSprite->step.y = 0;
            g_FieldScriptVMCurActor->position.vx = targetX << 16;
            g_FieldScriptVMCurActor->position.vy = targetY << 16;
            g_FieldScriptVMCurActor->position.vz = targetZ << 16;
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~FIELD_SCRIPT_FLAG_OFF_WALKMESH;
            g_FieldScriptVMCurActor->flags &= ~0x200000;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 0xD;
        }
        g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[0] = ((s16*)&g_FieldScriptVMCurActor->position)[1];
        g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[1] = ((s16*)&g_FieldScriptVMCurActor->position)[3];
        g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[2] = ((s16*)&g_FieldScriptVMCurActor->position)[5];
        pSprite->position.x = g_FieldScriptVMCurActor->position.vx;
        pSprite->position.y = g_FieldScriptVMCurActor->position.vy;
        pSprite->position.z = g_FieldScriptVMCurActor->position.vz;
        g_FieldScriptVMCurActor->frameCounter++;
        break;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptVMHandlerWalkToPositionUnbounded(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveMode = FIELD_MOVE_MODE_POSITION;
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
    if (FieldScriptVMStepActorWalk(FIELD_MOVE_FRAMES_UNSET) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 0x6;
    }
}

long FieldGetVec3Magnitude(long x, long y, long z) {
    VECTOR vec;
    VECTOR vecSquared;

    vec.vx = x;
    vec.vy = y;
    vec.vz = z;

    Square0(&vec, &vecSquared);
    return SquareRoot0(vecSquared.vx + vecSquared.vy + vecSquared.vz);
}

long FieldGetVec2Magnitude(long x, long y) {
    VECTOR vec;
    VECTOR vecSquared;

    vec.vx = x;
    vec.vy = y;
    vec.vz = 0;
    Square0(&vec, &vecSquared);
    return SquareRoot0(vecSquared.vx + vecSquared.vy);
}

long FieldGetVec1Magnitude(long x) {
    VECTOR vec;
    VECTOR vecSquared;

    vec.vx = x;
    Square0(&vec, &vecSquared);
    return SquareRoot0(vecSquared.vx);
}

