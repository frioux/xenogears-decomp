#include "common.h"
#include "main/game.h"
#include "system/math.h"
#include "field/main.h"
#include "field/camera.h"
#include "field/actor.h"
#include "field/script_vm.h"
#include "field/world.h"
#include "field/state.h"
#include "psyq/libgte.h"

// Bits of the first argument byte of a camera-movement script instruction: the
// low nibble selects which of the four movement vectors is started, the high bit
// snaps the current camera to the movement's starting point.
#define FIELD_CAMERA_MOVEMENT_TYPE_MASK 0x0F
#define FIELD_CAMERA_MOVEMENT_SNAP_BIT 0x80

// The camera movement vector a movement-parameter instruction addresses
#define FIELD_CAMERA_PARAM_AT_FROM 0
#define FIELD_CAMERA_PARAM_AT_TO 1
#define FIELD_CAMERA_PARAM_EYE_FROM 2
#define FIELD_CAMERA_PARAM_EYE_TO 3

// Movement types (the mask above): the vector that moves, and whether its argument
// is a duration or a speed
#define FIELD_CAMERA_MOVEMENT_AT_DURATION 0
#define FIELD_CAMERA_MOVEMENT_EYE_DURATION 1
#define FIELD_CAMERA_MOVEMENT_AT_SPEED 2
#define FIELD_CAMERA_MOVEMENT_EYE_SPEED 3

#define FIELD_CAMERA_MODE_DOLLY 2 // g_FieldCameraMode: the dolly camera
#define FIELD_CAMERA_SNAP_FRAME_COUNT 2 // frames the camera snaps for
// The at/eye step distance an interpolation mode starts with
#define FIELD_CAMERA_STEP_DISTANCE_DEFAULT 12

void FieldScriptWaitForCameraMovement(void) {
    int targetFlags;
    int camMovementFlags;
    
    targetFlags = FieldScriptVMGetArgument(1);
    camMovementFlags = FIELD_CAMERA_AT_MOVEMENT_ACTIVE | FIELD_CAMERA_EYE_MOVEMENT_ACTIVE;
    
    // Is camera target movement done?
    if (g_CamAtMovementDuration == 0) {
        camMovementFlags &= ~FIELD_CAMERA_AT_MOVEMENT_ACTIVE;
    }
    
    // Is camera position movement done?
    if (g_CamEyeMovementDuration == 0) {
        camMovementFlags &= FIELD_CAMERA_AT_MOVEMENT_ACTIVE;
    }
    
    g_FieldScriptVMStopFlag = 1;

    // Advance instruction pointer only when certain camera movements are done
    if (!(camMovementFlags & targetFlags)) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    }
}

