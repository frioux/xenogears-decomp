#include "common.h"
#include "main/game.h"
#include "system/math.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/camera.h"
#include "field/script_vm.h"
#include "field/text_box.h"

extern FieldActor* g_FieldScriptVMCurFieldActor;
extern s32 g_FieldCurActorIndex;
extern s32 g_PlayerActorIndex;
// .rodata
// Debug string for the variable print in FieldScriptVMHandlerDebugPrintVariable. Sized to the 0x14 bytes
// splat assigned this unit's rodata subsegment, so the next unit's rodata still
// starts at 0x240.
const char g_StrFieldDebugVariableFormat[0x14] = "DEB=%xh %d \n";

extern SVECTOR g_FieldScreenShakeStep;
extern u8 g_FieldScreenShakeMode;


void FieldScriptVMHandlerStopVM(void) {
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptFadeOut(void) {
    int duration;
    
    FieldFadeInitializePrimitives(0);
    duration = FieldScriptVMGetArgument(1);
    FieldFadeToBlack(duration);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptFadeIn(void) {
    int duration = FieldScriptVMGetArgument(1);
    FieldFadeToWhite(duration);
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

    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 2;
    pActorData = g_FieldActors[SCRIPT_READ_U8_REL(1)].pActorData;
    g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(pActorData->position.vx);
    g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(pActorData->position.vz);
    g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(pActorData->position.vy);
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 == 0xFFFF) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = FieldScriptVMGetArgument(5);
    }
    if (FieldScriptVMStepActorMove(FieldScriptVMGetArgument(5)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
    }
}

void FieldScriptVMHandlerMoveToActorUnbounded(void) {
    ActorData* pActorData;

    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 2;
    pActorData = g_FieldActors[SCRIPT_READ_U8_REL(1)].pActorData;
    g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(pActorData->position.vx);
    g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(pActorData->position.vz);
    g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(pActorData->position.vy);
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = 0xFFFF;
    if (FieldScriptVMStepActorMove(0xFFFF) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    }
}

void FieldScriptVMHandlerMoveByOffset(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 == 0) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 1;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 == 0xFFFF) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = FieldScriptVMGetArgument(8);
    }
    if (FieldScriptVMStepActorMove(FieldScriptVMGetArgument(8)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
    }
}

void FieldScriptVMHandlerMoveByOffsetUnbounded(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 == 0) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 1;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = 0xFFFF;
    if (FieldScriptVMStepActorMove(0xFFFF) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    }
}

void FieldScriptVMHandlerMoveInDirection(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 == 0) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 3;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 == 0xFFFF) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = FieldScriptVMGetArgument(5);
    }
    if (FieldScriptVMStepActorMove(FieldScriptVMGetArgument(5)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    }
}

void FieldScriptVMHandlerContinueMovement(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 == 0xFFFF) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = FieldScriptVMGetArgument(8);
    }
    if (FieldScriptVMStepActorMove(FieldScriptVMGetArgument(8)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
    }
}

void FieldScriptVMHandlerContinueMovementUnbounded(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = 0xFFFF;
    if (FieldScriptVMStepActorMove(0xFFFF) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    }
}

