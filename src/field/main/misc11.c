#include "common.h"
#include "main/game.h"
#include "system/math.h"
#include "field/main.h"
#include "system/menu.h"
#include "field/camera.h"
#include "field/actor.h"
#include "field/world.h"
#include "field/state.h"
#include "field/script_vm.h"
#include "field/text_box.h"
#include "field/particles.h"
#include "system/graphics.h"
#include "system/memory.h"
#include "field/stream.h"
#include "field/graphics.h"
#include "psyq/libgte.h"

// An actor script data word holds 12 bits; SetActorDataWord clamps to the maximum
#define FIELD_ACTOR_DATA_WORD_MAX 0xFFF

// Number of steps a stepping actor rotation takes; curDoorStep counts them
#define FIELD_DOOR_STEP_COUNT 31
#define FIELD_DOOR_SOUND 8
// The sound pair the door sound plays on
#define FIELD_DOOR_SOUND_PAIR 3

// Angle each of those steps moves the actor's Y rotation by
#define FIELD_DOOR_STEP_ANGLE 0x20

// g_FieldImageRects/g_FieldImageDestX/g_FieldImageDestY hold this many entries
#define FIELD_IMAGE_SLOT_COUNT 32

// StepActorMoveOn/Off read a direction angle (0..0xFFF) here; these two step
// along Y instead, decreasing / increasing it
#define FIELD_MOVE_DIRECTION_Y_DECREASE 0x1000
#define FIELD_MOVE_DIRECTION_Y_INCREASE 0x1001

// Half of the field angle turn, so adding it points the opposite way

// HandlerChangeMap's map argument when the script does not change the map
#define FIELD_MAP_NUM_NONE 0x7FFF

// HandlerSetFieldEntryState's facing argument when the script gives none, so the
// entry angle follows the scene angle
#define FIELD_ENTRY_ANGLE_NONE 0xFFFF

// Pixels FieldScriptCheckActorOnScreenWithMargin keeps clear at each screen edge, so
// the unsigned range test is (coordinate - MARGIN) < screen extent - 2 * MARGIN + 1
#define FIELD_SCREEN_EDGE_MARGIN 33

// How far in front of the script actor a map exit's walk target lies, and the turn the
// offset map transition adds to the facing
#define FIELD_EXIT_WALK_DISTANCE 40
#define FIELD_EXIT_OFFSET_ANGLE 0x3E0

// FieldScriptVMHandlerRotateActor's operation byte
#define FIELD_SCRIPT_ROTATE_ADD_X 0
#define FIELD_SCRIPT_ROTATE_SUB_X 1
#define FIELD_SCRIPT_ROTATE_ADD_Y 2
#define FIELD_SCRIPT_ROTATE_SUB_Y 3
#define FIELD_SCRIPT_ROTATE_ADD_Z 4
#define FIELD_SCRIPT_ROTATE_SUB_Z 5
// FieldScriptVMHandlerSetCurrentActorRotation's axis byte
#define FIELD_SCRIPT_AXIS_X 0
#define FIELD_SCRIPT_AXIS_Y 1
#define FIELD_SCRIPT_AXIS_Z 2

// An inventory itemId carries the kind of table it indexes in its high byte
#define FIELD_INVENTORY_KIND_ITEM 0
#define FIELD_INVENTORY_KIND_WEAPON 1
#define FIELD_INVENTORY_KIND_ACCESSORY 2
#define FIELD_INVENTORY_KIND_GEAR_WEAPON 3
#define FIELD_INVENTORY_KIND_GEAR_PARTS 4

void FieldScriptVMHandlerSetFog(void) {
    g_FieldFogNearR = FieldScriptVMGetArgument(1);
    g_FieldFogNearG = FieldScriptVMGetArgument(3);
    g_FieldFogNearB = FieldScriptVMGetArgument(5);
    g_FieldFogFarR = FieldScriptVMGetArgument(7);
    g_FieldFogFarG = FieldScriptVMGetArgument(9);
    g_FieldFogFarB = FieldScriptVMGetArgument(0xB);
    g_FieldFogNearDistance = FieldScriptVMGetArgument(0xD);
    g_FieldFogFarDistance = FieldScriptVMGetArgument(0xF);
    g_FieldFogEnabled = TRUE;
    FieldUpdateActorRenderModes();
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x11;
}

void FieldScriptVMHandlerSetScrollLimits(void) {
    g_Scene.scrollLimits[0] = FieldScriptVMGetInstructionArgumentS16(1);
    g_Scene.scrollLimits[1] = FieldScriptVMGetInstructionArgumentS16(3);
    g_Scene.scrollLimits[2] = FieldScriptVMGetInstructionArgumentS16(5);
    g_Scene.scrollLimits[3] = -FieldScriptVMGetInstructionArgumentS16(7);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
}

void FieldScriptVMHandlerSetClearColor(void) {
    g_FieldClearColorR = FieldScriptVMGetArgument(1);
    g_FieldClearColorG = FieldScriptVMGetArgument(3);
    g_FieldClearColorB = FieldScriptVMGetArgument(5);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptVMHandlerEmpty(void) {
}

// g_FieldImageDrawIndex wraps within this many queued image rects
extern RECT g_FieldImageRects[FIELD_IMAGE_SLOT_COUNT];
extern s16 g_FieldImageDestX[FIELD_IMAGE_SLOT_COUNT];
extern s16 g_FieldImageDestY[FIELD_IMAGE_SLOT_COUNT];
extern u_short g_FieldImageDrawIndex;

void FieldMoveOrClearImageRect(int x, int y, int w, int h, int texX, int texY, int clear) {
    int index = g_FieldImageDrawIndex & (FIELD_IMAGE_SLOT_COUNT - 1);

    g_FieldImageRects[index].x = x;
    g_FieldImageRects[index].y = y;
    g_FieldImageRects[index].w = w;
    g_FieldImageRects[index].h = h;
    g_FieldImageDestX[index] = texX;
    g_FieldImageDestY[index] = texY;
    if (!clear) {
        MoveImage(&g_FieldImageRects[index], g_FieldImageDestX[index], (s16)texY);
    } else {
        ClearImage(&g_FieldImageRects[index], 0, 0, 0);
    }
    g_FieldImageDrawIndex++;
}

void FieldScriptVMHandlerDrawImage(void) {
    RECT rect; // unused, but the original frame has this 8-byte slot
    int x;
    int y;

    x = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0xD));
    y = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xD));
    if (x == 0 && y == 0) {
        FieldMoveOrClearImageRect(
            FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xD)),
            FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xD)),
            FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xD)),
            FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0xD)),
            0, 0, TRUE);
    } else {
        FieldMoveOrClearImageRect(x, y,
            FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xD)),
            FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xD)),
            FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xD)),
            FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0xD)),
            FALSE);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xE;
}

void FieldScriptVMHandlerSetActorSpriteClip(void) {
    int value;

    value = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5));
    g_FieldScriptVMCurActor->flags134.flags = (g_FieldScriptVMCurActor->flags134.flags & ~FIELD_ACTOR_CLIP_MODE_MASK) | ((value & 3) << 5);
    g_FieldScriptVMCurActor->spriteClipY = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerSetActorSpriteClipByIndex(void) {
    ActorData* pActor;
    int value;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        value = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(6));
        pActor->flags134.flags = (pActor->flags134.flags & ~FIELD_ACTOR_CLIP_MODE_MASK) | ((value & 3) << 5);
        pActor->spriteClipY = FieldScriptArgument2(4, SCRIPT_READ_U8_REL(6));
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptVMHandlerSetActorScriptWorkWord(void) {
    int index;
    int value;

    index = FieldScriptVMGetArgument(1);
    value = FieldScriptVMGetArgument(3);
    if (value >= FIELD_ACTOR_DATA_WORD_MAX + 1) {
        value = FIELD_ACTOR_DATA_WORD_MAX;
    }

    if (g_FieldActors[g_FieldCurActorIndex].status & ACTOR_STATUS_MORPHING_MODEL) {
        ((u_int*)g_FieldScriptVMCurActor->pScriptWorkWords)[index] = value;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerSwapVariables(void) {
    int value1 = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(1) & 0xFFFF);
    int value2 = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(3) & 0xFFFF);

    FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(3) & 0xFFFF, value1);
    FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(1) & 0xFFFF, value2);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldUpdateLineScrolls(void) {
    int i;

    for (i = 0; i < g_FieldLineScrolls.numLineScrolls; i++) {
        GfxLineScrollUpdate(g_FieldLineScrolls.pLineScrolls[i]);
    }
}