void FieldScriptSetSceneAngleY(void) {
    s16 angleY;

    angleY = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(3));
    g_Scene.sceneAngle.vy = angleY;
    g_Scene.sceneAngleYTarget = angleY;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptInitializeCameraFromScene(void) {
    g_FieldScriptedCamera.circleScale = 0x1000;
    g_FieldScriptedCamera.angleY = g_Scene.sceneAngle.vy;
    g_FieldScriptedCamera.dip = g_Scene.sceneDIP;
    g_FieldScriptedCamera.distance = ((s32)g_Scene.sceneScrZ * g_Scene.sceneScale) >> 12;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptEnterScriptedCamera(void) {
    g_FieldCameraMode = 1;
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
    g_FieldScriptedCamera.circleScale = 0x1000;
    g_CamInterpolation.atStepDistance = FIELD_CAMERA_STEP_DISTANCE_DEFAULT;
    g_CamInterpolation.eyeStepDistance = FIELD_CAMERA_STEP_DISTANCE_DEFAULT;
    g_FieldScriptedCamera.distance = ((s32)g_Scene.sceneScrZ * g_Scene.sceneScale) >> 12;
    g_Scene.flags |= 0x8000;
    g_FieldScriptedCamera.angleY = g_Scene.sceneAngle.vy;
    g_FieldScriptedCamera.dip = g_Scene.sceneDIP;
}

void FieldScriptExitScriptedCamera(void) {
    s32 value;
    s16* pMode;

    pMode = &g_FieldCameraMode;
    switch (*pMode) {
    case 0:
        g_Scene.flags &= 0x7FFF;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
        return;
    case 1:
        value = FieldScriptVMGetArgument(1);
        if (value == 0) {
            *pMode = 0;
            g_Scene.flags &= 0x7FFF;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
            g_FieldCameraSnapFrames = FIELD_CAMERA_SNAP_FRAME_COUNT;
        } else {
            *pMode = FIELD_CAMERA_MODE_DOLLY;
            g_CamInterpolation.atStepDistance = value;
            g_CamInterpolation.eyeStepDistance = value;
        }
        break;
    case FIELD_CAMERA_MODE_DOLLY:
        return;
    default:
        return;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetCameraInterpolationStep(void) {
    g_CamInterpolation.atStepDistance = FieldScriptVMGetArgument(1);
    g_CamInterpolation.eyeStepDistance = FieldScriptVMGetArgument(3);
    
    if (g_CamInterpolation.atStepDistance == 0) {
        g_CamInterpolation.atStepDistance = 1;
    }
    if (g_CamInterpolation.eyeStepDistance == 0) {
        g_CamInterpolation.eyeStepDistance = 1;
    }
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

// Reset initial camera target movement to current camera target
void FieldScriptResetCameraTargetMovement(void) {
    g_CamAtMovementFrom.vx = g_CameraAt2.vx;
    g_CamAtMovementFrom.vy = g_CameraAt2.vy;
    g_CamAtMovementFrom.vz = g_CameraAt2.vz;
    g_FieldScriptMaxInstructionCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptSetCameraTargetMovementFrom(void) {
    g_CamAtMovementFrom.vx = CONV_FROM_GTE(FieldScriptArgument1(ARG(1), SCRIPT_READ_U8_REL(7)));
    g_CamAtMovementFrom.vz = CONV_FROM_GTE(FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7))); 
    g_CamAtMovementFrom.vy = CONV_FROM_GTE(FieldScriptArgument3(ARG(3), SCRIPT_READ_U8_REL(7)));
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

// Set initial camera target movement to position of an actor
void FieldScriptSetCameraTargetMovementDestToActor(void) {
    ActorData* pActor = g_FieldActors[FieldScriptVMGetActorIndexOrDefault(1)].pActorData;
    g_CamAtMovementTo.vx = pActor->position.vx;
    g_CamAtMovementTo.vy = pActor->position.vy;
    g_CamAtMovementTo.vz = pActor->position.vz;  
    g_FieldScriptMaxInstructionCount += 1;    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetCameraTargetMovementDest(void) {
    g_CamAtMovementTo.vx = CONV_FROM_GTE(FieldScriptArgument1(ARG(1), SCRIPT_READ_U8_REL(7)));
    g_CamAtMovementTo.vz = CONV_FROM_GTE(FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7)));
    g_CamAtMovementTo.vy = CONV_FROM_GTE(FieldScriptArgument3(ARG(3), SCRIPT_READ_U8_REL(7)));
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

// Reset initial camera position movement to current camera position
void FieldScriptResetCameraPosMovement(void) {
    g_CamEyeMovementFrom.vx = g_CameraEye2.vx;
    g_CamEyeMovementFrom.vy = g_CameraEye2.vy;
    g_CamEyeMovementFrom.vz = g_CameraEye2.vz;
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptSetCameraPosMovementFrom(void) {
    g_CamEyeMovementFrom.vx = CONV_FROM_GTE(FieldScriptArgument1(ARG(1), SCRIPT_READ_U8_REL(7)));
    g_CamEyeMovementFrom.vz = CONV_FROM_GTE(FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7))); 
    g_CamEyeMovementFrom.vy = CONV_FROM_GTE(FieldScriptArgument3(ARG(3), SCRIPT_READ_U8_REL(7)));
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptSetCameraPosMovementDestToActor(void) {
    ActorData* pActor = g_FieldActors[FieldScriptVMGetActorIndexOrDefault(1)].pActorData;
    g_CamEyeMovementTo.vx = pActor->position.vx;
    g_CamEyeMovementTo.vy = pActor->position.vy;
    g_CamEyeMovementTo.vz = pActor->position.vz;  
    g_FieldScriptMaxInstructionCount += 1;    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetCameraPosMovementDest(void) {
    g_CamEyeMovementTo.vx = CONV_FROM_GTE(FieldScriptArgument1(ARG(1), SCRIPT_READ_U8_REL(7)));
    g_CamEyeMovementTo.vz = CONV_FROM_GTE(FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7)));
    g_CamEyeMovementTo.vy = CONV_FROM_GTE(FieldScriptArgument3(ARG(3), SCRIPT_READ_U8_REL(7)));
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptResetCameraMovements(void) {
    g_CamAtMovementFrom.vx = g_CameraAt2.vx;
    g_CamAtMovementFrom.vy = g_CameraAt2.vy;
    g_CamAtMovementFrom.vz = g_CameraAt2.vz;
    
    g_CamAtMovementTo.vx = g_CameraAt2.vx;
    g_CamAtMovementTo.vy = g_CameraAt2.vy;
    g_CamAtMovementTo.vz = g_CameraAt2.vz;

    g_CamEyeMovementFrom.vx = g_CameraEye2.vx;
    g_CamEyeMovementFrom.vy = g_CameraEye2.vy;
    g_CamEyeMovementFrom.vz = g_CameraEye2.vz;
    
    g_CamEyeMovementTo.vx = g_CameraEye2.vx;
    g_CamEyeMovementTo.vy = g_CameraEye2.vy;
    g_CamEyeMovementTo.vz = g_CameraEye2.vz;
    
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

// Start a camera movement. The low nibble of the first argument byte selects
// which of the four movement vectors is started, the high bit snaps the current
// camera to the movement's starting point.
void FieldScriptStartCameraMovement(void) {
    VECTOR direction;
    VECTOR normalized;
    s16 duration;
    s32 speed;
    s32 distance;
    u8 movementType;

    movementType = SCRIPT_READ_U8_REL(1) & FIELD_CAMERA_MOVEMENT_TYPE_MASK;
    switch (movementType) {
    case FIELD_CAMERA_MOVEMENT_AT_DURATION: {
        s32 offsetVx;
        s32 offsetVy;
        s32 offsetVz;

        duration = FieldScriptVMGetArgument(2);
        g_CamAtMovementDuration = duration;
        if (duration == 0) {
            g_CamAtMovementDuration = duration + 1;
            g_CamInterpolation.atStepDistance = 1;
        }
        offsetVx = (g_CamAtMovementTo.vx - g_CamAtMovementFrom.vx) / g_CamAtMovementDuration;
        offsetVy = (g_CamAtMovementTo.vy - g_CamAtMovementFrom.vy) / g_CamAtMovementDuration;
        offsetVz = (g_CamAtMovementTo.vz - g_CamAtMovementFrom.vz) / g_CamAtMovementDuration;
        g_CamAtMovementCurrent.vx = g_CamAtMovementFrom.vx;
        g_CamAtMovementCurrent.vy = g_CamAtMovementFrom.vy;
        g_CamAtMovementCurrent.vz = g_CamAtMovementFrom.vz;
        g_CamMovementFlags |= FIELD_CAMERA_AT_MOVEMENT_ACTIVE;
        g_CamAtMovementDelta.vx = offsetVx;
        g_CamAtMovementDelta.vy = offsetVy;
        g_CamAtMovementDelta.vz = offsetVz;
        if (SCRIPT_READ_U8_REL(1) & FIELD_CAMERA_MOVEMENT_SNAP_BIT) {
            g_CameraAt.vx = g_CamAtMovementFrom.vx;
            g_CameraAt.vy = g_CamAtMovementFrom.vy;
            g_CameraAt.vz = g_CamAtMovementFrom.vz;
        }
        break;
    }
    case FIELD_CAMERA_MOVEMENT_AT_SPEED: {
        VECTOR* pFrom = &g_CamAtMovementFrom;
        s32 deltaVz;

        direction.vx = CONV_TO_GTE(pFrom->vx - g_CamAtMovementTo.vx);
        direction.vy = CONV_TO_GTE(pFrom->vy - g_CamAtMovementTo.vy);
        direction.vz = CONV_TO_GTE(pFrom->vz - g_CamAtMovementTo.vz);
        VectorNormal(&direction, &normalized);
        distance = FieldGetVec3Magnitude(
            CONV_TO_GTE(pFrom->vx - g_CamAtMovementTo.vx),
            CONV_TO_GTE(pFrom->vy - g_CamAtMovementTo.vy),
            CONV_TO_GTE(pFrom->vz - g_CamAtMovementTo.vz));
        speed = FieldScriptVMGetArgument(2);
        deltaVz = normalized.vz;
        g_CamAtMovementCurrent.vx = pFrom->vx;
        g_CamAtMovementCurrent.vy = pFrom->vy;
        g_CamAtMovementCurrent.vz = pFrom->vz;
        g_CamMovementFlags |= FIELD_CAMERA_AT_MOVEMENT_ACTIVE;
        g_CamAtMovementDelta.vx = -(normalized.vx * speed) << 4;
        g_CamAtMovementDelta.vy = -(normalized.vy * speed) << 4;
        g_CamAtMovementDelta.vz = -(deltaVz * speed) << 4;
        g_CamAtMovementDuration = distance / speed;
        if (SCRIPT_READ_U8_REL(1) & FIELD_CAMERA_MOVEMENT_SNAP_BIT) {
            g_CameraAt.vx = pFrom->vx;
            g_CameraAt.vy = pFrom->vy;
            g_CameraAt.vz = pFrom->vz;
        }
        break;
    }
    case FIELD_CAMERA_MOVEMENT_EYE_SPEED: {
        VECTOR* pFrom = &g_CamEyeMovementFrom;
        s32 deltaVz;

        direction.vx = CONV_TO_GTE(pFrom->vx - g_CamEyeMovementTo.vx);
        direction.vy = CONV_TO_GTE(pFrom->vy - g_CamEyeMovementTo.vy);
        direction.vz = CONV_TO_GTE(pFrom->vz - g_CamEyeMovementTo.vz);
        VectorNormal(&direction, &normalized);
        distance = FieldGetVec3Magnitude(
            CONV_TO_GTE(pFrom->vx - g_CamEyeMovementTo.vx),
            CONV_TO_GTE(pFrom->vy - g_CamEyeMovementTo.vy),
            CONV_TO_GTE(pFrom->vz - g_CamEyeMovementTo.vz));
        speed = FieldScriptVMGetArgument(2);
        deltaVz = normalized.vz;
        g_CamEyeMovementCurrent.vx = pFrom->vx;
        g_CamEyeMovementCurrent.vy = pFrom->vy;
        g_CamEyeMovementCurrent.vz = pFrom->vz;
        g_CamMovementFlags |= FIELD_CAMERA_EYE_MOVEMENT_ACTIVE;
        g_CamEyeMovementDelta.vx = -(normalized.vx * speed) << 4;
        g_CamEyeMovementDelta.vy = -(normalized.vy * speed) << 4;
        g_CamEyeMovementDelta.vz = -(deltaVz * speed) << 4;
        g_CamEyeMovementDuration = distance / speed;
        if (SCRIPT_READ_U8_REL(1) & FIELD_CAMERA_MOVEMENT_SNAP_BIT) {
            g_CameraEye.vx = pFrom->vx;
            g_CameraEye.vy = pFrom->vy;
            g_CameraEye.vz = pFrom->vz;
        }
        break;
    }
    case FIELD_CAMERA_MOVEMENT_EYE_DURATION: {
        s32 eyeOffsetVx;
        s32 eyeOffsetVy;
        s32 eyeOffsetVz;

        duration = FieldScriptVMGetArgument(2);
        g_CamEyeMovementDuration = duration;
        if (duration == 0) {
            g_CamEyeMovementDuration = duration + 1;
            g_CamInterpolation.eyeStepDistance = 1;
        }
        eyeOffsetVx = (g_CamEyeMovementTo.vx - g_CamEyeMovementFrom.vx) / g_CamEyeMovementDuration;
        eyeOffsetVy = (g_CamEyeMovementTo.vy - g_CamEyeMovementFrom.vy) / g_CamEyeMovementDuration;
        eyeOffsetVz = (g_CamEyeMovementTo.vz - g_CamEyeMovementFrom.vz) / g_CamEyeMovementDuration;
        g_CamMovementFlags |= FIELD_CAMERA_EYE_MOVEMENT_ACTIVE;
        g_CamEyeMovementCurrent.vx = g_CamEyeMovementFrom.vx;
        g_CamEyeMovementCurrent.vy = g_CamEyeMovementFrom.vy;
        g_CamEyeMovementCurrent.vz = g_CamEyeMovementFrom.vz;
        g_CamEyeMovementDelta.vx = eyeOffsetVx;
        g_CamEyeMovementDelta.vy = eyeOffsetVy;
        g_CamEyeMovementDelta.vz = eyeOffsetVz;
        if (SCRIPT_READ_U8_REL(1) & FIELD_CAMERA_MOVEMENT_SNAP_BIT) {
            g_CameraEye.vx = g_CamEyeMovementFrom.vx;
            g_CameraEye.vy = g_CamEyeMovementFrom.vy;
            g_CameraEye.vz = g_CamEyeMovementFrom.vz;
        }
        break;
    }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

// Write the current interpolated value
void FieldScriptWriteCurCameraTarget(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), CONV_TO_GTE(g_CameraAt.vx));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), CONV_TO_GTE(g_CameraAt.vz));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), CONV_TO_GTE(g_CameraAt.vy));
    g_FieldScriptMaxInstructionCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

// Write the current interpolated value
void FieldScriptWriteCurCameraPosition(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), CONV_TO_GTE(g_CameraEye.vx));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), CONV_TO_GTE(g_CameraEye.vz));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), CONV_TO_GTE(g_CameraEye.vy));
    g_FieldScriptMaxInstructionCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