int FieldScriptVMStepActorMove(int arg0) {
    FieldActor* pFieldActor;
    ActorData* pActorData;
    ActorData* pTargetActor;
    SpriteData* pSpriteData;
    VECTOR unused; // never referenced: it is what makes the frame 0x88
    VECTOR delta;
    VECTOR normal;
    VECTOR move;
    s32 depth;
    s32 magnitude;
    s32 distance;
    s32 curX;
    s32 curY;
    s32 curZ;
    s32 angle;
    s32 rotationAngle;
    ActorData* pTailActor;
    s32 state = -1;
    s32 y = 0;
    s32 z = 0;
    s32 x = 0;
    s32 radius = 0;

    pFieldActor = g_FieldActors;
    pActorData = pFieldActor[g_FieldCurActorIndex].pActorData;
    pSpriteData = pFieldActor[g_FieldCurActorIndex].pSpriteData;
    if (pActorData->flags & 0x2000) {
        pSpriteData->moveSpeed = 0x8000000 / g_FieldScriptVMCurActor->moveSpeed;
    } else {
        pSpriteData->moveSpeed = 0x4000000 / g_FieldScriptVMCurActor->moveSpeed;
    }
    magnitude = FieldGetVec1Magnitude(pSpriteData->moveSpeed >> 15) + 1;
    radius = 0; // a declaration initialiser would put this zero in the prologue


    switch (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17) {
    case 0:
        x = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5));
        z = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
        y = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(5));
        break;

    case 1:
        x = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5)) + g_FieldScriptVMCurActor->moveStep.vx;
        z = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5)) + g_FieldScriptVMCurActor->moveStep.vz;
        y = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(5)) + g_FieldScriptVMCurActor->moveStep.vy;
        break;

    case 2:
        if (FieldScriptVMGetActorIndex(1) == ACTOR_ID_INVALID) {
            return 0;
        }
        pTargetActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        radius = FieldGetVec1Magnitude(pTargetActor->solidRange + g_FieldScriptVMCurActor->solidRange);
        x = g_FieldScriptVMCurActor->moveStep.vx;
        z = g_FieldScriptVMCurActor->moveStep.vz;
        y = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(4));
        break;

    case 3:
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
    depth = pSpriteData->moveSpeed >> 8;
    move.vx = -((normal.vx * depth) >> 4);
    move.vy = -((normal.vy * depth) >> 4);
    move.vz = -((normal.vz * depth) >> 4);
    g_FieldScriptVMCurActor->move.vx = move.vx;
    g_FieldScriptVMCurActor->move.vy = move.vy;
    g_FieldScriptVMCurActor->move.vz = move.vz;
    g_FieldScriptVMCurActor->move.vy = 0;
    distance = FieldGetVec3Magnitude(x - curX, y - curY, z - curZ);
    if (((s16*)&g_FieldScriptVMCurActor->move.vx)[1] == 0
        && ((s16*)&g_FieldScriptVMCurActor->move.vz)[1] == 0) {
        state = 0;
    }
    pTailActor = g_FieldScriptVMCurActor;
    pTailActor->scriptFlags.flags |= 0x400000;

    if (pTailActor->scripts[pTailActor->curScriptIndex].flags_0 == 0
        || magnitude + radius >= distance) {
        if (state == -1) {
            if (arg0 != 0) {
                u_short rotation;

                if (!(pTailActor->scriptFlags.flags & 0x8000)) {
                    rotation = (u_short)pTailActor->rotation.vy | 0x8000;
                } else {
                    rotation = (u_short)pTailActor->lockedRotationY | 0x8000;
                }
                pTailActor->rotation.vx = rotation;
                pTailActor->rotation.vy = rotation;
            } else {
                rotationAngle = FieldGetVec2Angle((IVEC3*)&move) | 0x8000;
                g_FieldScriptVMCurActor->rotation.vx = rotationAngle;
                g_FieldScriptVMCurActor->rotation.vy = rotationAngle;
            }
        }
        g_FieldScriptVMCurActor->scriptYPos = (g_FieldScriptVMCurActor->position.vy + move.vy) >> 16;
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 0;
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = 0xFFFF;
        return 0;
    }
    if (state == -1) {
        rotationAngle = FieldGetVec2Angle((IVEC3*)&move) | 0x8000;
        g_FieldScriptVMCurActor->rotation.vx = rotationAngle;
        g_FieldScriptVMCurActor->rotation.vy = rotationAngle;
    }
    g_FieldScriptVMCurActor->scriptYPos = (g_FieldScriptVMCurActor->position.vy + move.vy) >> 16;
    g_FieldScriptVMCurActor->scriptFlags.flags |= 0x40000;
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0--;
    g_FieldScriptVMStopFlag = 1;
    return -1;
}

void FieldScriptVMHandlerWalkToActor(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 2;
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 == 0xFFFF) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = FieldScriptVMGetArgument(2);
    }
    if (func_80099AC0(FieldScriptVMGetArgument(2)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
    }
}

void FieldScriptVMHandlerWalkToActorUnbounded(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 2;
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = 0xFFFF;
    if (func_80099AC0(0xFFFF) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    }
}