void FieldScriptVMHandlerWriteLineScrollByte(void) {
    int index;
    int offset;
    int value;

    index = FieldScriptVMGetArgument(1);
    offset = FieldScriptVMGetArgument(3);
    value = FieldScriptVMGetInstructionArgument(5) & 0xFFFF;

    if (offset < g_FieldLineScrolls.lengths[index]) {
        g_FieldLineScrolls.pDatas[index][offset] = value;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptVMHandlerCreateLineScroll(void) {
    int count;
    int value;
    int x;
    int y;
    int modulus;
    int width;
    int destX;
    int i;

    if (g_FieldScriptRoutineRunning == 0 && g_FieldLineScrolls.numLineScrolls < FIELD_LINE_SCROLL_MAX) {
        count = FieldScriptVMGetInstructionArgument(9) & 0xFFFF;
        g_FieldLineScrolls.lengths[g_FieldLineScrolls.numLineScrolls] = count;
        g_FieldLineScrolls.pDatas[g_FieldLineScrolls.numLineScrolls] = HeapAlloc(count + 1, 0);
        g_FieldLineScrolls.pLineScrolls[g_FieldLineScrolls.numLineScrolls] = HeapAlloc(sizeof(LineScroll), 0);
        value = FieldScriptVMGetInstructionArgument(0xF) & 0xFFFF;
        for (i = 0; i < count; i++) {
            g_FieldLineScrolls.pDatas[g_FieldLineScrolls.numLineScrolls][i] = value;
        }
        x = (s16)FieldScriptVMGetInstructionArgument(1);
        y = (s16)FieldScriptVMGetInstructionArgument(3);
        modulus = (s16)FieldScriptVMGetInstructionArgument(5);
        width = (s16)FieldScriptVMGetInstructionArgument(7);
        destX = (s16)FieldScriptVMGetInstructionArgument(0xB);
        GfxLineScrollInitialize(g_FieldLineScrolls.pLineScrolls[g_FieldLineScrolls.numLineScrolls], x, y, modulus, width, count, destX, (s16)FieldScriptVMGetInstructionArgument(0xD),
                                g_FieldLineScrolls.pDatas[g_FieldLineScrolls.numLineScrolls]);
        g_FieldLineScrolls.numLineScrolls++;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x11;
}

int FieldScriptVMAdvanceIpReturn(void) {
    int ip = g_FieldScriptVMCurActor->scriptInstructionPointer + 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer = ip;
    return ip;
}

int FieldScriptVMAdvanceIpReturnAlt(void) {
    int ip = g_FieldScriptVMCurActor->scriptInstructionPointer + 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer = ip;
    return ip;
}

void FieldScriptSetWalkmeshMaterialByte(int index, int byteIndex, u_int value);
void FieldResetCurrentActorMovement(void);

// Read one byte of the 4-byte record at the given index of g_FieldWalkmeshMaterialFlags
int FieldScriptGetWalkmeshMaterialByte(int index, int byteIndex) {
    switch (byteIndex) {
        case 0:
            return ((u_char*)&g_FieldWalkmeshMaterialFlags[index])[0];
        case 1:
            return ((u_char*)&g_FieldWalkmeshMaterialFlags[index])[1];
        case 2:
            return ((u_char*)&g_FieldWalkmeshMaterialFlags[index])[2];
        case 3:
            return ((u_char*)&g_FieldWalkmeshMaterialFlags[index])[3];
    }
    return 0;
}

// Write one byte of the 4-byte record at the given index of g_FieldWalkmeshMaterialFlags
void FieldScriptSetWalkmeshMaterialByte(int index, int byteIndex, u_int value) {
    switch (byteIndex) {
        case 0:
            g_FieldWalkmeshMaterialFlags[index] = (g_FieldWalkmeshMaterialFlags[index] & ~0xFF) | value;
            break;
        case 1:
            value <<= 8;
            g_FieldWalkmeshMaterialFlags[index] = (g_FieldWalkmeshMaterialFlags[index] & ~(0xFF << 8)) | value;
            break;
        case 2:
            value <<= 16;
            g_FieldWalkmeshMaterialFlags[index] = (g_FieldWalkmeshMaterialFlags[index] & ~(0xFF << 16)) | value;
            break;
        case 3:
            value <<= 24;
            g_FieldWalkmeshMaterialFlags[index] = (g_FieldWalkmeshMaterialFlags[index] & ~(0xFF << 24)) | value;
            break;
    }
}

void FieldScriptVMHandlerSetFrameDelayAndTextScale(void) {
    int arg = FieldScriptVMGetArgument(1);

    g_FieldFrameDelay = arg;
    switch (arg) {
        case 0:
            g_FieldTextBoxOpenFrames = FIELD_TEXT_BOX_OPEN_FRAMES_DELAY_0;
            break;
        case 1:
            g_FieldTextBoxOpenFrames = FIELD_TEXT_BOX_OPEN_FRAMES_DELAY_1;
            break;
        case 2:
            g_FieldTextBoxOpenFrames = FIELD_TEXT_BOX_OPEN_FRAMES_DELAY_2;
            break;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerSetControllerBtnMask(void) {
    g_FieldControl.controllerBtnMask = FieldScriptVMGetInstructionArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerSetWalkmeshMaterialByte(void) {
    FieldScriptSetWalkmeshMaterialByte(SCRIPT_READ_U8_REL(1), SCRIPT_READ_U8_REL(2), FieldScriptVMGetArgument(3));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerOrWalkmeshMaterialByte(void) {
    int value;

    value = FieldScriptGetWalkmeshMaterialByte(SCRIPT_READ_U8_REL(1), SCRIPT_READ_U8_REL(2));
    value |= FieldScriptVMGetArgument(3);
    FieldScriptSetWalkmeshMaterialByte(SCRIPT_READ_U8_REL(1), SCRIPT_READ_U8_REL(2), value);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerAndWalkmeshMaterialByte(void) {
    int value;

    value = FieldScriptGetWalkmeshMaterialByte(SCRIPT_READ_U8_REL(1), SCRIPT_READ_U8_REL(2));
    value &= FieldScriptVMGetArgument(3);
    FieldScriptSetWalkmeshMaterialByte(SCRIPT_READ_U8_REL(1), SCRIPT_READ_U8_REL(2), value);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

// Write-only copy of the next-map flags

void FieldScriptVMHandlerSetActorPositionOffsetFromRotation(void) {
    g_FieldScriptVMCurActor->positionOffset.vx = ((u_int)rsin(g_FieldScriptVMCurFieldActor->rotation.y) * 9) >> 10;
    g_FieldScriptVMCurActor->positionOffset.vz = -(rcos(g_FieldScriptVMCurFieldActor->rotation.y) * 36) >> 12;
    g_FieldScriptVMCurActor->flags |= ACTOR_FLAG_HIDDEN;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldSetActorAnimation(SpriteData*, int, FieldActor*);

// A field angle is a 4096-step turn, so a quarter of one points sideways
#define FIELD_ANGLE_QUARTER_TURN 0x400

// An actor that has not moved for this many frames gives up walking and is
// snapped onto its target
#define FIELD_ACTOR_STUCK_FRAME_MAX 65

// Walks the player towards a point, returning -1 until it has arrived or is stuck.
// Unless useTarget is set, the point is in front of the script actor (turned by
// angleOffset) and the map transition is requested as well.
s32 FieldScriptWalkPlayerToExit(s32 angleOffset, s32 useTarget, s32 targetX, s32 targetZ) {
    ActorData* pActorData;
    SpriteData* pSpriteData;
    IVEC3 delta;
    u_short rotation;
    s32 angle;
    s32 heading;
    s32 radius;
    s32 distance;
    s32 x;
    s32 z;
    s32 curX;
    s32 curZ;

    g_FieldControl.isPlayerControlLocked = FIELD_CONTROL_LOCKED;
    pActorData = g_FieldActors[g_PlayerActorIndex].pActorData;
    pSpriteData = g_FieldActors[g_PlayerActorIndex].pSpriteData;
    pActorData->flags |= ACTOR_FLAG_NO_MATERIALS_MASK;
    pSpriteData->moveSpeed = 0x80000;
    radius = FieldGetVec1Magnitude(pSpriteData->moveSpeed >> 16) * 2;
    curX = ((s16*)&pActorData->position.vx)[1];
    curZ = ((s16*)&pActorData->position.vz)[1];

    if (useTarget == 0) {
        if (g_FieldBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN) {
            g_FieldScriptVMStopFlag = 1;
        }
        if (g_FieldMapTransitionGate != FIELD_GATE_OPEN) {
            s32 entryValue = FieldScriptVMGetArgument(4);
            s32 mapNum = FieldScriptVMGetArgument(2);

            FieldScriptVMSaveSceneState();
            g_FieldMapTransitionGate = FIELD_GATE_OPEN;
            FieldScriptMemoryWriteU16(SCRIPT_VAR_NEXT_MAP_FLAGS, entryValue);
            g_GameSceneMapNum = mapNum;
        }
        angle = g_FieldScriptVMCurFieldActor->rotation.y + angleOffset - FIELD_ANGLE_QUARTER_TURN;
        x = g_FieldScriptVMCurActor->positionOffset.vx + ((s16*)&g_FieldScriptVMCurActor->position.vx)[1] + ((rsin(angle) * FIELD_EXIT_WALK_DISTANCE) >> 12);
        z = g_FieldScriptVMCurActor->positionOffset.vz + ((s16*)&g_FieldScriptVMCurActor->position.vz)[1] + (-(rcos(angle) * FIELD_EXIT_WALK_DISTANCE) >> 12);
    } else {
        x = targetX;
        z = targetZ;
    }

    delta.x = x - curX;
    delta.y = 0;
    delta.z = z - curZ;
    distance = FieldGetVec2Magnitude(delta.x, delta.z);

    if (radius < distance) {
        goto walk;
    }

arrived:
    rotation = (u_short)pActorData->rotation.vy | ACTOR_HEADING_STOPPED;
    pActorData->rotation.vx = rotation;
    pActorData->rotation.vy = rotation;
    pSpriteData->moveSpeed = 0;
    pActorData->curAnimationId = FIELD_ANIMATION_STAND;
    FieldSetActorAnimation(pSpriteData, FIELD_ANIMATION_STAND, &g_FieldActors[g_PlayerActorIndex]);
    g_FieldScriptVMStopFlag = 1;
    pActorData->scripts[pActorData->curScriptIndex].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
    pActorData->scripts[pActorData->curScriptIndex].moveMode = FIELD_MOVE_MODE_POSITION;
    pActorData->scriptFlags.flags &= ~0x200000;
    if (useTarget == 1) {
        pActorData->flags &= ~ACTOR_FLAG_NO_MATERIALS_MASK;
    }
    pActorData->stuckFrameCount = 0;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
    return 0;

walk:
    if (pActorData->prevPosition.x == ((s16*)&pActorData->position.vx)[1]
        && pActorData->prevPosition.y == ((s16*)&pActorData->position.vy)[1]
        && pActorData->prevPosition.z == ((s16*)&pActorData->position.vz)[1]) {
        pActorData->stuckFrameCount++;
    } else {
        pActorData->stuckFrameCount = 0;
    }

    if ((s16)pActorData->stuckFrameCount < FIELD_ACTOR_STUCK_FRAME_MAX) {
        heading = FieldGetVec2Angle(&delta);
        pActorData->rotation.vx = heading;
        pActorData->rotation.vy = heading;
        g_FieldScriptVMStopFlag = 1;
        if (useTarget != 0) {
            g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
        }
        return -1;
    }
    goto arrived;
}

void FieldScriptVMHandlerWalkPlayerToPosition(void) {
    int targetX;
    int targetZ;

    if (g_FieldBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN || g_FieldArchiveStreamActive != 0 || g_GameWdsBankLoadState == FIELD_WDS_LOAD_PENDING || g_FieldSpecialAnimLoadPending != 0) {
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
        return;
    }

    targetX = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5));
    targetZ = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5));
    if (g_FieldSavedPlayerScriptFlags == 0) {
        g_FieldSavedPlayerScriptFlags = g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags;
    }
    FieldPlayerSetMapTransitionFlag();
    if (FieldScriptWalkPlayerToExit(0, 1, targetX, targetZ)) {
        return;
    }
    if (!(g_FieldSavedPlayerScriptFlags & FIELD_SCRIPT_FLAG_MAP_TRANSITION)) {
        g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags &= ~FIELD_SCRIPT_FLAG_MAP_TRANSITION;
    }
    g_FieldSavedPlayerScriptFlags = 0;
}

void FieldScriptVMHandlerMapTransition(void) {
    if (g_FieldBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN || g_FieldArchiveStreamActive != 0 || g_GameWdsBankLoadState == FIELD_WDS_LOAD_PENDING || g_FieldSpecialAnimLoadPending != 0) {
        g_FieldScriptVMStopFlag = 1;
    } else {
        FieldPlayerSetMapTransitionFlag();
        FieldScriptWalkPlayerToExit(0, 0, 0, 0);
    }
}

void FieldScriptVMHandlerMapTransitionOffset(void) {
    if (g_FieldBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN || g_FieldArchiveStreamActive != 0 || g_GameWdsBankLoadState == FIELD_WDS_LOAD_PENDING || g_FieldSpecialAnimLoadPending != 0) {
        g_FieldScriptVMStopFlag = 1;
    } else {
        FieldPlayerSetMapTransitionFlag();
        FieldScriptWalkPlayerToExit(FIELD_EXIT_OFFSET_ANGLE, 0, 0, 0);
    }
}

void FieldScriptVMSaveSceneState(void) {
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PREVIOUS_MAP_NUM, g_GameSceneMapNum & FIELD_MAP_NUM_BITS);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PLAYER_DIRECTION, FieldGetPlayerActorDirection() & 0xFFFF);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_CAMERA_DIRECTION, FieldGetCameraDirection() & 0xFFFF);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_MAP_CHANGE_COUNT, (short)(FieldScriptVMGetVariableValue(SCRIPT_VAR_MAP_CHANGE_COUNT) + 1));
}

void FieldScriptVMHandlerChangeGameState(void) {
    if (g_FieldGameStateChangeRequest != FIELD_GATE_OPEN) {
        g_FieldControl.isPlayerControlLocked = FIELD_CONTROL_LOCKED;
        g_FieldGameStateChangeRequest = FIELD_GATE_OPEN;
        g_FieldNextGameState = FieldScriptVMGetArgument(1);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerChangeToWorldMap(void) {
    int value;

    if (g_FieldBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN || g_FieldArchiveStreamActive != 0 || g_GameWdsBankLoadState == FIELD_WDS_LOAD_PENDING || g_FieldSpecialAnimLoadPending != 0) {
        g_FieldScriptVMStopFlag = 1;
        return;
    }

    FieldScriptUpdateMemoryEachFrame();
    g_FieldControl.isPlayerControlLocked = FIELD_CONTROL_LOCKED;
    g_FieldWorldMapGate = FIELD_GATE_OPEN;
    g_pGameState->mapNum = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(9));
    g_pGameState->worldMapAreaIndex = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(9));
    value = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(9));
    if (((u_short)value == FIELD_ENTRY_ANGLE_NONE) | (value == -1)) {
        g_pGameState->entryAngle = (g_Scene.sceneAngle.vy + FIELD_ANGLE_HALF_TURN) & FIELD_ANGLE_MASK;
    } else {
        g_pGameState->entryAngle = (value + FIELD_ANGLE_HALF_TURN) & FIELD_ANGLE_MASK;
    }
    g_pGameState->nextMapFlags = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(9));
    FieldScriptVMEmptyHook();
    g_FieldScriptMemoryUpdateLocked = 1;
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
}