// Write the target / desired value
void FieldScriptWriteCameraTweenTarget(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), CONV_TO_GTE(g_CameraAt2.vx));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), CONV_TO_GTE(g_CameraAt2.vz));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), CONV_TO_GTE(g_CameraAt2.vy));
    g_FieldScriptMaxInstructionCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

// Write the target / desired value
void FieldScriptWriteCameraTweenPosition(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), CONV_TO_GTE(g_CameraEye2.vx));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), CONV_TO_GTE(g_CameraEye2.vz));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), CONV_TO_GTE(g_CameraEye2.vy));
    g_FieldScriptMaxInstructionCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptWriteOrSetCameraAngleY(void) {
    if (SCRIPT_READ_U8_REL(3) == 0) {
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_FieldScriptedCamera.angleY);
    } else {
        g_FieldScriptedCamera.angleY = FieldScriptVMGetInstructionArgument(1);
    }
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptWriteOrSetCameraDIP(void) {
    if (SCRIPT_READ_U8_REL(3) == 0) {
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_FieldScriptedCamera.dip);
    } else {
        g_FieldScriptedCamera.dip = FieldScriptVMGetInstructionArgument(1);
    }
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptWriteOrSetCameraDistance(void) {
    if (SCRIPT_READ_U8_REL(3) == 0) {
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_FieldScriptedCamera.distance);
    } else {
        g_FieldScriptedCamera.distance = SCRIPT_IMM_ARG(1);
    }
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptWriteCameraDistanceDipAndAngle(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_FieldScriptedCamera.angleY);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), g_FieldScriptedCamera.dip);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), g_FieldScriptedCamera.distance);
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptWriteCameraMovementDestAnglesAndDistance(void) {
    VECTOR camAtDest;
    VECTOR camEyeDest;
    s32 yaw;
    s32 pitch;
    s32 halfDistance;
    long distance;
    u16 yawAngle;
    int pitchAngle;

    camAtDest.vx = g_CamAtMovementTo.vx;
    camAtDest.vy = g_CamAtMovementTo.vy;
    camAtDest.vz = g_CamAtMovementTo.vz;
    camEyeDest.vx = g_CamEyeMovementTo.vx;
    camEyeDest.vy = g_CamEyeMovementTo.vy;
    camEyeDest.vz = g_CamEyeMovementTo.vz;
    
    // Compute the half distance between the destination camera position and destination
    // camera target of the camera movement
    distance = FieldGetVec3Magnitude(
        CONV_TO_GTE(g_CamEyeMovementTo.vx - g_CamAtMovementTo.vx), 
        CONV_TO_GTE(g_CamEyeMovementTo.vy - g_CamAtMovementTo.vy), 
        CONV_TO_GTE(g_CamEyeMovementTo.vz - g_CamAtMovementTo.vz)
    );
    halfDistance = distance / 2;
    
    g_FieldScriptedCamera.circleScale = 0x1000;

    // Cursed angle math
    yawAngle = ratan2(camAtDest.vz - camEyeDest.vz, camAtDest.vx - camEyeDest.vx);
    yaw = PSX_ANGLE((-yawAngle & 0xFFFF) - PSX_DEGREES(90));

    pitchAngle = -ratan2(
        FieldGetVec2Magnitude(
            CONV_TO_GTE(camEyeDest.vx - camAtDest.vx), 
            CONV_TO_GTE(camEyeDest.vz - camAtDest.vz)
        ), 
        CONV_TO_GTE(camAtDest.vy - camEyeDest.vy)
    );
    pitch = ((pitchAngle * 360) >> 12) + 91;
    
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), yaw);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), pitch);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), halfDistance);
    
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldRotateVectorAroundPointY(VECTOR* pPoint, VECTOR* pCenter, s32 angle) {
    MATRIX matrix;
    VECTOR offset;
    VECTOR rotated;
    SVECTOR rot;

    rot.vx = 0;
    rot.vy = angle;
    rot.vz = 0;
    PushMatrix();
    RotMatrix(&rot, &matrix);
    offset.vx = pCenter->vx - pPoint->vx;
    offset.vy = pCenter->vy - pPoint->vy;
    offset.vz = pCenter->vz - pPoint->vz;
    ApplyMatrixLV(&matrix, &offset, &rotated);
    pPoint->vx = rotated.vx + pCenter->vx;
    pPoint->vz = rotated.vz + pCenter->vz;
    PopMatrix();
}