void FieldScriptVMHandlerWalkInDirection(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 == 0) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 3;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 == 0xFFFF) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = FieldScriptVMGetArgument(3);
    }
    if (func_80099AC0(FieldScriptVMGetArgument(3)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    }
}

void FieldScriptVMHandlerWalkByOffset(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 == 0) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 1;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 == 0xFFFF) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = FieldScriptVMGetArgument(6);
    }
    if (func_80099AC0(FieldScriptVMGetArgument(6)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    }
}

void FieldScriptVMHandlerWalkByOffsetUnbounded(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 == 0) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 1;
        g_FieldScriptVMCurActor->moveStep.vx = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx);
        g_FieldScriptVMCurActor->moveStep.vy = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
        g_FieldScriptVMCurActor->moveStep.vz = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz);
    }
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = 0xFFFF;
    if (func_80099AC0(0xFFFF) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
    }
}

void FieldScriptVMHandlerWalkToPosition(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 0;
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 == 0xFFFF) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = FieldScriptVMGetArgument(6);
    }
    if (func_80099AC0(FieldScriptVMGetArgument(6)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    }
}

void func_800984EC(void) {
    u_short* pIp;

    g_FieldScreenShakeStep.vx = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(7));
    g_FieldScreenShakeStep.vy = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(7));
    g_FieldScreenShakeStep.vz = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(7));
    g_FieldScreenShakeMode |= 0x80;
    pIp = &g_FieldScriptVMCurActor->scriptInstructionPointer;
    *pIp += 8;
}


void FieldScriptVMHandlerDebugPrintVariable(void) {
    if (g_FieldSystemMode == 0) {
        int nValue = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(1) & 0xFFFF);

        func_800379C8(g_StrFieldDebugVariableFormat, nValue, nValue);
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
        // gcc otherwise hoists the `li a0,2` above the branch, emptying the jal delay slot
        do {
            pActorData = g_FieldActors[actorIndex].pActorData;
        } while (0);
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
    g_FieldScriptVMCurActor->scriptFlags.flags |= 0x10000;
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
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = 0xFFFF;
    FieldScriptVMHandlerMoveActorAtSpeed(0);
}

void FieldScriptVMHandlerMoveActorAtSpeedWithFrameCount(void) {
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 == 0xFFFF) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = FieldScriptVMGetArgument(0xB);
    }
    FieldScriptVMHandlerMoveActorAtSpeed(1);
}

extern s32 g_FieldCurActorIndex;
extern s32 g_FieldScriptVMStopFlag;