void FieldScriptVMEmptyHook(void) {
}

void FieldScriptVMHandlerChangeMapWithFade(void) {
    if (g_FieldBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN || g_FieldArchiveStreamActive != 0 || g_GameWdsBankLoadState == FIELD_WDS_LOAD_PENDING || g_FieldSpecialAnimLoadPending != 0) {
        g_FieldScriptVMStopFlag = 1;
        return;
    }

    FieldScriptVMHandlerChangeMap();
    FieldScriptVMEmptyHook();
    g_FieldFadeMode = FieldScriptVMGetArgument(0);
    g_FieldFadeDuration = FieldScriptVMGetArgument(2);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptVMHandlerChangeMap(void) {
    int entryValue;
    int mapNum;

    if (g_FieldBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN || g_FieldArchiveStreamActive != 0 || g_GameWdsBankLoadState == FIELD_WDS_LOAD_PENDING || g_FieldSpecialAnimLoadPending != 0 || g_FieldStreamSceneActive != 0) {
        g_FieldScriptVMStopFlag = 1;
        return;
    }

    g_FieldControl.isPlayerControlLocked = FIELD_CONTROL_LOCKED;
    if (g_FieldMapTransitionGate != FIELD_GATE_OPEN) {
        entryValue = FieldScriptVMGetArgument(3);
        mapNum = FieldScriptVMGetArgument(1);
        FieldScriptVMSaveSceneState();
        g_FieldMapTransitionGate = FIELD_GATE_OPEN;
        FieldScriptMemoryWriteU16(SCRIPT_VAR_NEXT_MAP_FLAGS, entryValue);
        g_GameSceneMapNum = mapNum;
        FieldScriptVMEmptyHook();
    }
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerStartBattleWithResumeMap(void) {
    int mapNum;

    if (g_FieldBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN || g_FieldMapTransitionGate == FIELD_GATE_OPEN || g_FieldArchiveStreamActive != 0 || g_GameWdsBankLoadState == FIELD_WDS_LOAD_PENDING || g_FieldSpecialAnimLoadPending != 0) {
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
        return;
    }

    g_SoundEffectBankIndex = g_FieldScriptSoundEffectBank;
    g_GameEncounterIndex = FieldScriptVMGetArgument(1);
    g_GameEncounterLoadPending = 0;
    g_FieldBattleGate = FIELD_GATE_OPEN;
    g_FieldScriptBattleGate = FIELD_GATE_OPEN;
    g_FieldTransitionBusyFlag = 1;
    mapNum = FieldScriptVMGetArgument(5);
    if (mapNum != FIELD_MAP_NUM_NONE) {
        int value = FieldScriptVMGetArgument(7);

        FieldScriptVMSaveSceneState();
        FieldScriptMemoryWriteU16(SCRIPT_VAR_NEXT_MAP_FLAGS, value);
        g_GameSceneMapNum = mapNum;
        g_FieldMapNumChanged = 1;
    }
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
}

void FieldScriptVMHandlerStartBattle(void) {
    if (g_FieldBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN || g_FieldMapTransitionGate == FIELD_GATE_OPEN || g_FieldArchiveStreamActive != 0 || g_GameWdsBankLoadState == FIELD_WDS_LOAD_PENDING || g_FieldSpecialAnimLoadPending != 0) {
        g_FieldScriptVMStopFlag = 1;
        return;
    }

    g_SoundEffectBankIndex = g_FieldScriptSoundEffectBank;
    g_GameEncounterIndex = FieldScriptVMGetArgument(1);
    g_GameEncounterLoadPending = 0;
    g_FieldBattleGate = FIELD_GATE_OPEN;
    g_FieldScriptBattleGate = FIELD_GATE_OPEN;
    g_FieldTransitionBusyFlag = 1;
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerWriteWalkmeshMaterialByte(void) {
    int value = FieldScriptGetWalkmeshMaterialByte(SCRIPT_READ_U8_REL(1), SCRIPT_READ_U8_REL(2));

    FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(3) & 0xFFFF, value);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerWaitForFieldRequest(void) {
    if (g_FieldPendingRequestCount == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptVMHandlerRequestMainMenu(void) {
    g_FieldScriptVMStopFlag = 1;
    g_FieldRequestCode = MENU_OVERLAY_MAIN;
    g_ShopIndex = g_FieldScriptMainMenuMode;
    g_FieldPendingRequestCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptVMHandlerRequestDiscChange(void) {
    g_ShopIndex = 1;
    g_FieldRequestCode = MENU_OVERLAY_DISC_CHANGE;
    g_FieldScriptVMStopFlag = 1;
    g_FieldPendingRequestCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptVMHandlerRequestLoadGameMenu(void) {
    g_FieldRequestCode = MENU_OVERLAY_LOAD_GAME;
    g_FieldScriptVMStopFlag = 1;
    g_FieldPendingRequestCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptVMHandlerRequestNameEntry(void) {
    g_ShopIndex = FieldScriptVMGetArgument(1);
    g_FieldRequestCode = MENU_OVERLAY_NAME_ENTRY;
    g_FieldScriptVMStopFlag = 1;
    g_FieldPendingRequestCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerRequestMemberChangeWithMap(void) {
    int entryValue;
    int mapNum;

    g_FieldControl.isPlayerControlLocked = FIELD_CONTROL_LOCKED;
    entryValue = FieldScriptVMGetArgument(3);
    mapNum = FieldScriptVMGetArgument(1);
    FieldScriptVMSaveSceneState();
    FieldScriptMemoryWriteU16(SCRIPT_VAR_NEXT_MAP_FLAGS, entryValue);
    g_GameSceneMapNum = mapNum;
    FieldScriptVMEmptyHook();
    g_FieldRequestCode = MENU_OVERLAY_MEMBER_CHANGE;
    g_FieldScriptVMStopFlag = 1;
    g_FieldPendingRequestCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerRequestMemberChange(void) {
    ActorData* pActor;
    int value;

    value = FieldScriptVMGetArgument(1);
    g_FieldRequestCode = MENU_OVERLAY_MEMBER_CHANGE;
    g_FieldScriptVMStopFlag = 1;
    pActor = g_FieldScriptVMCurActor;
    g_pGameState->fieldScriptMemory[SCRIPT_VAR_NEXT_MAP_FLAGS >> 1] = value;
    g_pGameState->nextMapFlags = value;
    g_FieldScriptMemory[SCRIPT_VAR_NEXT_MAP_FLAGS >> 1] = value;
    g_FieldPendingRequestCount++;
    pActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerOpenShop(void) {
    g_ShopIndex = FieldScriptVMGetArgument(1);
    g_FieldRequestCode = MENU_OVERLAY_SHOP;
    g_FieldScriptVMStopFlag = 1;
    g_FieldPendingRequestCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerRequestGearShop(void) {
    g_ShopIndex = FieldScriptVMGetArgument(1);
    g_FieldRequestCode = MENU_OVERLAY_GEAR_SHOP;
    g_FieldScriptVMStopFlag = 1;
    g_FieldPendingRequestCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// Player control, menu, camera and compass locks

// These are likely part of a struct

void FieldScriptVMUnlockCameraRotation(void) {
    g_Scene.flags &= 0xFFFF & ~FIELD_SCENE_ROTATION_LOCKED_FLAG;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMLockCameraRotation(void) {
    g_Scene.flags |= FIELD_SCENE_ROTATION_LOCKED_FLAG;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMUnlockPlayerUi(void) {
    g_FieldControl.isPlayerControlLocked = FIELD_CONTROL_UNLOCKED;
    g_FieldMenuDisabled = FALSE;
    g_FieldCompassDisabled = FALSE;
    g_Scene.flags &= 0xFFFF & ~FIELD_SCENE_CAMERA_LOCK_FLAGS;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMLockPlayerUi(void) {
    g_FieldControl.isPlayerControlLocked = FIELD_CONTROL_LOCKED;
    g_FieldMenuDisabled = TRUE;
    g_FieldCompassDisabled = TRUE;
    g_Scene.flags |= FIELD_SCENE_CAMERA_LOCK_FLAGS;
    if ((g_FieldBattleGate == FIELD_GATE_OPEN) || (g_FieldWorldMapGate == FIELD_GATE_OPEN)) {
        g_FieldScriptVMStopFlag = 1; // Stop script VM execution?
        g_FieldScriptVMCurActor->scriptInstructionPointer--;
        return;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMEnableMenu(void) {
    g_FieldMenuDisabled = FALSE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMDisableMenu(void) {
    g_FieldMenuDisabled = TRUE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptEnableCompass(void) {
    g_FieldCompassDisabled = FALSE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptDisableCompass(void) {
    g_FieldCompassDisabled = TRUE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerUnlockPlayerControl(void) {
    g_FieldControl.isPlayerControlLocked = FIELD_CONTROL_UNLOCKED;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerLockPlayerControl(void) {
    if (g_FieldBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN) {
        g_FieldScriptVMStopFlag = 1;
        return;
    }
    g_FieldControl.isPlayerControlLocked = FIELD_CONTROL_LOCKED;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}
// End of player control locks

// Write U8 Handler
// Arg1 + Arg3 = Offset to U8 value in script
// Arg2 = Write address
void FieldScriptVMHandlerCopyScriptByte(void) {
    unsigned short offset;
    unsigned short tableOffset;

    tableOffset = FieldScriptVMGetInstructionArgument(1);
    offset = tableOffset + FieldScriptVMGetArgument(5);
    FieldScriptMemoryWriteU16(
        SCRIPT_IMM_ARG(2), 
        SCRIPT_READ_U8(offset)
    );
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

// Write U16/S16 handler
// Arg1 + Arg3 = Offset in script to short to write
// Arg3: Write address
void FieldScriptVMHandlerCopyScriptShort(void) {
    int tableOffset;
    int nAddress;
    unsigned short nOffset;
    int nValue;
    int unused;

    tableOffset = FieldScriptVMGetInstructionArgument(1);
    nOffset = tableOffset + FieldScriptVMGetArgument(5);
    if (SCRIPT_READ_U8_REL(7) == 0) {
        // W/O carry
        FieldScriptMemoryWriteU16(
            SCRIPT_IMM_ARG(2),
            SCRIPT_READ_U8(nOffset) | (SCRIPT_READ_U8(nOffset + 1) << 8)
        );
    } else {
        // With carry
        FieldScriptMemoryWriteU16(
            SCRIPT_IMM_ARG(2),
            (short)(SCRIPT_READ_U8(nOffset) + (SCRIPT_READ_U8(nOffset + 1) << 8))
        );
    }
    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

// The two functions seems to be related to handling room transitions
void FieldScriptVMHandlerStepActorRotationOn(void) {
    if (!g_FieldScriptVMCurActor->scriptFlags.fields.isDoorOpen) {
        if (!(g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving)) {
            g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving = TRUE;
            g_FieldScriptVMCurActor->curDoorStep = 0;
            FieldPlaySoundOnPair(FIELD_DOOR_SOUND, FIELD_DOOR_SOUND_PAIR);
        } else {
            g_FieldScriptVMCurActor->curDoorStep++;
            if (g_FieldScriptVMCurActor->curDoorStep < FIELD_DOOR_STEP_COUNT) {
                if (SCRIPT_READ_U8_REL(1) == 0) {
                    g_FieldActors[g_FieldCurActorIndex].rotation.y += FIELD_DOOR_STEP_ANGLE;
                } else {
                    g_FieldActors[g_FieldCurActorIndex].rotation.y -= FIELD_DOOR_STEP_ANGLE;
                }
            } else {
                g_FieldScriptVMCurActor->scriptFlags.fields.isDoorOpen = TRUE;
                g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving = FALSE;
                g_FieldScriptVMCurActor->curDoorStep = 0;
                g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            }
        }
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    }
    
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

void FieldScriptVMHandlerStepActorRotationOff(void) {
    if (g_FieldScriptVMCurActor->scriptFlags.fields.isDoorOpen) {
        if (!(g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving)) {
            g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving = TRUE;
            g_FieldScriptVMCurActor->curDoorStep = 0;
            FieldPlaySoundOnPair(FIELD_DOOR_SOUND, FIELD_DOOR_SOUND_PAIR);
        } else {
            g_FieldScriptVMCurActor->curDoorStep++;
            if (g_FieldScriptVMCurActor->curDoorStep < FIELD_DOOR_STEP_COUNT) {
                if (SCRIPT_READ_U8_REL(1) == 0) {
                    g_FieldActors[g_FieldCurActorIndex].rotation.y -= FIELD_DOOR_STEP_ANGLE;
                } else {
                    g_FieldActors[g_FieldCurActorIndex].rotation.y += FIELD_DOOR_STEP_ANGLE;
                }
            } else {
                g_FieldScriptVMCurActor->scriptFlags.fields.isDoorOpen = FALSE;
                g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving = FALSE;
                g_FieldScriptVMCurActor->curDoorStep = 0;
                g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            }
        }
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    }
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

void FieldScriptVMHandlerStepActorMoveOn() {
    ActorData* pActor;
    int angle;
    int delta;

    if (!g_FieldScriptVMCurActor->scriptFlags.fields.isDoorOpen) {
        if (!g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving) {
            g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving = TRUE;
            g_FieldScriptVMCurActor->curDoorStep = 0;
            FieldPlaySoundOnPair(FIELD_DOOR_SOUND, FIELD_DOOR_SOUND_PAIR);
            g_FieldScriptVMCurActor->moveStep.vx = g_FieldScriptVMCurActor->position.vx;
            g_FieldScriptVMCurActor->moveStep.vy = g_FieldScriptVMCurActor->position.vy;
            g_FieldScriptVMCurActor->moveStep.vz = g_FieldScriptVMCurActor->position.vz;
        } else {
            g_FieldScriptVMCurActor->curDoorStep++;
            if (g_FieldScriptVMCurActor->curDoorStep < FieldScriptVMGetArgument(3)) {
                switch (FieldScriptVMGetArgument(5)) { 
                    case FIELD_MOVE_DIRECTION_Y_DECREASE:
                        g_FieldScriptVMCurActor->moveStep.vy -= FieldScriptVMGetArgument(1) * 0x10;
                        g_FieldScriptVMCurFieldActor->transformMatrix.t[1] = CONV_TO_GTE(g_FieldScriptVMCurActor->moveStep.vz);
                        break;
                    case FIELD_MOVE_DIRECTION_Y_INCREASE:
                        g_FieldScriptVMCurActor->moveStep.vy += FieldScriptVMGetArgument(1) * 0x10;
                        g_FieldScriptVMCurFieldActor->transformMatrix.t[1] = CONV_TO_GTE(g_FieldScriptVMCurActor->moveStep.vz);
                        break;
                    default:
                        delta = PSX_DEGREES(90);
                        angle = g_FieldScriptVMCurFieldActor->rotation.y + FieldScriptVMGetArgument(5) - delta;
                        g_FieldScriptVMCurActor->moveStep.vx += rsin(angle) * FieldScriptVMGetArgument(1);
                        g_FieldScriptVMCurActor->moveStep.vz -= rcos(angle) * FieldScriptVMGetArgument(1);
                        g_FieldScriptVMCurFieldActor->transformMatrix.t[0] = CONV_TO_GTE(g_FieldScriptVMCurActor->moveStep.vx);
                        g_FieldScriptVMCurFieldActor->transformMatrix.t[2] = CONV_TO_GTE(g_FieldScriptVMCurActor->moveStep.vz);
                        break;
                }
            } else {
                g_FieldScriptVMCurActor->scriptFlags.fields.isDoorOpen = TRUE;
                g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving = FALSE;
                g_FieldScriptVMCurActor->curDoorStep = 0;   
                g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
            }
        }
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
    }
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

void FieldScriptVMHandlerStepActorMoveOff(void) {
    ActorData* unused;
    int angle;
    int delta;
    
    if (g_FieldScriptVMCurActor->scriptFlags.fields.isDoorOpen) {
        if (!g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving) {
            g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving = TRUE;
            g_FieldScriptVMCurActor->curDoorStep = 0x0;
            FieldPlaySoundOnPair(FIELD_DOOR_SOUND, FIELD_DOOR_SOUND_PAIR);
        } else {
            g_FieldScriptVMCurActor->curDoorStep++;
            if (g_FieldScriptVMCurActor->curDoorStep < FieldScriptVMGetArgument(3)) {
                switch (FieldScriptVMGetArgument(5)) {
                    case FIELD_MOVE_DIRECTION_Y_DECREASE:
                        g_FieldScriptVMCurActor->moveStep.vy -= FieldScriptVMGetArgument(1) * 0x10;
                        g_FieldScriptVMCurFieldActor->transformMatrix.t[1] = CONV_TO_GTE(g_FieldScriptVMCurActor->moveStep.vz);
                        break;
                    case FIELD_MOVE_DIRECTION_Y_INCREASE:
                        g_FieldScriptVMCurActor->moveStep.vy += FieldScriptVMGetArgument(1) * 0x10;
                        g_FieldScriptVMCurFieldActor->transformMatrix.t[1] = CONV_TO_GTE(g_FieldScriptVMCurActor->moveStep.vz);
                        break;
                    default:
                        delta = PSX_DEGREES(90);
                        angle = g_FieldScriptVMCurFieldActor->rotation.y + FieldScriptVMGetArgument(5) - delta;
                        g_FieldScriptVMCurActor->moveStep.vx -= rsin(angle) * FieldScriptVMGetArgument(1);
                        g_FieldScriptVMCurActor->moveStep.vz += rcos(angle) * FieldScriptVMGetArgument(1);
                        g_FieldScriptVMCurFieldActor->transformMatrix.t[0] = CONV_TO_GTE(g_FieldScriptVMCurActor->moveStep.vx);
                        g_FieldScriptVMCurFieldActor->transformMatrix.t[2] = CONV_TO_GTE(g_FieldScriptVMCurActor->moveStep.vz);
                        break;
                }
            } else {
                g_FieldScriptVMCurActor->scriptFlags.fields.isDoorOpen = FALSE;
                g_FieldScriptVMCurActor->flags12C.fields.isDoorMoving = FALSE;
                g_FieldScriptVMCurActor->curDoorStep = 0;
                g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
            }
        }
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
    }
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

void FieldScriptVMHandlerSetTimer(void) {
    g_FieldScriptTimerFrameCounter = 0;
    g_FieldScriptTimerFlags = FIELD_SCRIPT_TIMER_DISABLED;
    FieldScriptMemoryWriteU16(
        SCRIPT_VAR_EVENT_TIME, 
        ((FieldScriptVMGetArgument(1) << 8) & 0xFF00) | (FieldScriptVMGetArgument(3) & 0xFF)
    );
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerSetTimerFlags(void) {
    g_FieldScriptTimerFlags = SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerStopTimer(void) {
    g_FieldScriptTimerFrameCounter = 0;
    g_FieldScriptTimerFlags = FIELD_SCRIPT_TIMER_DISABLED;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerSetActorModelRotationX(void) {
    g_FieldScriptVMCurActor->flags12C.fields.extraRotationAxis = ACTOR_EXTRA_ROTATION_X;
    g_FieldScriptVMCurActor->extraRotationAngle = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerSetActorModelRotationY(void) {
    g_FieldScriptVMCurActor->flags12C.fields.extraRotationAxis = ACTOR_EXTRA_ROTATION_Y;
    g_FieldScriptVMCurActor->extraRotationAngle = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerSetActorModelRotationZ(void) {
    g_FieldScriptVMCurActor->flags12C.fields.extraRotationAxis = ACTOR_EXTRA_ROTATION_Z;
    g_FieldScriptVMCurActor->extraRotationAngle = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// Set/Increase/Decrease the X, Y or Z rotation of the actor named by the instruction
void FieldScriptVMHandlerRotateActor(void) {
    if (FieldScriptVMGetActorIndex(2) != ACTOR_ID_INVALID) {
        FieldActor* pActor = &g_FieldActors[FieldScriptVMGetActorIndex(2)];

        switch (SCRIPT_READ_U8_REL(1)) {
            case FIELD_SCRIPT_ROTATE_ADD_X:
                pActor->rotation.x += FieldScriptVMGetArgument(3);
                break;
            case FIELD_SCRIPT_ROTATE_SUB_X:
                pActor->rotation.x -= FieldScriptVMGetArgument(3);
                break;
            case FIELD_SCRIPT_ROTATE_ADD_Y:
                pActor->rotation.y += FieldScriptVMGetArgument(3);
                break;
            case FIELD_SCRIPT_ROTATE_SUB_Y:
                pActor->rotation.y -= FieldScriptVMGetArgument(3);
                break;
            case FIELD_SCRIPT_ROTATE_ADD_Z:
                pActor->rotation.z += FieldScriptVMGetArgument(3);
                break;
            case FIELD_SCRIPT_ROTATE_SUB_Z:
                pActor->rotation.z -= FieldScriptVMGetArgument(3);
                break;
        }
        FieldActorApplyRotationAndScale(FieldScriptVMGetActorIndex(2));
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

// Set X, Y or Z rotaiton of Actor g_FieldCurActorIndex
void FieldScriptVMHandlerSetCurrentActorRotation(void) {
    switch (SCRIPT_READ_U8_REL(3)) { 
        case FIELD_SCRIPT_AXIS_X:
            g_FieldActors[g_FieldCurActorIndex].rotation.x = FieldScriptVMGetArgument(1);
            break;
        case FIELD_SCRIPT_AXIS_Y:
            g_FieldActors[g_FieldCurActorIndex].rotation.y = FieldScriptVMGetArgument(1);
            break;
        case FIELD_SCRIPT_AXIS_Z:
            g_FieldActors[g_FieldCurActorIndex].rotation.z = FieldScriptVMGetArgument(1);
            break;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

// Increase X Rotation of Actor g_FieldCurActorIndex
// Increase X Rotation of Actor g_FieldCurActorIndex
void FieldScriptVMHandlerAddCurrentActorRotX(void) {
    (&g_FieldActors[g_FieldCurActorIndex])->rotation.x += FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

// Decrease X Rotation of Actor g_FieldCurActorIndex
void FieldScriptVMHandlerSubCurrentActorRotX(void) {
    (&g_FieldActors[g_FieldCurActorIndex])->rotation.x -= FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

// Increase Y Rotation of Actor g_FieldCurActorIndex
void FieldScriptVMHandlerAddCurrentActorRotY(void) {
    (&g_FieldActors[g_FieldCurActorIndex])->rotation.y += FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

// Decrease Y Rotation of Actor g_FieldCurActorIndex
void FieldScriptVMHandlerSubCurrentActorRotY(void) {
    (&g_FieldActors[g_FieldCurActorIndex])->rotation.y -= FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

// Increase Z Rotation of Actor g_FieldCurActorIndex
void FieldScriptVMHandlerAddCurrentActorRotZ(void) {
    (&g_FieldActors[g_FieldCurActorIndex])->rotation.z += FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

// Decrease Z Rotation of Actor g_FieldCurActorIndex
void FieldScriptVMHandlerSubCurrentActorRotZ(void) {
    (&g_FieldActors[g_FieldCurActorIndex])->rotation.z -= FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
}

// Find the first inventory item slot that is unused
s32 FieldInventoryFindEmptyItemSlot(void) {
    int i;

    for (i = 0; i < MAX_INVENTORY_ITEMS; i++) {
        if (g_pGameState->itemQuantities[i] == 0 || g_pGameState->itemIDs[i] == 0) {
            return i;
        }
    }
    return -1;
}

// Find the first weapon slot that is unused
s32 FieldInventoryFindEmptyWeaponSlot(void) {
    int i;

    for (i = 0; i < MAX_INVENTORY_WEAPONS; i++) {
        if (g_pGameState->weaponQuantities[i] == 0 || g_pGameState->weaponIDs[i] == 0) {
            return i;
        }
    }
    return -1;
}

// Find the first accessory slot that is unused
s32 FieldInventoryFindEmptyAccessorySlot(void) {
    int i;

    for (i = 0; i < MAX_INVENTORY_ACCESSORIES; i++) {
        if (g_pGameState->accessoryQuantities[i] == 0 || g_pGameState->accessoryIDs[i] == 0) {
            return i;
        }
    }
    return -1;
}

// Find the first gear weapon slot that is unused
s32 FieldInventoryFindEmptyGearWeaponSlot(void) {
    int i;

    for (i = 0; i < MAX_INVENTORY_WEAPONS; i++) {
        if (g_pGameState->gearWeaponsQty[i] == 0 || g_pGameState->gearWeaponsIds[i] == 0) {
            return i;
        }
    }
    return -1;
}

// Find the first gear parts slot that is unused
s32 FieldInventoryFindEmptyGearPartsSlot(void) {
    int i;

    for (i = 0; i < MAX_INVENTORY_ITEMS; i++) {
        if (g_pGameState->gearPartsQty[i] == 0 || g_pGameState->gearPartsIds[i] == 0) {
            return i;
        }
    }
    return -1;
}

// Find the inventory item slot holding the given item
s32 FieldInventoryFindItemSlot(int itemId) {
    int i;

    for (i = 0; i < MAX_INVENTORY_ITEMS; i++) {
        if (g_pGameState->itemIDs[i] == itemId && g_pGameState->itemQuantities[i] != 0) {
            return i;
        }
    }
    return -1;
}

// Find the accessory slot holding the given accessory
s32 FieldInventoryFindAccessorySlot(int accessoryId) {
    int i;

    for (i = 0; i < MAX_INVENTORY_ACCESSORIES; i++) {
        if (g_pGameState->accessoryIDs[i] == accessoryId && g_pGameState->accessoryQuantities[i] != 0) {
            return i;
        }
    }
    return -1;
}

// Find the weapon slot holding the given weapon
s32 FieldInventoryFindWeaponSlot(int weaponId) {
    int i;

    for (i = 0; i < MAX_INVENTORY_WEAPONS; i++) {
        if (g_pGameState->weaponIDs[i] == weaponId && g_pGameState->weaponQuantities[i] != 0) {
            return i;
        }
    }
    return -1;
}

// Find the gear weapon slot holding the given gear weapon
s32 FieldInventoryFindGearWeaponSlot(int gearWeaponId) {
    int i;

    for (i = 0; i < MAX_INVENTORY_WEAPONS; i++) {
        if (g_pGameState->gearWeaponsIds[i] == gearWeaponId && g_pGameState->gearWeaponsQty[i] != 0) {
            return i;
        }
    }
    return -1;
}

// Find the gear parts slot holding the given gear part
s32 FieldInventoryFindGearPartsSlot(int gearPartId) {
    int i;

    for (i = 0; i < MAX_INVENTORY_ITEMS; i++) {
        if (g_pGameState->gearPartsIds[i] == gearPartId && g_pGameState->gearPartsQty[i] != 0) {
            return i;
        }
    }
    return -1;
}

// Inventory slot kind is encoded in the high byte of the script argument
// Get the array of inventory entry IDs for the given inventory kind
u_char* FieldInventoryGetIdsArray(int itemId) {
    switch (itemId >> 8) {
        case FIELD_INVENTORY_KIND_ITEM:
            return g_pGameState->itemIDs;
        case FIELD_INVENTORY_KIND_WEAPON:
            return g_pGameState->weaponIDs;
        case FIELD_INVENTORY_KIND_ACCESSORY:
            return g_pGameState->accessoryIDs;
        case FIELD_INVENTORY_KIND_GEAR_WEAPON:
            return g_pGameState->gearWeaponsIds;
        case FIELD_INVENTORY_KIND_GEAR_PARTS:
            return g_pGameState->gearPartsIds;
    }
    return 0;
}

// Get the array of inventory entry quantities for the given inventory kind
u_char* FieldInventoryGetQuantitiesArray(int itemId) {
    switch (itemId >> 8) {
        case FIELD_INVENTORY_KIND_ITEM:
            return g_pGameState->itemQuantities;
        case FIELD_INVENTORY_KIND_WEAPON:
            return g_pGameState->weaponQuantities;
        case FIELD_INVENTORY_KIND_ACCESSORY:
            return g_pGameState->accessoryQuantities;
        case FIELD_INVENTORY_KIND_GEAR_WEAPON:
            return g_pGameState->gearWeaponsQty;
        case FIELD_INVENTORY_KIND_GEAR_PARTS:
            return g_pGameState->gearPartsQty;
    }
    return 0;
}

// Find the inventory slot of the given kind holding the given ID
s32 FieldInventoryFindSlotById(s32 itemId) {
    switch (itemId >> 8) {
        case FIELD_INVENTORY_KIND_ITEM:
            return FieldInventoryFindItemSlot(itemId);
        case FIELD_INVENTORY_KIND_WEAPON:
            return FieldInventoryFindWeaponSlot(itemId - (FIELD_INVENTORY_KIND_WEAPON << 8));
        case FIELD_INVENTORY_KIND_ACCESSORY:
            return FieldInventoryFindAccessorySlot(itemId - (FIELD_INVENTORY_KIND_ACCESSORY << 8));
        case FIELD_INVENTORY_KIND_GEAR_WEAPON:
            return FieldInventoryFindGearWeaponSlot(itemId - (FIELD_INVENTORY_KIND_GEAR_WEAPON << 8));
        case FIELD_INVENTORY_KIND_GEAR_PARTS:
            return FieldInventoryFindGearPartsSlot(itemId - (FIELD_INVENTORY_KIND_GEAR_PARTS << 8));
    }
    return 0;
}

// Find the first unused inventory slot of the given kind
s32 FieldInventoryFindEmptySlotById(s32 itemId) {
    switch (itemId >> 8) {
        case FIELD_INVENTORY_KIND_ITEM:
            return FieldInventoryFindEmptyItemSlot();
        case FIELD_INVENTORY_KIND_WEAPON:
            return FieldInventoryFindEmptyWeaponSlot();
        case FIELD_INVENTORY_KIND_ACCESSORY:
            return FieldInventoryFindEmptyAccessorySlot();
        case FIELD_INVENTORY_KIND_GEAR_WEAPON:
            return FieldInventoryFindEmptyGearWeaponSlot();
        case FIELD_INVENTORY_KIND_GEAR_PARTS:
            return FieldInventoryFindEmptyGearPartsSlot();
    }
    return 0;
}

void FieldScriptVMHandlerResetActorMovement(void) {
    FieldResetCurrentActorMovement();
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

// Reset the movement of the actor the script VM is running on
void FieldResetCurrentActorMovement(void) {
    SpriteData* pSpriteData = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    ActorData* pActor = g_FieldScriptVMCurActor;
    u_short rotation = pActor->rotation.vx | ACTOR_HEADING_STOPPED;

    g_FieldScriptVMStopFlag = 1;
    pActor->moveModified.vx = 0;
    pActor->moveModified.vy = 0;
    pActor->moveModified.vz = 0;
    pActor->move.vx = 0;
    pActor->move.vy = 0;
    pActor->move.vz = 0;
    pActor->rotation.vy = rotation;
    pActor->rotation.vx = rotation;
    pSpriteData->step.x = 0;
    pSpriteData->step.z = 0;
    pSpriteData->moveSpeed = 0;
}

void FieldScriptVMHandlerSetControlAngle(void) {
    g_FieldControl.angle = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// Check if an actor is within a trigger zone when considering the entire scene projected to
// 2D, top-down. If so, call a script function.
void FieldScriptHandleTriggerZone2D(void) {
    ActorData* pActor;
    long actorPosition2D;
    long triggerPos2;
    long triggerPos3;
    long triggerPos4;
    long triggerPos1;
    int triggerIndex;
    FieldTriggerZone* pTrigger;

    triggerIndex = SCRIPT_READ_U8_REL(1);
    pActor = g_FieldActors[g_PlayerActorIndex].pActorData;

    // Pack Z and X position into a long for use w/ NormalClip
    actorPosition2D = (CONV_TO_GTE(pActor->position.vz) << 0x10) + CONV_TO_GTE(pActor->position.vx);
    
    // Consider trigger zone in 2D from a top-down
    triggerPos1 = (g_pFieldTriggerZones[triggerIndex].z0 << 0x10) + g_pFieldTriggerZones[triggerIndex].x0;
    triggerPos2 = (g_pFieldTriggerZones[triggerIndex].z1 << 0x10) + g_pFieldTriggerZones[triggerIndex].x1;
    triggerPos3 = (g_pFieldTriggerZones[triggerIndex].z2 << 0x10) + g_pFieldTriggerZones[triggerIndex].x2;
    triggerPos4 = (g_pFieldTriggerZones[triggerIndex].z3 << 0x10) + g_pFieldTriggerZones[triggerIndex].x3;
    
    if (NormalClip(triggerPos1, triggerPos2, actorPosition2D) >= 0 && 
        NormalClip(triggerPos2, triggerPos3, actorPosition2D) >= 0 && 
        NormalClip(triggerPos3, triggerPos4, actorPosition2D) >= 0 && 
        NormalClip(triggerPos4, triggerPos1, actorPosition2D) >= 0
    ) {
        // If we're inside the trigger zone, call script function based on argument
        if (g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth != SCRIPT_MAX_STACK_SIZE) {
            g_FieldScriptVMCurActor->scriptPointersStack[g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth] = g_FieldScriptVMCurActor->scriptInstructionPointer + 4;
            g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(2);
            g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth++;;
            return;
        }
    }
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

// Check if an actor is within a trigger zone, considering height of the trigger zone as well.
// If so, call a script function.
void FieldScriptHandleTriggerZone(void) {
    ActorData* pActor;
    int actorPositionY;
    long actorPosition2D;
    long triggerPos1;
    long triggerPos2;
    long triggerPos3;
    long triggerPos4;
    int triggerIndex;
    FieldTriggerZone* pTrigger;

    triggerIndex = SCRIPT_READ_U8_REL(1);
    pActor = g_FieldActors[g_PlayerActorIndex].pActorData;

    actorPositionY = CONV_TO_GTE(pActor->position.vy);
    if (g_pFieldTriggerZones[triggerIndex].y0 < actorPositionY && 
        (actorPositionY - pActor->height) < g_pFieldTriggerZones[triggerIndex].y0
    ) {
        triggerPos1 = (g_pFieldTriggerZones[triggerIndex].z0 << 0x10) + g_pFieldTriggerZones[triggerIndex].x0;
        triggerPos2 = (g_pFieldTriggerZones[triggerIndex].z1 << 0x10) + g_pFieldTriggerZones[triggerIndex].x1;
        triggerPos3 = (g_pFieldTriggerZones[triggerIndex].z2 << 0x10) + g_pFieldTriggerZones[triggerIndex].x2;
        triggerPos4 = (g_pFieldTriggerZones[triggerIndex].z3 << 0x10) + g_pFieldTriggerZones[triggerIndex].x3;
        actorPosition2D = (CONV_TO_GTE(pActor->position.vz) << 0x10) + CONV_TO_GTE(pActor->position.vx);

        if (
            NormalClip(triggerPos1, triggerPos2, actorPosition2D) >= 0 && 
            NormalClip(triggerPos2, triggerPos3, actorPosition2D) >= 0 && 
            NormalClip(triggerPos3, triggerPos4, actorPosition2D) >= 0 && 
            NormalClip(triggerPos4, triggerPos1, actorPosition2D) >= 0
        ) {
            // If we're inside the trigger zone, call script function based on argument
            if (g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth != SCRIPT_MAX_STACK_SIZE) {
                g_FieldScriptVMCurActor->scriptPointersStack[g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth] = g_FieldScriptVMCurActor->scriptInstructionPointer + 4;
                g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(2);
                g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth++;;
                return;
            }
        }
    }
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptCheckTriggerZone2D(void) {
    ActorData* pActor;
    long actorPosition2D;
    long triggerPos2;
    long triggerPos3;
    long triggerPos4;
    long triggerPos1;
    int triggerIndex;
    FieldTriggerZone* pTrigger;

    triggerIndex = SCRIPT_READ_U8_REL(1);
    pActor = g_FieldActors[g_PlayerActorIndex].pActorData;

    // Pack Z and X position into a long for use w/ NormalClip
    actorPosition2D = (CONV_TO_GTE(pActor->position.vz) << 0x10) + CONV_TO_GTE(pActor->position.vx);
    
    // Consider trigger zone in 2D from a top-down
    triggerPos1 = (g_pFieldTriggerZones[triggerIndex].z0 << 0x10) + g_pFieldTriggerZones[triggerIndex].x0;
    triggerPos2 = (g_pFieldTriggerZones[triggerIndex].z1 << 0x10) + g_pFieldTriggerZones[triggerIndex].x1;
    triggerPos3 = (g_pFieldTriggerZones[triggerIndex].z2 << 0x10) + g_pFieldTriggerZones[triggerIndex].x2;
    triggerPos4 = (g_pFieldTriggerZones[triggerIndex].z3 << 0x10) + g_pFieldTriggerZones[triggerIndex].x3;
    
    if (NormalClip(triggerPos1, triggerPos2, actorPosition2D) >= 0 && 
        NormalClip(triggerPos2, triggerPos3, actorPosition2D) >= 0 && 
        NormalClip(triggerPos3, triggerPos4, actorPosition2D) >= 0 && 
        NormalClip(triggerPos4, triggerPos1, actorPosition2D) >= 0
    ) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
        return;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(2);
    g_FieldScriptMaxInstructionCount += 1;
}

void FieldScriptCheckTriggerZone(void) {
    ActorData* pActor;
    int actorPositionY;
    long actorPosition2D;
    long triggerPos1;
    long triggerPos2;
    long triggerPos3;
    long triggerPos4;
    int triggerIndex;
    FieldTriggerZone* pTrigger;

    triggerIndex = SCRIPT_READ_U8_REL(1);
    pActor = g_FieldActors[g_PlayerActorIndex].pActorData;

    actorPositionY = CONV_TO_GTE(pActor->position.vy);
    if (g_pFieldTriggerZones[triggerIndex].y0 < actorPositionY && 
        (actorPositionY - pActor->height) < g_pFieldTriggerZones[triggerIndex].y0
    ) {
        triggerPos1 = (g_pFieldTriggerZones[triggerIndex].z0 << 0x10) + g_pFieldTriggerZones[triggerIndex].x0;
        triggerPos2 = (g_pFieldTriggerZones[triggerIndex].z1 << 0x10) + g_pFieldTriggerZones[triggerIndex].x1;
        triggerPos3 = (g_pFieldTriggerZones[triggerIndex].z2 << 0x10) + g_pFieldTriggerZones[triggerIndex].x2;
        triggerPos4 = (g_pFieldTriggerZones[triggerIndex].z3 << 0x10) + g_pFieldTriggerZones[triggerIndex].x3;
        actorPosition2D = (CONV_TO_GTE(pActor->position.vz) << 0x10) + CONV_TO_GTE(pActor->position.vx);

        if (
            NormalClip(triggerPos1, triggerPos2, actorPosition2D) >= 0 && 
            NormalClip(triggerPos2, triggerPos3, actorPosition2D) >= 0 && 
            NormalClip(triggerPos3, triggerPos4, actorPosition2D) >= 0 && 
            NormalClip(triggerPos4, triggerPos1, actorPosition2D) >= 0
        ) {
            g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
            return;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(2);
    g_FieldScriptMaxInstructionCount += 1;
}

void FieldProjectActorOriginToScreen(int* pScreenX, int* pScreenY) {
    SVECTOR origin;
    MATRIX transformMatrix;
    long sxy;
    long p;
    long flag;

    CompMatrix(&g_Scene.worldToScreenMatrix, &g_FieldActors[FieldScriptVMGetActorIndexOrDefault(1)].childMatrix, &transformMatrix);
    origin.vx = 0;
    origin.vy = 0;
    origin.vz = 0;
    SetRotMatrix(&transformMatrix);
    SetTransMatrix(&transformMatrix);
    RotTransPers(&origin, &sxy, &p, &flag);
    *pScreenY = ((short*)&sxy)[1];
    *pScreenX = ((short*)&sxy)[0];
}

void FieldScriptCheckActorOnScreenWithMargin(void) {
    int screenX;
    int screenY;

    FieldProjectActorOriginToScreen(&screenX, &screenY);
    if (g_FieldSkipCounter != 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
        return;
    }
    
    if ((screenY - FIELD_SCREEN_EDGE_MARGIN) < (SCREEN_HEIGHT - 2 * FIELD_SCREEN_EDGE_MARGIN + 1)
        && (screenX - FIELD_SCREEN_EDGE_MARGIN) < (SCREEN_WIDTH - 2 * FIELD_SCREEN_EDGE_MARGIN + 1)) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(2);
    }
    
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptCheckActorOnScreen(void) {
    int screenX;
    int screenY;

    FieldProjectActorOriginToScreen(&screenX, &screenY);
    if (g_FieldSkipCounter != 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
        return;
    }
    
    if ((screenY - 1) < (SCREEN_HEIGHT - 1) && (screenX - 1) < (SCREEN_WIDTH - 1)) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(2);
    }
    
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptCheckActorWalkmeshId(void) {
    ActorData* pActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        if (FieldScriptVMGetArgument(2) == pActor->walkmeshId) {
            g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
            return;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(4);
}

void FieldScriptCheckActorWalkmeshMaterial(void) {
    ActorData* pActor;
    u8 material;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        material = g_FieldWalkmeshTriangles[pActor->walkmeshId][pActor->walkmeshTriIds[pActor->walkmeshId]].material;
        if (FieldScriptVMGetArgument(2) == material) {
            g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
            return;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(4);
}

void FieldScriptCheckActorDistance(void) {
    ActorData* pActor;
    ActorData* pActorOther;
    FieldActor* pFieldActor;
    int distance;
    int actorIndex;

    actorIndex = FieldScriptVMGetActorIndex(1);
    if (actorIndex != ACTOR_ID_INVALID) {
        pFieldActor = &g_FieldActors[FieldScriptVMGetActorIndex(1)];
        
        pActor = g_FieldScriptVMCurFieldActor->pActorData;
        pActorOther = pFieldActor->pActorData;
        distance = FieldGetVec3Magnitude(
            CONV_TO_GTE(pActor->position.vx) - CONV_TO_GTE(pActorOther->position.vx), 
            CONV_TO_GTE(pActor->position.vy) - CONV_TO_GTE(pActorOther->position.vy), 
            CONV_TO_GTE(pActor->position.vz) - CONV_TO_GTE(pActorOther->position.vz)
        );
        
        if (distance < FieldScriptVMGetArgument(2)) {
            g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
            return;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(4);
}