void FieldScriptWriteRotatedCirclePointFromArgs(void) {
    VECTOR center;
    VECTOR point;
    s32 pitchAngle;
    s32 pitch;
    s32 radius;
    s32 yaw;

    center.vx = CONV_FROM_GTE(FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0xD)));
    center.vz = CONV_FROM_GTE(FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xD)));
    center.vy = CONV_FROM_GTE(FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xD)));
    yaw = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xD));
    pitch = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xD));
    radius = FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0xD));

    // 0xC00 = 270 degrees
    pitchAngle = ((pitch * 0xB60) >> 8) + 0xC00;

    // (number << 5) >> 0x10 is division by 0x800 = 180 degrees
    point.vy = ((-((rsin(pitchAngle) * radius) << 5) >> 0x10) * g_FieldScriptedCamera.circleScale * 0x10) + center.vy;
    point.vz = ((((rcos(pitchAngle) * radius) << 5) >> 0x10) * g_FieldScriptedCamera.circleScale * 0x10) + center.vz;
    point.vx = center.vx;

    FieldRotateVectorAroundPointY(&point, &center, yaw);

    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(7), point.vx >> 0x10);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(8), point.vz >> 0x10);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(9), point.vy >> 0x10);

    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 20;
}

void FieldScriptWriteRotatedCirclePointFromMovement(void) {
    VECTOR center;
    VECTOR point;
    s32 pitchAngle;
    s32 pitch;
    s32 radius;
    s32 yaw;
    u8 centerType;

    centerType = SCRIPT_READ_U8_REL(1);
    switch (centerType) {
    case FIELD_CAMERA_PARAM_AT_FROM:
        center.vx = g_CamAtMovementFrom.vx;
        center.vy = g_CamAtMovementFrom.vy;
        center.vz = g_CamAtMovementFrom.vz;
        break;
    case FIELD_CAMERA_PARAM_AT_TO:
        center.vx = g_CamAtMovementTo.vx;
        center.vy = g_CamAtMovementTo.vy;
        center.vz = g_CamAtMovementTo.vz;
        break;
    case FIELD_CAMERA_PARAM_EYE_FROM:
        center.vx = g_CamEyeMovementFrom.vx;
        center.vy = g_CamEyeMovementFrom.vy;
        center.vz = g_CamEyeMovementFrom.vz;
        break;
    case FIELD_CAMERA_PARAM_EYE_TO:
        center.vx = g_CamEyeMovementTo.vx;
        center.vy = g_CamEyeMovementTo.vy;
        center.vz = g_CamEyeMovementTo.vz;
        break;
    }
    
    yaw = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(8));
    pitch = FieldScriptArgument2(4, SCRIPT_READ_U8_REL(8));
    radius = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(8));
    
    // 0xC00 = 270 degrees
    pitchAngle = ((pitch * 0xB60) >> 8) + 0xC00;

    // (number << 5) >> 0x10 is division by 0x800 = 180 degrees
    point.vy = ((-((rsin(pitchAngle) * radius) << 5) >> 0x10) * g_FieldScriptedCamera.circleScale * 0x10) + center.vy;
    point.vz = ((((rcos(pitchAngle) * radius) << 5) >> 0x10) * g_FieldScriptedCamera.circleScale * 0x10) + center.vz;
    point.vx = center.vx;

    // Rotate difference between center value and the result vector by Y pitchAngle,
    // then we add it to center and set our result vector to it
    FieldRotateVectorAroundPointY(&point, &center, yaw);
    
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(5), point.vx >> 0x10);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(6), point.vz >> 0x10);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(7), point.vy >> 0x10);
    
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 15;
}