void FieldScriptVMHandlerMoveActorAtSpeed(s32 arg0) {
    IVEC3 prevPosition;
    s16 rotation;
    s32 animationId;
    s32 scriptArg2;
    s32 scriptArg1;
    s32 scriptArg3;
    s32 speed;
    SpriteData* pSprite;
    FieldActor* pFieldActor;
    ActorData *pActorData;

    pFieldActor = g_FieldActors;
    pActorData = pFieldActor[g_FieldCurActorIndex].pActorData;
    pSprite = pFieldActor[g_FieldCurActorIndex].pSpriteData;
    if (pActorData->flags & 0x2000) {
        speed = CONV_TO_GTE(0x8000000 / g_FieldScriptVMCurActor->moveSpeed);
    } else {
        speed = CONV_TO_GTE(0x4000000 / g_FieldScriptVMCurActor->moveSpeed);
    }
    if (speed == 0) {
        speed = 1;
    }
    
    animationId = 1;
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0xX = 1;
    if (SCRIPT_READ_U8_REL(1) == 0) {
        scriptArg1 = CONV_FROM_GTE(FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0x8)));
        scriptArg2 = CONV_FROM_GTE(FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0x8)));
        scriptArg3 = CONV_FROM_GTE(FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0x8)));
        g_FieldScriptVMCurActor->frameCounter = FieldGetVec3Magnitude(
            CONV_TO_GTE(scriptArg1 - g_FieldScriptVMCurActor->position.vx), 
            CONV_TO_GTE(scriptArg3 - g_FieldScriptVMCurActor->position.vy), 
            CONV_TO_GTE(scriptArg2 - g_FieldScriptVMCurActor->position.vz)
        ) / speed;

        if (CONV_FROM_GTE(g_FieldScriptVMCurActor->frameCounter) == 0) {
            g_FieldScriptVMCurActor->frameCounter++;
        }
        
        g_FieldScriptVMCurActor->moveStep.vx = (scriptArg1 - g_FieldScriptVMCurActor->position.vx) / g_FieldScriptVMCurActor->frameCounter;
        g_FieldScriptVMCurActor->moveStep.vy = (scriptArg3 - g_FieldScriptVMCurActor->position.vy) / g_FieldScriptVMCurActor->frameCounter;
        g_FieldScriptVMCurActor->moveStep.vz = (scriptArg2 - g_FieldScriptVMCurActor->position.vz) / g_FieldScriptVMCurActor->frameCounter;
        if (CONV_TO_GTE(scriptArg1) != CONV_TO_GTE(g_FieldScriptVMCurActor->position.vx) || 
            CONV_TO_GTE(scriptArg2) != CONV_TO_GTE(g_FieldScriptVMCurActor->position.vz)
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
        if (g_FieldScriptVMCurActor->frameCounter <= 0 || g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 == 0) {
            g_FieldScriptVMCurActor->scriptInstructionPointer -= 9;
            if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 != 0) {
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
            if (arg0 == 0) {
                g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
            } else {
                g_FieldScriptVMCurActor->scriptInstructionPointer += 0xD;
            }
            g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = 0xFFFF;
        } else {
            g_FieldScriptVMCurActor->position.vx += g_FieldScriptVMCurActor->moveStep.vx;
            g_FieldScriptVMCurActor->position.vz += g_FieldScriptVMCurActor->moveStep.vz;
            g_FieldScriptVMCurActor->position.vy +=  g_FieldScriptVMCurActor->moveStep.vy;
            g_FieldScriptVMCurActor->moveModified.vx = g_FieldScriptVMCurActor->moveStep.vx;
            g_FieldScriptVMCurActor->moveModified.vy = g_FieldScriptVMCurActor->moveStep.vy;
            g_FieldScriptVMCurActor->moveModified.vz = g_FieldScriptVMCurActor->moveStep.vz;
            g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0--;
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
    
    if (g_FieldScriptVMCurActor->animationOverride != 0xFF) {
        animationId = g_FieldScriptVMCurActor->animationOverride;
    }
    
    if (g_FieldScriptVMCurActor->curAnimationId != animationId &&  
        !g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0x18
    ) {
        g_FieldScriptVMCurActor->curAnimationId = animationId;
        FieldSetGearModelAnimationForActor(pSprite, animationId, g_FieldScriptVMCurFieldActor, g_FieldScriptVMCurActor);
    }
    FieldSetSpriteStepFromAngle(pSprite, g_FieldScriptVMCurActor->rotation.vx, g_FieldScriptVMCurFieldActor);
}

extern s16 g_FieldWalkmeshTriCount;

// Fills walkmeshTriIds[0..g_FieldWalkmeshTriCount-2] with the walkmesh triangle the actor stands on
extern int func_8007B1C4(int x, int z, int walkmeshId, SVECTOR* pOut, VECTOR* pNormal);
extern int FieldGetVec2Angle(IVEC3* pVec);
extern long FieldGetVec2Magnitude(long, long);

// Best attempt: 99.24%, 1896 bytes against retail's 1900 (one instruction short), 474 insns,
// frame 0xC0 and the saved set exact, 93 differing lines. All but the walkmesh loop are register
// rotations off one mirrored callee-saved pair (retail keeps frameCount in $s2 and arg3 in $s3;
// gcc 2.7.2 gives arg3=$s2 / frameCount=$s3, and the case-1 xDelta/zDelta pair follows:
// retail $s5/$s4, ours $s3/$s1); the loop's residue is the missing preheader copy, below.
// TWO LEVERS ALREADY BOUGHT (do not re-derive):
// - THE REBUILD-EXIT TAIL STORE ORDER IS SPELLABLE (96.45 -> 97.91): write
//   scriptFlags.flags &= ~0x10000; flags &= ~0x200000; and scriptInstructionPointer += 0xD
//   LAST - gcc emits the last-written statement's group last, which reproduces retail's
//   lw 0/sw 0/lhu 204/sh 204/lw 4/sw 4 order. Any other order rotates the three groups.
// - THE CASE-0xF WALKMESH LOOP COUNTER IS THE walkmesh VARIABLE, not a fresh int i
//   (97.91 -> 97.99): retail reuses $s1 for the loop index and for the tail's walkmesh id,
//   one pseudo with disjoint live ranges. The for(), the while with walkmesh++ at the bottom
//   and the ++ in the header all compile byte-identically.
// THE REMAINING INSTRUCTION IS loop.c NOT HOISTING THE a2 CALL-ARG COPY. Retail has
// addu a2,s1,zero twice - once in the preheader (after addiu s0,sp,0x58) and once in the
// back-edge branch's delay slot - i.e. the 'a2 = walkmesh' copy was moved out of the loop
// head and re-emitted after the biv increment, leaving reorg the walkmeshTriIds store for
// the slot. Form a (this body) keeps one copy at the loop head, so reorg sinks the sh into
// the slot and the function is 4 bytes short. Rounds 455 MEASURED THE HOIST ITSELF: spelling
// the test 'walkmesh + 1 <= g_FieldWalkmeshTriCount - 1' (or 'walkmesh + 1 < count') makes
// loop.c hoist the copy exactly as retail has it (preheader + back-edge slot, sh back in the
// block) but the extra +1 costs a second addu off the incremented counter and one callee-saved
// register: 98.89%, 1904 bytes / 476 insns, frame 0xB8 instead of retail's 0xC0. The
// '< count' bound variant is retail's exact 1900 bytes at 98.50% but its guard degenerates to
// slt $t1,count / beq instead of addiu -1 / blez and it needs $t1. So the hoist and the
// 3-insn 'slt s1,n-1' test are mutually exclusive under 2.7.2: the +1 is what creates the giv
// loop.c keys on, and with the +1 the test can never be retail's. Also measured dead on this
// body: test 'walkmesh <= count - 2' (97.71 / 1896, no hoist), an empty do-while after the
// flag clears, an empty do-while around the store, splitting the call result into a local,
// and a separate triIndex copy of the loop index (all 97.99 / 1896 / 474). One 3-minute
// permuter run (973 iterations) found only the +1 test above. Presets: gcc-2.7.2-cdk 93.77,
// gcc-2.6.0 92.89, -O3 does not compile.
// ROUND 469 RE-MEASURED all three poles on this body (Default preset):
//   walkmesh < count - 1                  -> 97.99%, 1896 bytes / 474 insns, frame 0xC0 = retail's
//                                            (vars 136 exact), 141 diff lines: the a2 copy sits at the
//                                            loop HEAD so reorg fills the bnez slot with the triIds sh.
//   walkmesh + 1 <= count - 1             -> 98.89%, 1904 / 476, frame 0xB8. Hoist reproduced, +1 addu.
//   walkmesh + 1 < g_FieldWalkmeshTriCount -> 98.50%, retail's EXACT 1900 / 475, frame 0xB8 (vars 128
//                                            vs retail's 136), 148 diff lines. This form drops the
//                                            '-1' so the size is right, but the preheader guard becomes
//                                            li t1,1 / lh / slt t1,count / beq and steals $v0, so the
//                                            switch root's li v0,1 moves to $t1 and cascades.
// So the giv that buys retail's a2 hoist always costs the $v0/$t1 constant: the hoist and retail's
// 'addiu v0,count,-1 / slt v0,s1,v0' test remain mutually exclusive under 2.7.2. A 3-minute permuter run
// this round (644 iters, base=1098 best=657) found only those same two edits (the +1 test and an empty
// if(1){} nudge) plus a VECTOR point/normal declaration swap - nothing new.
// ROUND 482 re-measured the body and the loop's SOURCE FORM, all under Default:
//   while (walkmesh < count - 1) { ...; walkmesh++; }             -> BYTE-IDENTICAL to the `for` form:
//                                                                   97.99 / 1896 / 474, 141 diff lines.
//   if (count - 1 > 0) { walkmesh = 0; do { ... } while (++walkmesh < count - 1); }
//                                                                 -> 97.95 / 1896 / 474, 177 diff lines.
//   for (...; count - 1 >= walkmesh + 1; ...)                     -> 97.66 / 1904 / 476 (the canonical
//                                                                   operand order is the only shape cc1
//                                                                   emits, so the <= form below is the floor).
//   walkmesh + 1 <= count - 1 reconfirmed                        -> 98.89 / 1904 / 476: the preheader
//                                                                   guard (addiu -1 / blez) and the sh's
//                                                                   schedule are retail's, the loop
//                                                                   residual is then ONLY the test - the
//                                                                   giv's addiu v1,s1,1 + slt v0,v0,v1 +
//                                                                   beqz against retail's slt v0,s1,v0 +
//                                                                   bnez. So the a2 hoist is a
//                                                                   sched2/reorg consequence of the
//                                                                   allocator hand-out, not of the loop's
//                                                                   source form; the honest `< count - 1`
//                                                                   body stays the parked one.
// Do not re-brief this as a hand job without a new compiler.
// ROUND 550 re-measured the honest `< count - 1` body: 97.99%, 1896 bytes / 474 insns (retail 1900 / 475),
// frame 0xB8 exact. The whole residual is ONE delay slot: retail keeps 'sh v0,8(v1)' inside the loop body
// and fills the loop-bottom slot with 'addu a2,s1,zero'; cc1 sinks the sh into that slot instead and puts the
// a2 copy at the loop head. Every one of the other 140 diff lines is the s2/s3 frameCount<->arg3 tie that
// follows from it (swapping their declaration order does not move it). Compilers screened this round with
// try_flags.sh, all on this same body: 2.6.0 94.43, 2.7.2-cdk 95.33, 2.7.2-cdk -G0 84.6, 2.7.2 -G0 97.99,
// 2.7.2 -O3 97.99 -> Default -O2 -G8 stays the best, so the park is not a preset question. A store-through-
// local ('value = func_8007B1C4(...); ...walkmeshTriIds[walkmesh] = value;') scores 97.85, same size.
// ROUND 602: the block-boundary lever bites here. Wrapping ONLY the walkmesh-loop's STORE in a
// 'do { ... } while (0);' body pulls the 'sh v0,8(v1)' back out of the loop-bottom branch delay slot
// into the body exactly as retail has it (retail: sh in body, 'addu a2,s1,zero' in the slot), and the
// loop-carried points-pointer increment 'addu s0,s0,8' takes the slot instead: 97.99 -> 98.99%,
// 1896 bytes / 474 insns (retail 1900 / 475), 137 differing lines, frame 0xC0 exact. So the sh
// POSITION was a statement-block question after all, not an allocator consequence - and the one
// instruction still missing is the SAME one the earlier rounds named: the 'a2 = walkmesh' copy sits at
// the loop HEAD in our RTL and retail has it in the latch (preheader + back-edge slot), i.e. loop.c
// reduces it to a mult-1/add-0 giv in retail only. A do-while around the CALL alone with the result in
// a local is 97.44 / 155 lines (worse: it rotates the whole arg setup). The s2/s3 frameCount<->arg3 tie
// follows from the missing instruction.
// ROUND 640 (this lane): re-measured the R602 body -> 98.99% / 1896 bytes / 474 insns, 137 diff lines
// (retail 1900 / 475). The residual is EXACTLY ONE instruction and it is the a2 copy: retail's
// 'addu a2,s1,zero' is a loop giv (init in the preheader at 0x29B34, then RE-EMITTED in the
// loop-back branch's delay slot at 0x29B90), while ours has a single copy at the LOOP HEAD (0x29B34
// is the loop entry, target of the bnez), so the
// loop is 23 insns both ways and only the preheader copy is missing. Every other line agrees.
// ONE PERMUTER RUN (391 iterations, base=488 best=368) found: reusing the case-0/1 zDelta local AS
// walkmesh (same pseudo, different live ranges) -> 99.24% / 1896 / 474, 93 diff lines. Semantically
// identical (zDelta and walkmesh live in different switch arms) and it closes 44 of the register-rotation
// lines, but the missing preheader a2 copy stays: the byte count is what blocks the link, not the score.
// What to try next: force the call's third argument into a pseudo of its OWN so loop.c records it as a
// mult-1/add-0 giv (the round-497 'u8 idx = i' trick needs a width change here, and a 32-bit copy is
// coalesced away). A truncating type on walkmesh itself costs the sll/sra retail does not have.
// ROUND 658 (this lane): re-measured 99.24% / 1896 bytes / 474 insns (retail 1900 / 475), 93 diff
// lines - the file already carried the zDelta/walkmesh-reuse body, so that number is live, not stale.
// NEW MEASUREMENT OF THE MISSING INSTRUCTION: retail's a2 is a loop giv, and the giv's FORM is what
// we cannot reach. Retail = 'move a2,s1' in the PREHEADER (0x29B34) + 'move a2,s1' in the bnez delay
// slot (0x29B90), i.e. init + mult-1/add-0 update, so loop.c reduced the call's third value to the biv.
// Ours = one 'move a2,s1' at the loop HEAD (the bnez target, 0x2330) and 'addiu s0,s0,8' in the slot.
// Two shapes measured dead this round: a SECOND lockstep biv ('for (walkmesh = 0, i = 0; ...;
// walkmesh++, i++)' passing i) puts the copy in the right PLACES (preheader + latch) but as
// 'addiu s2,s2,1' with its own register, i.e. two bivs gcc never combines -> 98.23% / 1904 / 476;
// a copy in the body ('i = walkmesh;' at the loop top, before and after the increment) is coalesced
// away entirely and returns the identical 99.24 / 474. A second permuter run (1047 iterations,
// base=368 best=368, 3 min) found nothing, so this is not a spelling the permuter can reach.
// What to try next: a second pseudo that survives coalescing (different width or a use that makes it
// live separately) so loop.c turns it into a giv instead of a biv; nothing in this unit's C shows one.
// ROUND 678 (this lane): re-measured the live body -> 99.24% / 1896 bytes / 474 insns (retail 1900 / 475),
// so the number in the note above is live, not stale. THREE new measurements:
//  - `walkmesh + 1 < g_FieldWalkmeshTriCount` on THIS (do-while-store) body: 1896 / 474, 98.44%, 145 lines -
//    the do-while store change of round 602 killed the `+1` lever's size match that round 455 measured on
//    the pre-602 body, so the two levers are mutually exclusive here (do not re-derive: it is worse).
//  - `walkmesh + 1 <= g_FieldWalkmeshTriCount - 1` on this body: retail's EXACT 1900 bytes / 475 insns,
//    98.84% / 108 differing lines - it does reproduce the preheader+latch a2 pair, but the `+1` giv takes
//    $t1, the frame goes 0xC0 -> 0xB8 and both case-0 divs read `mflo s3` / `mflo s1` where retail has
//    `mflo a1` / `mflo v1`, i.e. it rotates the whole allocation (round 455/469 said the same of the
//    pre-602 body: exact size is not progress here).
//  - a third permuter run (911 iterations, -j 2, base=368 best=348): reusing `frameCount` as case 1's
//    divisor (`frameCount = speed; frameCount = FieldGetVec2Magnitude(...) / frameCount;`) is 99.28% /
//    1896 / 474, 87 differing lines - a dead-value copy that only lets the divisor keep a register; it
//    closes 6 lines of the case-1 allocation tie and leaves the missing a2 instruction, which is what
//    blocks the link. Not worth carrying in the parked text; one edit reproduces it if anyone continues.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc7", func_80099214);
#else
void func_80099214(void) {
    VECTOR normals[4];
    SVECTOR points[4];
    VECTOR normal;
    VECTOR point;
    SpriteData* pSprite;
    s32 speed;
    s32 frameCount;
    s32 arg1;
    s32 arg2;
    s32 arg3;
    s32 walkmesh;
    s32 value;
    s32 angle;
    s32 xDelta;
    int i;


    pSprite = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    g_FieldScriptVMCurActor->scriptFlags.flags |= 0x10000;
    switch (SCRIPT_READ_U8_REL(1) & 3) {
    case 0:
        frameCount = FieldScriptArgument4(8, SCRIPT_READ_U8_REL(0xA));
walk:
        if (frameCount == 0) {
            frameCount = 1;
        }
        arg1 = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0xA));
        arg2 = FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0xA));
        if ((SCRIPT_READ_U8_REL(1) & 0x80) == 0) {
            arg3 = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
        } else {
            walkmesh = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
            func_8007B1C4(arg1, arg2, walkmesh, &points[walkmesh], &normals[walkmesh]);
            arg3 = points[walkmesh].vy;
            g_FieldScriptVMCurActor->walkmeshId = walkmesh;
        }
        pSprite->step.y = -((s32)pSprite->gravity * frameCount / 2);
        pSprite->step.y += ((arg3 << 16) - g_FieldScriptVMCurActor->position.vy) / frameCount;
        xDelta = ((arg1 << 16) - g_FieldScriptVMCurActor->position.vx) / (frameCount + 1);
        walkmesh = ((arg2 << 16) - g_FieldScriptVMCurActor->position.vz) / (frameCount + 1);
        g_FieldScriptVMCurActor->moveStep.vy = 0;
        g_FieldScriptVMCurActor->moveFrameTotal = frameCount;
        g_FieldScriptVMCurActor->frameCounter = 0;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
        g_FieldScriptVMCurActor->moveStep.vx = xDelta;
        g_FieldScriptVMCurActor->moveStep.vz = walkmesh;
        break;
    case 1:
        arg1 = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0xA));
        arg2 = FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0xA));
        xDelta = (arg1 << 16) - g_FieldScriptVMCurActor->position.vx;
        walkmesh = (arg2 << 16) - g_FieldScriptVMCurActor->position.vz;
        speed = FieldScriptArgument4(8, SCRIPT_READ_U8_REL(0xA));
        frameCount = FieldGetVec2Magnitude(xDelta >> 16, walkmesh >> 16) / speed;
        goto walk;
    case 2:
        FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0xA));
        FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0xA));
        arg3 = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
        value = -FieldScriptArgument4(8, SCRIPT_READ_U8_REL(0xA));
        speed = value * 2;
        xDelta = (arg3 << 16) - g_FieldScriptVMCurActor->position.vy;
        pSprite->step.y = -CONV_FROM_GTE(SquareRoot0(((s16*)&pSprite->gravity)[1] * speed));
        SquareRoot0(value);
        frameCount = SquareRoot0(abs(value - (xDelta >> 16)));
        if (frameCount < 0) {
            frameCount = -frameCount;
        }
        goto walk;
    case 3:
        if (SCRIPT_READ_U8_REL(1) == 0xF) {
            for (walkmesh = 0; walkmesh < g_FieldWalkmeshTriCount - 1; walkmesh++) {
                do {
                    g_FieldScriptVMCurActor->walkmeshTriIds[walkmesh] = func_8007B1C4(
                        ((s16*)&g_FieldScriptVMCurActor->position)[1],
                        ((s16*)&g_FieldScriptVMCurActor->position)[5],
                        walkmesh, &points[walkmesh], &normals[walkmesh]);
                } while (0);
            }
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x10000;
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
                if ((g_FieldScriptVMCurActor->scriptFlags.flags & 0x8000) == 0) {
                    angle = FieldGetVec2Angle((IVEC3*)&g_FieldScriptVMCurActor->moveStep) | 0x8000;
                    g_FieldScriptVMCurActor->rotation.vx = angle;
                    g_FieldScriptVMCurActor->rotation.vy = angle;
                }
            }
        } else {
            g_FieldScriptVMCurActor->scriptInstructionPointer -= 0xB;
            arg1 = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(0xA));
            arg2 = FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0xA));
            if ((SCRIPT_READ_U8_REL(1) & 0x80) != 0) {
                walkmesh = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
                g_FieldScriptVMCurActor->walkmeshTriIds[walkmesh] =
                    func_8007B1C4(arg1, arg2, walkmesh, &points[walkmesh], &normals[walkmesh]);
                arg3 = points[walkmesh].vy;
            } else {
                arg3 = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
            }
            pSprite->step.y = 0;
            g_FieldScriptVMCurActor->position.vx = arg1 << 16;
            g_FieldScriptVMCurActor->position.vy = arg3 << 16;
            g_FieldScriptVMCurActor->position.vz = arg2 << 16;
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x10000;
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
#endif
















void FieldScriptVMHandlerWalkToPositionUnbounded(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x17 = 0;
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0 = 0xFFFF;
    if (func_80099AC0(0xFFFF) == 0) {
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