void FieldScriptWriteCameraMovementParameter(void) {
    int srcParameter;
    VECTOR movementParam;

    srcParameter = SCRIPT_READ_U8_REL(1);
    switch (srcParameter) { 
        case FIELD_CAMERA_PARAM_AT_FROM:
            movementParam.vx  = g_CamAtMovementFrom.vx;
            movementParam.vy = g_CamAtMovementFrom.vy;
            movementParam.vz = g_CamAtMovementFrom.vz;
            break;
        case FIELD_CAMERA_PARAM_AT_TO:
            movementParam.vx  = g_CamAtMovementTo.vx;
            movementParam.vy = g_CamAtMovementTo.vy;
            movementParam.vz = g_CamAtMovementTo.vz;
            break;
        case FIELD_CAMERA_PARAM_EYE_FROM:
            movementParam.vx  = g_CamEyeMovementFrom.vx;
            movementParam.vy = g_CamEyeMovementFrom.vy;
            movementParam.vz = g_CamEyeMovementFrom.vz;
            break;
        case FIELD_CAMERA_PARAM_EYE_TO:
            movementParam.vx  = g_CamEyeMovementTo.vx;
            movementParam.vy = g_CamEyeMovementTo.vy;
            movementParam.vz = g_CamEyeMovementTo.vz;
            break;
    }
    
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(1), CONV_TO_GTE(movementParam.vx));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(2), CONV_TO_GTE(movementParam.vz));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(3), CONV_TO_GTE(movementParam.vy));

    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptCopyCameraMovementParameter(void) {
    VECTOR parameter;
    u8 srcParameter;
    u8 destParameter;

    srcParameter = SCRIPT_READ_U8_REL(1);
    switch (srcParameter) {
    case FIELD_CAMERA_PARAM_AT_FROM:
        parameter.vx = g_CamAtMovementFrom.vx;
        parameter.vy = g_CamAtMovementFrom.vy;
        parameter.vz = g_CamAtMovementFrom.vz;
        break;
    case FIELD_CAMERA_PARAM_AT_TO:
        parameter.vx = g_CamAtMovementTo.vx;
        parameter.vy = g_CamAtMovementTo.vy;
        parameter.vz = g_CamAtMovementTo.vz;
        break;
    case FIELD_CAMERA_PARAM_EYE_FROM:
        parameter.vx = g_CamEyeMovementFrom.vx;
        parameter.vy = g_CamEyeMovementFrom.vy;
        parameter.vz = g_CamEyeMovementFrom.vz;
        break;
    case FIELD_CAMERA_PARAM_EYE_TO:
        parameter.vx = g_CamEyeMovementTo.vx;
        parameter.vy = g_CamEyeMovementTo.vy;
        parameter.vz = g_CamEyeMovementTo.vz;
        break;
    }
    
    destParameter = SCRIPT_READ_U8_REL(2);
    switch (destParameter) {
    case FIELD_CAMERA_PARAM_AT_FROM:
        g_CamAtMovementFrom.vx = parameter.vx;
        g_CamAtMovementFrom.vy = parameter.vy;
        g_CamAtMovementFrom.vz = parameter.vz;
        break;
    case FIELD_CAMERA_PARAM_AT_TO:
        g_CamAtMovementTo.vx = parameter.vx;
        g_CamAtMovementTo.vy = parameter.vy;
        g_CamAtMovementTo.vz = parameter.vz;
        break;
    case FIELD_CAMERA_PARAM_EYE_FROM:
        g_CamEyeMovementFrom.vx = parameter.vx;
        g_CamEyeMovementFrom.vy = parameter.vy;
        g_CamEyeMovementFrom.vz = parameter.vz;
        break;
    case FIELD_CAMERA_PARAM_EYE_TO:
        g_CamEyeMovementTo.vx = parameter.vx;
        g_CamEyeMovementTo.vy = parameter.vy;
        g_CamEyeMovementTo.vz = parameter.vz;
        break;
    }
    
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}
