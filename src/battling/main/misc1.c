#define CONTROLLER_VBLANKS_VOLATILE
#include "common.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "system/model.h"
#include "psyq/inline_c.h"
#include "battling/actor.h"
#include "battling/option.h"
#include "battling/hud.h"
#include "battling/text.h"
#include "system/sound.h"
#include "battling/vblank.h"
#include "battling/mode.h"
#include "battling/effect.h"
#include "main/game.h"
#include "system/memory.h"
#include "psyq/stdio.h"
#include "battling/model.h"
#include "battling/display.h"
#include "psyq/rand.h"

// The fastest the winner's model is turned.
#define BATTLE_RESULT_SPIN_STEP_MAX 128

extern void BattleSetScreenMode(int mode);

void BattleEndTutorial(void) {
    BattleSetScreenMode(BATTLE_SCREEN_MODE_TILE_BLACK);
    SystemStringFree(&g_BattleTutorialWindow);
}

s32 BattleRoundDivAwayFromZero(s32 target, s32 current, s32 divisor) {
    s32 delta;

    delta = target - current;
    if (delta < 0) {
        delta++;
        delta -= divisor;
    } else {
        delta--;
        delta += divisor;
    }
    return delta / divisor;
}

// The position every effect vector is placed against: the three 16.16 words of
// a long-word VECTOR.
extern VECTOR g_BattleCameraTarget;
extern s32 g_BattleScriptCameraYOffset;
extern s32 g_BattleScriptCursor;
extern s32 g_BattleScriptWait;

// Advances the camera anchor vx/vz/vy one step toward the vector's position.
void BattleStepCameraTargetTowardVector(VECTOR* pVec, s32 step) {
    g_BattleCameraTarget.vx += BattleRoundDivAwayFromZero(pVec->vx, g_BattleCameraTarget.vx, step);
    g_BattleCameraTarget.vz += BattleRoundDivAwayFromZero(pVec->vz, g_BattleCameraTarget.vz, step);
    g_BattleCameraTarget.vy += BattleRoundDivAwayFromZero(pVec->vy, g_BattleCameraTarget.vy + g_BattleScriptCameraYOffset, step);
}
extern VECTOR g_BattleCameraPos;

// Moves the camera to within 0x3D00 of the vector: the three step deltas are clamped
// as one offset before they are added back.
void BattleMoveCameraPosTowardVector(VECTOR* pVec, s32 step) {
    VECTOR delta;

    delta.vx = BattleRoundDivAwayFromZero(pVec->vx, g_BattleCameraPos.vx, step);
    delta.vy = BattleRoundDivAwayFromZero(pVec->vy, g_BattleCameraPos.vy, step);
    delta.vz = BattleRoundDivAwayFromZero(pVec->vz, g_BattleCameraPos.vz, step);
    BattleMovePointInsideRadius(&g_BattleCameraPos, &delta, BATTLE_CAMERA_ARENA_RADIUS);
    g_BattleCameraPos.vx += delta.vx;
    g_BattleCameraPos.vy += delta.vy;
    g_BattleCameraPos.vz += delta.vz;
}


extern VECTOR g_BattleScriptCameraFocus;
// The actors' angle, +0x54: as a member of g_BattleActor0/1, BattleUpdateScriptCamera does not match.
extern s32 g_BattleActor1Angle;
extern s32 g_BattleActor0Angle;

extern void BattleStepCameraTargetTowardVector(VECTOR* pVec, s32 step);
extern void BattleMoveCameraPosTowardVector(VECTOR* pVec, s32 step);
extern void BattleAimCameraAtCombatants(VECTOR* pA, VECTOR* pB);
extern s32 BattleGetFloorHeightAtPosition(VECTOR* pVec, s32 mode);

// g_BattleScriptCameraMode, set by BATTLE_SCRIPT_OP_SET_CAMERA_MODE.
#define BATTLE_SCRIPT_CAMERA_COMBATANTS 0
#define BATTLE_SCRIPT_CAMERA_ACTOR1 1
#define BATTLE_SCRIPT_CAMERA_ACTOR0 2
#define BATTLE_SCRIPT_CAMERA_BEHIND_ACTOR1_HIGH 3
#define BATTLE_SCRIPT_CAMERA_BEHIND_ACTOR1_LOW 4
#define BATTLE_SCRIPT_CAMERA_ACTOR0_CLOSE 5

// Places the effect vector (a stack VECTOR) and the camera for the placement
// mode g_BattleScriptCameraMode names: recentres the tutorial message, or snaps
// the camera onto the front actor.
void BattleUpdateScriptCamera(s32 mode) {
    VECTOR vec;
    s32 maxCameraY;
    s32 floorLimit;
    s32 baseY;

    switch (mode) {
    case BATTLE_SCRIPT_CAMERA_COMBATANTS:
        BattleAimCameraAtCombatants(&g_BattleActor1.position, &g_BattleActor0.position);
        break;
    case BATTLE_SCRIPT_CAMERA_ACTOR1:
        vec = g_BattleActor1.position;
        goto place_message;
    case BATTLE_SCRIPT_CAMERA_ACTOR0:
        vec = g_BattleActor0.position;
    place_message:
        vec.vy -= 0xA0;
        g_BattleScriptCameraYOffset = 0;
        BattleStepCameraTargetTowardVector(&vec, 4);
        break;
    case BATTLE_SCRIPT_CAMERA_BEHIND_ACTOR1_HIGH:
        g_BattleScriptCameraYOffset = 0xA0;
        goto place_follow;
    case BATTLE_SCRIPT_CAMERA_BEHIND_ACTOR1_LOW:
        g_BattleScriptCameraYOffset = 0x80;
    place_follow:
        vec = g_BattleScriptCameraFocus;
        vec.vy += g_BattleScriptCameraYOffset;
        BattleStepCameraTargetTowardVector(&vec, 0x10);
        vec.vx = g_BattleActor1.position.vx + ((rcos(g_BattleActor1Angle + 0xA80) * 0xD0) >> 12);
        vec.vy = g_BattleActor1.position.vy - (g_BattleScriptCameraYOffset + 0x20);
        vec.vz = g_BattleActor1.position.vz + ((rsin(g_BattleActor1Angle + 0xA80) * 0xD0) >> 12);
        BattleMoveCameraPosTowardVector(&vec, 0x46);
        floorLimit = BattleGetFloorHeightAtPosition(&g_BattleCameraPos, 0) - 0x40;
        maxCameraY = floorLimit - g_BattleScriptCameraYOffset;
        if (maxCameraY < g_BattleCameraPos.vy) {
            g_BattleCameraPos.vy = maxCameraY;
        }
        break;
    case BATTLE_SCRIPT_CAMERA_ACTOR0_CLOSE:
        g_BattleCameraTarget.vx = g_BattleActor0.position.vx;
        g_BattleCameraTarget.vy = g_BattleActor0.position.vy - 0xC0;
        g_BattleCameraTarget.vz = g_BattleActor0.position.vz;
        g_BattleCameraPos.vx = g_BattleCameraTarget.vx + ((rcos(g_BattleActor0Angle + 0x900) * 0xE0) >> 12);
        g_BattleCameraPos.vy = g_BattleActor0.position.vy - 0xD0;
        g_BattleCameraPos.vz = g_BattleCameraTarget.vz + ((rsin(g_BattleActor0Angle + 0x900) * 0xE0) >> 12);
        break;
    }
}



// Places the battle state's anchor, the actor at g_BattleActor0 and the camera
// around the midpoint of the first two, offset by the amount the mode picks.
void BattleRecenterViewPositions(s32 mode) {
    VECTOR pos1;
    VECTOR pos0;
    VECTOR camera;
    VECTOR offset;

    pos1 = g_BattleActor1.position;
    pos0 = g_BattleActor0.position;
    camera = g_BattleCameraPos;
    offset = pos1;
    offset.vx += pos0.vx;
    offset.vy += pos0.vy;
    offset.vz += pos0.vz;
    offset.vx /= 2;
    offset.vy /= 2;
    offset.vz /= 2;
    pos1.vx -= offset.vx;
    pos1.vy -= offset.vy;
    pos1.vz -= offset.vz;
    pos0.vx -= offset.vx;
    pos0.vy -= offset.vy;
    pos0.vz -= offset.vz;
    camera.vx -= offset.vx;
    camera.vy -= offset.vy;
    camera.vz -= offset.vz;
    switch (mode) {
    case 0:
        offset.vx = 0x4000;
        offset.vy = 0;
        offset.vz = 0x4000;
        break;
    case 1:
        offset.vx = 0x6000;
        offset.vy = 0;
        offset.vz = 0x6000;
        break;
    case 2:
        offset.vx = 0x2000;
        offset.vy = 0;
        offset.vz = 0x2000;
        break;
    case 3:
        offset.vx = 0x4000;
        offset.vy = 0;
        offset.vz = 0x2400;
        break;
    }
    pos1.vx += offset.vx;
    pos1.vy += offset.vy;
    pos1.vz += offset.vz;
    pos0.vx += offset.vx;
    pos0.vy += offset.vy;
    pos0.vz += offset.vz;
    camera.vx += offset.vx;
    camera.vy += offset.vy;
    camera.vz += offset.vz;
    pos1.vy = 0;
    pos0.vy = 0;
    camera.vy = -0x300;
    g_BattleActor1.position = pos1;
    g_BattleActor0.position = pos0;
    g_BattleCameraPos = camera;
    BattleClearSpriteTables();
}

void BattleStartScript(s32 script) {
    g_BattleScriptCursor = script;
    g_BattleActor1.distance = 0;
    g_BattleActor0.distance = 0;
    g_BattleScriptWait = 0;
    g_BattleActor1.flags &= ~BATTLE_ACTOR_FLAG_DASHING;
    g_BattleActor0.flags &= ~BATTLE_ACTOR_FLAG_DASHING;
}

extern s32 g_BattleFacingAngle;

s32 BattleActorSteerTowardMapCenter(BattlingActor* pActor) {
    VECTOR fromCenter;
    s32 angle;

    fromCenter = pActor->position;
    fromCenter.vx -= BATTLE_SCENE_ORIGIN_OFFSET;
    fromCenter.vz -= BATTLE_SCENE_ORIGIN_OFFSET;
    angle = ratan2(fromCenter.vx, fromCenter.vz) & 0xFFF;
    if (angle >= 0x201) {
        pActor->targetAngle = BATTLE_ANGLE_HALF_TURN - g_BattleFacingAngle;
    } else {
        pActor->targetAngle = BATTLE_ANGLE_THREE_QUARTER_TURN - g_BattleFacingAngle;
    }
    pActor->distance = 0xFF;
    pActor->facingOffset = 0;
    return 0;
}

extern BattlingActor* g_pBattleScriptActor;
extern s16 g_BattleScriptGaugePoints;
extern s32 g_BattleActorDistance2D;
extern s32 g_BattleScriptCameraMode;
extern s32 g_BattleEventStep;
extern s32 g_BattleMessageIndex;
extern s32 g_BattleWindowTargetX;
extern s32 g_BattleWindowPosX;
extern s32 g_BattleWindowTargetY;
extern s32 g_BattleWindowPosY;
extern u8 g_BattleWindowPrimsEnabled;
extern void BattleResetMessageQueue(BattlingActor* pActor);
extern void BattleRecenterViewPositions(s32 mode);
extern s32 BattleRunScriptSubcommand(s32 mode);

// The battle script g_BattleScriptCursor walks: an opcode byte, then up to two
// operand bytes. The two stop distances a turn opcode waits for, and the distance
// a started turn sets on the actor.
#define BATTLE_SCRIPT_OPCODE 0
#define BATTLE_SCRIPT_OPERAND0 1
#define BATTLE_SCRIPT_OPERAND1 2
#define BATTLE_TURN_DISTANCE 0xF0
#define BATTLE_TURN_NEAR_DISTANCE 0x100
#define BATTLE_TURN_MID_DISTANCE 0x400
#define BATTLE_TURN_FAR_DISTANCE 0x800

// The opcodes. 9 queues the same message as BACKSTEP; 16 and 17 do nothing and do not move
// the cursor. No page of g_BattleTutorialScript, as extracted, uses 9, 16 or 17.
#define BATTLE_SCRIPT_OP_END 0
#define BATTLE_SCRIPT_OP_WAIT 1
#define BATTLE_SCRIPT_OP_SELECT_ACTOR1 2
#define BATTLE_SCRIPT_OP_SELECT_ACTOR0 3
#define BATTLE_SCRIPT_OP_RESET_MESSAGES 4
#define BATTLE_SCRIPT_OP_ATTACK_TRIANGLE 5
#define BATTLE_SCRIPT_OP_ATTACK_CIRCLE 6
#define BATTLE_SCRIPT_OP_JUMP 7
#define BATTLE_SCRIPT_OP_SHOT 8
#define BATTLE_SCRIPT_OP_BACKSTEP_ALIAS 9
#define BATTLE_SCRIPT_OP_BACKSTEP 10
#define BATTLE_SCRIPT_OP_APPROACH 11
#define BATTLE_SCRIPT_OP_BACK_OFF 12
#define BATTLE_SCRIPT_OP_BACK_OFF_ON_MAP 13
// The sidesteps steer as the d-pad's left and right do (targetAngle a quarter turn either way
// from the target).
#define BATTLE_SCRIPT_OP_SIDESTEP_LEFT 14
#define BATTLE_SCRIPT_OP_SIDESTEP_RIGHT 15
#define BATTLE_SCRIPT_OP_UNUSED_16 16
#define BATTLE_SCRIPT_OP_UNUSED_17 17
#define BATTLE_SCRIPT_OP_SHOW_MESSAGE 18
#define BATTLE_SCRIPT_OP_CLEAR_MESSAGE 19
#define BATTLE_SCRIPT_OP_DASH_SIDESTEP_LEFT 20
#define BATTLE_SCRIPT_OP_MOVE_WINDOW 21
#define BATTLE_SCRIPT_OP_SUBCOMMAND 22
#define BATTLE_SCRIPT_OP_SET_CAMERA_MODE 23
#define BATTLE_SCRIPT_OP_SET_EVENT_STEP 24
#define BATTLE_SCRIPT_OP_WAIT_CIRCLE 25
#define BATTLE_SCRIPT_OP_WAIT_PAGE_BREAK 26
#define BATTLE_SCRIPT_OP_RESET_WINDOW 27
#define BATTLE_SCRIPT_OP_REFILL_GAUGE 28
#define BATTLE_SCRIPT_OP_DRAIN_GAUGE 29
#define BATTLE_SCRIPT_OP_END_TUTORIAL 30
#define BATTLE_SCRIPT_OP_SET_GAUGE_POINTS 31
#define BATTLE_SCRIPT_OP_SET_SCRIPT_GAUGE_POINTS 32
#define BATTLE_SCRIPT_OP_RECENTER_VIEW 33
#define BATTLE_SCRIPT_OP_SET_GUARD 34

// The battle script interpreter: runs commands until one has to wait for a later frame.
// No value is returned, but the return type has to be int.
int BattleRunScript(void) {
    BattlingActor* pActor;
    s32 stopCode;

    pActor = g_pBattleScriptActor;
    pActor->distance = 0;
    if (g_BattleScriptGaugePoints != 0) {
        if (g_BattleScriptGaugePoints < pActor->gaugePoints) {
            g_BattleScriptGaugePoints = pActor->gaugePoints;
        }
        pActor->gaugePoints = g_BattleScriptGaugePoints;
    }
    for (;;) {
        switch (((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPCODE]) {
        case BATTLE_SCRIPT_OP_END:
            return;
        case BATTLE_SCRIPT_OP_WAIT:
            if (g_BattleScriptWait != 0) {
                if (--g_BattleScriptWait != 0) {
                    return;
                }
                g_BattleScriptCursor += 2;
            } else {
                g_BattleScriptWait = ((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0];
                return;
            }
            break;
        case BATTLE_SCRIPT_OP_SELECT_ACTOR1:
            pActor = g_pBattleScriptActor = &g_BattleActor1;
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_SELECT_ACTOR0:
            pActor = g_pBattleScriptActor = &g_BattleActor0;
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_RESET_MESSAGES:
            BattleResetMessageQueue(pActor);
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_ATTACK_TRIANGLE:
            BattleQueueMessage(pActor, BATTLE_MESSAGE_ATTACK_TRIANGLE);
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_ATTACK_CIRCLE:
            BattleQueueMessage(pActor, BATTLE_MESSAGE_ATTACK_CIRCLE);
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_SHOT:
            BattleQueueMessage(pActor, BATTLE_MESSAGE_SHOT);
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_JUMP:
            BattleQueueMessage(pActor, BATTLE_MESSAGE_JUMP);
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_BACKSTEP:
            BattleQueueMessage(pActor, BATTLE_MESSAGE_BACKSTEP);
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_BACKSTEP_ALIAS:
            BattleQueueMessage(pActor, BATTLE_MESSAGE_BACKSTEP);
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_APPROACH:
            if (g_BattleActorDistance2D >= BATTLE_TURN_NEAR_DISTANCE) {
                pActor->distance = BATTLE_TURN_DISTANCE;
                pActor->targetAngle = 0;
                pActor->facingOffset = 0;
                return;
            }
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_BACK_OFF:
            if (g_BattleActorDistance2D < BATTLE_TURN_MID_DISTANCE + 1) {
                pActor->distance = BATTLE_TURN_DISTANCE;
                pActor->targetAngle = BATTLE_ANGLE_HALF_TURN;
                pActor->facingOffset = 0;
                return;
            }
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_BACK_OFF_ON_MAP:
            if (BattleCheckPositionPastMapCenter(&pActor->position) != 0) {
                BattleActorSteerTowardMapCenter(pActor);
                return;
            }
            if (g_BattleActorDistance2D < BATTLE_TURN_FAR_DISTANCE + 1) {
                pActor->distance = BATTLE_TURN_DISTANCE;
                pActor->targetAngle = BATTLE_ANGLE_HALF_TURN;
                pActor->facingOffset = 0;
                return;
            }
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_SIDESTEP_RIGHT:
            if (g_BattleScriptWait != 0) {
                if (--g_BattleScriptWait != 0) {
                    pActor->distance = BATTLE_TURN_DISTANCE;
                    pActor->targetAngle = BATTLE_ANGLE_QUARTER_TURN;
                    pActor->facingOffset = 0;
                    return;
                }
                g_BattleScriptCursor += 2;
            } else {
                g_BattleScriptWait = ((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0];
                return;
            }
            break;
        case BATTLE_SCRIPT_OP_SIDESTEP_LEFT:
            if (g_BattleScriptWait != 0) {
                if (--g_BattleScriptWait != 0) {
                    pActor->distance = BATTLE_TURN_DISTANCE;
                    pActor->targetAngle = -BATTLE_ANGLE_QUARTER_TURN;
                    pActor->facingOffset = 0;
                    return;
                }
                g_BattleScriptCursor += 2;
            } else {
                g_BattleScriptWait = ((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0];
                return;
            }
            break;
        case BATTLE_SCRIPT_OP_DASH_SIDESTEP_LEFT:
            if (g_BattleScriptWait != 0) {
                if (--g_BattleScriptWait != 0) {
                    pActor->distance = BATTLE_TURN_DISTANCE;
                    pActor->targetAngle = -BATTLE_ANGLE_QUARTER_TURN;
                    pActor->facingOffset = 0;
                    pActor->flags |= BATTLE_ACTOR_FLAG_DASHING;
                    return;
                }
                g_BattleScriptCursor += 2;
            } else {
                g_BattleScriptWait = ((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0];
                return;
            }
            break;
        case BATTLE_SCRIPT_OP_SHOW_MESSAGE:
            g_BattleScriptCursor++;
            g_BattleMessageIndex = *(u8*)g_BattleScriptCursor;
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_CLEAR_MESSAGE:
            SystemStringClearStateFlags(&g_BattleMessageWindow);
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_RESET_WINDOW:
            g_BattleWindowTargetX = 0xA0;
            g_BattleWindowPosX = 0xA0;
            g_BattleWindowPrimsEnabled = 0;
            g_BattleWindowTargetY = 0x6D;
            g_BattleWindowPosY = 0x6D;
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_MOVE_WINDOW:
            g_BattleWindowTargetX = ((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0] << 1;
            g_BattleWindowTargetY = ((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND1];
            g_BattleWindowPrimsEnabled = 1;
            g_BattleScriptCursor += 3;
            break;
        case BATTLE_SCRIPT_OP_SUBCOMMAND:
            BattleRunScriptSubcommand(((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0]);
            g_BattleScriptCursor += 2;
            break;
        case BATTLE_SCRIPT_OP_SET_CAMERA_MODE:
            g_BattleScriptCameraMode = ((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0];
            g_BattleScriptCursor += 2;
            break;
        case BATTLE_SCRIPT_OP_SET_EVENT_STEP:
            g_BattleEventStep = ((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0];
            g_BattleScriptCursor += 2;
            break;
        case BATTLE_SCRIPT_OP_WAIT_CIRCLE:
            if (SystemStringGetStopCode(&g_BattleMessageWindow) == 0) {
                return;
            }
            if ((g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) == 0) {
                return;
            }
            if (SystemStringGetStopCode(&g_BattleMessageWindow) == 1) {
                g_BattleScriptCursor++;
            }
            SystemStringClearStateFlags(&g_BattleMessageWindow);
            break;
        case BATTLE_SCRIPT_OP_WAIT_PAGE_BREAK:
            if (SystemStringGetStopCode(&g_BattleMessageWindow) == 0) {
                return;
            }
            if ((g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) == 0) {
                return;
            }
            stopCode = SystemStringGetStopCode(&g_BattleMessageWindow);
            if (stopCode >= 4) {
                return;
            }
            if (stopCode < 2) {
                return;
            }
            SystemStringClearStateFlags(&g_BattleMessageWindow);
            g_BattleScriptCursor++;
            return;
        case BATTLE_SCRIPT_OP_REFILL_GAUGE:
            if (((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0] != 0) {
                pActor->pTarget->gaugeValue = pActor->pTarget->gaugeMax;
            } else {
                pActor->gaugeValue = pActor->gaugeMax;
            }
            g_BattleScriptCursor += 2;
            break;
        case BATTLE_SCRIPT_OP_DRAIN_GAUGE:
            if (((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0] != 0) {
                pActor->pTarget->gaugeValue = 1;
            } else {
                pActor->gaugeValue = 1;
            }
            g_BattleScriptCursor += 2;
            break;
        case BATTLE_SCRIPT_OP_END_TUTORIAL:
            BattleEndTutorial();
            g_BattleScriptCursor++;
            break;
        case BATTLE_SCRIPT_OP_SET_GAUGE_POINTS:
            pActor->gaugePoints = ((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0] << 4;
            g_BattleScriptCursor += 2;
            break;
        case BATTLE_SCRIPT_OP_SET_SCRIPT_GAUGE_POINTS:
            g_BattleScriptGaugePoints = ((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0] << 4;
            g_BattleScriptCursor += 2;
            break;
        case BATTLE_SCRIPT_OP_RECENTER_VIEW:
            BattleRecenterViewPositions(((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0]);
            g_BattleScriptCursor += 2;
            break;
        case BATTLE_SCRIPT_OP_SET_GUARD:
            if (((u8*)g_BattleScriptCursor)[BATTLE_SCRIPT_OPERAND0] != 0) {
                pActor->flags |= BATTLE_ACTOR_FLAG_GUARD_INPUT;
            } else {
                pActor->flags &= ~BATTLE_ACTOR_FLAG_GUARD_INPUT;
                pActor->flags &= ~BATTLE_ACTOR_FLAG_GUARD_FRAMES_MASK;
            }
            g_BattleScriptCursor += 2;
            break;
        case BATTLE_SCRIPT_OP_UNUSED_16:
        case BATTLE_SCRIPT_OP_UNUSED_17:
            break;
        default:
            return;
        }
        continue;
    }
}













extern s32 g_BattleWindowPosX;
extern s32 g_BattleWindowPosY;
extern u8 g_BattleDrawBufferIndex;
extern DR_TPAGE g_BattleTpagePrims[];

void BattleQueueSpriteAndTpagePrims(void* pOt) {
    BattleDrawBuffer* pBuffer;

    pBuffer = g_BattleDrawSlot;
    *(s32*)&pBuffer->sprite.x0 = g_BattleWindowPosX | (g_BattleWindowPosY << 16);
    AddPrim(pOt, &pBuffer->sprite);
    AddPrim(pOt, &g_BattleTpagePrims[g_BattleDrawBufferIndex]);
}


void BattleLoadTextureTimAndPrims(BattleTextureArchive* pArchive) {
    TIM_IMAGE tim;
    u_short tpage;
    u16 vramX;
    s16* pClut;
    RECT rect; // retail's frame has eight bytes the C never touches

    OpenTIM(pArchive->pWindowTim);
    ReadTIM(&tim);
    pClut = (s16*)tim.caddr;
    pClut[0] = 0;
    pClut[2] = -0x8000;
    pClut[3] = -1;
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    tpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    SetDrawTPage(g_BattleTpagePrims, 0, 0, tpage);
    g_BattleTpagePrims[1] = g_BattleTpagePrims[0];
    vramX = *(u16*)tim.prect;
    g_BattleDrawBuffers[0].sprite.u0 = (vramX & 0x3F) * 4;
    g_BattleDrawBuffers[0].sprite.v0 = ((u16*)tim.prect)[1];
    g_BattleDrawBuffers[0].sprite.clut = GetClut(tim.crect->x, tim.crect->y);
    g_BattleDrawBuffers[1].sprite = g_BattleDrawBuffers[0].sprite;
}
extern s32 g_BattleMessageIndex;
extern s32 g_BattleMessageShownIndex;

extern void SystemStringInit(SystemString* pString, s16 vramX, s16 vramY, s16 x, s16 y, s16 maxWidth, s16 maxRows);

void BattleInitMessageWindow(void) {
    g_BattleMessageShownIndex = -1;
    g_BattleMessageIndex = 0;
    SystemStringInit(&g_BattleMessageWindow, 0x140, 0x30, 0x1C, 0x9A, 0x40, 4);
}

extern u8 g_BattleTutorialWindowEnabled;
extern s32 g_BattleWindowTargetX;
extern s32 g_BattleWindowPosX;
extern s32 g_BattleWindowTargetY;
extern s32 g_BattleWindowPosY;
extern s16 g_BattleScriptGaugePoints;
extern void BattlePlaySoundEffectById(s32 id);

// .data

// The tutorial's script for BattleRunScript: bytecode, all pages in one stream, each closed by
// zero (end) bytes. An opcode byte is followed by its operands.
extern u8 g_BattleTutorialScript[];
INCLUDE_ASSET(.data, object, g_BattleTutorialScript, "disc/battling.bin", 0x21448, 0x124)

// Where each tutorial page starts in g_BattleTutorialScript, by BattleSelectTutorialPage's page.
u8* g_BattleTutorialScriptEntryPoints[] = {
    &g_BattleTutorialScript[0x34],
    &g_BattleTutorialScript[0x08],
    &g_BattleTutorialScript[0x0C],
    &g_BattleTutorialScript[0x74],
    &g_BattleTutorialScript[0xA8],
    &g_BattleTutorialScript[0x38],
    &g_BattleTutorialScript[0xD8],
    &g_BattleTutorialScript[0x104],
    &g_BattleTutorialScript[0x11C],
    &g_BattleTutorialScript[0x04],
};

// Starts a tutorial page's script. Page 0 is the menu: it shows the tutorial window and moves the
// message window down to its last two rows.
void BattleSelectTutorialPage(u32 page) {
    g_BattleTutorialWindowEnabled = page < 1;
    if (page == 0) {
        BattlePlaySoundEffectById(0x37);
        g_BattleMessageWindow.maxRows = 2;
        g_BattleMessageWindow.y = 0xB4;
    } else {
        g_BattleMessageWindow.maxRows = 4;
        g_BattleMessageWindow.y = 0x9A;
    }
    BattleStartScript((s32)g_BattleTutorialScriptEntryPoints[page]);
    g_BattleWindowTargetX = 0xA0;
    g_BattleWindowPosX = 0xA0;
    g_BattleWindowTargetY = 0x6D;
    g_BattleWindowPosY = 0x6D;
    g_BattleScriptGaugePoints = 0;
    g_BattleActor1.gaugeValue = g_BattleActor1.gaugeMax;
    g_BattleActor0.gaugeValue = g_BattleActor0.gaugeMax;
}


extern s32 g_BattleMode;
extern u8 g_BattleRubberBandEnabled;
extern s32 D_800925DC;
extern u8 g_BattleTutorialLineOffset;
extern s32 g_BattleScriptCameraMode;
extern s32 g_BattleEventStep;

void BattleInitTutorialMessage(void) {
    g_BattleOptionBytes.player1ComControlled = 0;
    g_BattleOptionBytes.player2ComControlled = 0;
    BattleSetScreenMode(BATTLE_SCREEN_MODE_TUTORIAL);
    g_BattleMode = BATTLE_MODE_TUTORIAL;
    g_BattleRubberBandEnabled = 0;
    SystemStringInit(&g_BattleTutorialWindow, 0x140, 0x70, 0xA2, 0x2A, 0x1C, 8);
    SystemStringPushBuffer(&g_BattleTutorialWindow, GetStringEntry(g_BattleMessageStringTable, 0x42));
    g_BattleTutorialWindow.glyphsPerStep = 0x1E;
    D_800925DC = 0;
    BattleStartScript((s32)&g_BattleTutorialScript[0]);
    g_BattleTutorialLineOffset = 0;
    g_BattleScriptCameraMode = BATTLE_SCRIPT_CAMERA_COMBATANTS;
    g_BattleEventStep = 0;
    BattleSelectTutorialPage(9);
}

extern u8 g_BattleWindowPrimsEnabled;
extern s32 g_BattleFrameCounter;
extern void BattleUpdateFight(BattlingActor* pActor1, BattlingActor* pActor0);

// The tutorial text has this many lines; the pad scrolls the window's first line.
#define BATTLE_TUTORIAL_LINE_COUNT 8

/* The per-frame tutorial drawing/text step. The line offset is stepped as an
   unsigned byte (lbu/addiu/sb) and read back as a signed one when it is clamped
   and handed to SystemStringSetHighlightRow (lb), so the three casts are what makes
   gcc choose the sign-extending load. g_BattleScriptCursor is held as an s32 by
   BattleStartScript, so the script byte it points at is read through a
   cast rather than through a typed cursor.
*/
void BattleUpdateTutorialScreen(void) {
    SystemString* pMsg;
    SystemString* pWindow;
    u8* pOpcode;

    if (g_BattleWindowPrimsEnabled != 0) {
        if ((g_BattleFrameCounter & 4) != 0) {
            BattleQueueSpriteAndTpagePrims(g_BattleRootOrderingTable);
        }
    }
    ControllerMergeStates();
    pMsg = &g_BattleMessageWindow;
    if (g_BattleTutorialWindowEnabled != 0) {
        if (g_C1ButtonStatePressRepeat & CTRL_BTN_UP) {
            BattlePlaySoundEffectById(BATTLE_SOUND_CURSOR);
            g_BattleTutorialLineOffset--;
        }
        if (g_C1ButtonStatePressRepeat & CTRL_BTN_DOWN) {
            BattlePlaySoundEffectById(BATTLE_SOUND_CURSOR);
            g_BattleTutorialLineOffset++;
        }
        if ((s8)g_BattleTutorialLineOffset >= BATTLE_TUTORIAL_LINE_COUNT) {
            g_BattleTutorialLineOffset = 0;
        }
        if ((s8)g_BattleTutorialLineOffset < 0) {
            g_BattleTutorialLineOffset = BATTLE_TUTORIAL_LINE_COUNT - 1;
        }
        pWindow = &g_BattleTutorialWindow;
        SystemStringSetColor(pWindow, (g_BattleFrameCounter * 7) & 0x3F, 0xC0, 0x10);
        SystemStringSetHighlightRow(pWindow, (s8)g_BattleTutorialLineOffset);
        if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
            BattlePlaySoundEffectById(BATTLE_SOUND_CONFIRM);
            BattleSelectTutorialPage((s8)g_BattleTutorialLineOffset + 1);
            SystemStringReset(pMsg);
        }
    }
    pOpcode = (u8*)g_BattleScriptCursor;
    if (*pOpcode == 0) {
        BattleSelectTutorialPage(0);
    }
    BattleRunScript();
    g_BattleWindowPosX += BattleRoundDivAwayFromZero(g_BattleWindowTargetX, g_BattleWindowPosX, 4);
    g_BattleWindowPosY += BattleRoundDivAwayFromZero(g_BattleWindowTargetY, g_BattleWindowPosY, 4);
    if (g_BattleTutorialWindowEnabled != 0) {
        SystemStringUpdateAndDraw(&g_BattleTutorialWindow, g_BattleRootOrderingTable, g_BattleDrawBufferIndex);
    }
    if (g_BattleMessageIndex != g_BattleMessageShownIndex) {
        pMsg->glyphsPerStep = 3;
        SystemStringReset(pMsg);
        SystemStringPushBuffer(pMsg, GetStringEntry(g_BattleMessageStringTable, g_BattleMessageIndex));
        g_BattleMessageShownIndex = g_BattleMessageIndex;
    }
    BattleUpdateFight(&g_BattleActor1, &g_BattleActor0);
    BattleUpdateScriptCamera(g_BattleScriptCameraMode);
}

#define BATTLE_GRID_NEIGHBOUR_COUNT 8
#define BATTLE_GRID_CELL_STEP 0xC0
// A neighbour has to be this much lower before the actor steps into it, and the
// walk gives up after this many steps.
#define BATTLE_GRID_WALK_TOLERANCE 0x40
#define BATTLE_GRID_WALK_MAX_STEPS 20

// The eight cells around a battle grid cell, as the (x, z) step from the cell to
// each neighbour in BATTLE_GRID_CELL_STEP units: the x column is g_BattleGridNeighbourSteps and
// the z column four bytes behind the next entry, so both are walked with a
// two-word stride. Retail reaches the x column through the symbol and keeps a
// pointer to the z column, which it re-forms for the final step; that is the
// shape the (i * 2) subscripts and pStepZ below reproduce (the same table spelled
// as an array of a two-field struct measures 82.12%). g_BattleGridNeighbourStepZ is the z column
// (0x80091084 + 4) and cannot be folded into g_BattleGridNeighbourSteps: spelled
// as &g_BattleGridNeighbourSteps[1] gcc derives it from the x-column base (one
// addiu s8,s8,4 in the prologue) and stops re-forming it for the final step, which
// is 96.31% at the exact 488 bytes against this spelling's 100.00%. The table is defined
// here, so the z column's symbol is made with an assembler .set.
extern s32 g_BattleGridNeighbourStepZ[];
__asm__(".globl g_BattleGridNeighbourStepZ\n"
        "\t.set g_BattleGridNeighbourStepZ, g_BattleGridNeighbourSteps + 4\n");

// .data
s32 g_BattleGridNeighbourSteps[] = {
    -1, -1,
    0, -1,
    1, -1,
    -1, 0,
    1, 0,
    -1, 1,
    0, 1,
    1, 1,
};

// Walks the actor's position down the battle grid, one grid cell at a time, as
// long as a lower neighbour cell exists, then stamps the height it ended on and
// the grid cell type it is standing in.
/* Walks the actor down the grid: while a neighbouring cell is a tolerance lower
   than the height it is standing at, step into the lowest neighbour, and stamp
   the height and cell type it ended on. pActor and pStepZ are the two copies
   retail keeps of a pointer it also needs outside the loop.
*/
void BattleActorWalkDownGrid(BattlingActor* pWalker) {
    BattlingActor* pActor;
    s32* pStepZ;
    VECTOR neighbourPos;
    s32 lowestIndex;
    s32 lowestY;
    s32 steps;
    s32 i;
    s32 height;

    pActor = pWalker;
    pStepZ = g_BattleGridNeighbourStepZ;
    steps = 0;
    do {
        lowestY = pActor->position.vy = BattleGetFloorHeightAtPosition(&pActor->position, 1);
        for (i = 0; i < BATTLE_GRID_NEIGHBOUR_COUNT; i++) {
            neighbourPos = pActor->position;
            neighbourPos.vx += g_BattleGridNeighbourSteps[i * 2] * BATTLE_GRID_CELL_STEP;
            neighbourPos.vz += pStepZ[i * 2] * BATTLE_GRID_CELL_STEP;
            height = BattleGetFloorHeightAtPosition(&neighbourPos, 1);
            if (height < lowestY - BATTLE_GRID_WALK_TOLERANCE) {
                lowestIndex = i;
                lowestY = height;
            }
        }
        if (lowestY >= pActor->position.vy - BATTLE_GRID_WALK_TOLERANCE) {
            pActor->position.vy = BattleGetFloorHeightAtPosition(&pActor->position, 1);
            break;
        }
        pActor->position.vx -= g_BattleGridNeighbourSteps[lowestIndex * 2] * BATTLE_GRID_CELL_STEP;
        pActor->position.vz -= pStepZ[lowestIndex * 2] * BATTLE_GRID_CELL_STEP;
        steps++;
    } while (steps < BATTLE_GRID_WALK_MAX_STEPS);
    pWalker->floorY = BattleGetFloorHeightAtPosition(&pWalker->position, 1);
    pWalker->flags = (pWalker->flags & ~BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) |
               (((BattleGetGridCellAtPosition(&pWalker->position) >> 24) & 3) << 29);
}

extern s32 g_BattleActorDistance2D;
extern void BattleActorWalkDownGrid(BattlingActor* p);

#define BATTLE_CAMERA_POS_Y_MIN (-1536)
// The operand of BATTLE_SCRIPT_OP_SUBCOMMAND.
#define BATTLE_SCRIPT_SUB_STOP_SOUND 0
#define BATTLE_SCRIPT_SUB_SETTLE_ACTOR1 1 // walks it downhill, and picks a message by the gauges
#define BATTLE_SCRIPT_SUB_SETTLE_ACTOR0 2
#define BATTLE_SCRIPT_SUB_CAMERA_HEIGHT 3 // by the actors' distance

// Declared s32 but returns no value: with `void` the clamp's constant moves into a delay slot.
s32 BattleRunScriptSubcommand(s32 mode) {
    switch (mode) {
    case BATTLE_SCRIPT_SUB_STOP_SOUND:
        SoundStopAudioManager(g_BattlingAudioManager);
        SoundStopAllElements();
        break;
    case BATTLE_SCRIPT_SUB_SETTLE_ACTOR1:
        BattleActorWalkDownGrid(&g_BattleActor1);
        if (g_BattleActor1.gaugeValue * 0x100 / g_BattleActor1.gaugeMax > g_BattleActor0.gaugeValue * 0x100 / g_BattleActor0.gaugeMax) {
            g_BattleMessageIndex = 0x43;
        } else {
            g_BattleMessageIndex = 0x44;
        }
        break;
    case BATTLE_SCRIPT_SUB_SETTLE_ACTOR0:
        BattleActorWalkDownGrid(&g_BattleActor0);
        break;
    case BATTLE_SCRIPT_SUB_CAMERA_HEIGHT:
        g_BattleCameraPos.vy = -g_BattleActorDistance2D;
        if (g_BattleCameraPos.vy < BATTLE_CAMERA_POS_Y_MIN) {
            g_BattleCameraPos.vy = BATTLE_CAMERA_POS_Y_MIN;
        }
        break;
    }
}

#define BATTLE_EFFECT_CELL_COUNT 3

// One of the effect cells BattleUpdateEvent steps: the 16.16 origin a burst is
// placed at (a source actor's origin plus the battle state's anchor) and the
// frames left before the next burst.
typedef struct {
    /* 0x00 */ s32 x;
    /* 0x04 */ s32 y;
    /* 0x08 */ s32 z;
    /* 0x0C */ s32 frames;
} BattleEffectEmitter; // Size: 0x10

extern BattleEffectEmitter g_BattleEffectCells[];

extern u8 g_BattleEventStarted;

void BattleResetEvent(void) {
    g_BattleEventStarted = 0;
}

// .data

// The script BattleStartEvent runs, in the same bytecode as the tutorial's.
extern u8 g_BattleEventScript[];
INCLUDE_ASSET(.data, object, g_BattleEventScript, "disc/battling.bin", 0x215D4, 0x2C)
extern u8 g_BattleInputEnabled;
extern s32 g_BattleEventStep;

void BattleStartEvent(void) {
    if (g_BattleEventStarted != 0) {
        return;
    }
    BattleStartScript((s32)g_BattleEventScript);
    g_BattleEventStarted = 1;
    g_BattleInputEnabled = 0;
    g_BattleOptionBytes.player1ComControlled = 0;
    g_BattleOptionBytes.player2ComControlled = 0;
    g_BattleEventStep = 0;
    g_BattleMessageIndex = 0;
    g_BattleMessageShownIndex = 0;
    g_BattleEffectCells[0].frames = 1;
    g_BattleEffectCells[1].frames = 1;
    g_BattleEffectCells[2].frames = 1;
    g_BattleActor0.stateTimer = 0;
    g_BattleActor1.stateTimer = 0;
}

extern s32 g_BattleEventStep;
extern s32 g_BattleScriptCameraMode;
extern s16 g_BattleScreenFadeLevel;
extern void BattlePlaySoundEffectById(s32 id);
extern void BattleDrawEffectTile(u8* p0, s32 color, s32 flag);
extern void BattleClearScreen(s32 arg);
extern void BattleReturnToMainLoop(void);
extern int BattleRunScript(void);
extern void BattleUpdateScriptCamera(s32 mode);

/* Steps the battle display state machine for the current frame: plays the effect
   sound, places a burst from a random source actor on the effect cells, fades the
   screen and keeps the tutorial message text in step. */

// g_BattleEventStep, what BattleUpdateEvent draws. The event script sets 11, 2 and 4.
#define BATTLE_EVENT_STEP_BURSTS 1
#define BATTLE_EVENT_STEP_FLASH 2
#define BATTLE_EVENT_STEP_FADE_IN 3
#define BATTLE_EVENT_STEP_FADE_OUT 4
#define BATTLE_EVENT_STEP_START_BURSTS 11

void BattleUpdateEvent(void) {
    BattlingActor* pActor;
    SystemString* pMsg;
    BattleModelNode* pOrigin;
    VECTOR vec;
    s32 i;
    s32 originCount;

    if (g_BattleEventStarted == 0) {
        return;
    }
    pActor = &g_BattleActor1;
    pMsg = &g_BattleMessageWindow;
    switch (g_BattleEventStep) {
    case BATTLE_EVENT_STEP_START_BURSTS:
        BattlePlaySoundEffectById(0x2A);
        BattlePlaySoundEffectById(0x2B);
        BattlePlaySoundEffectById(0x2C);
        g_BattleEventStep = BATTLE_EVENT_STEP_BURSTS;
    case BATTLE_EVENT_STEP_BURSTS:
        for (i = 0; i < BATTLE_EFFECT_CELL_COUNT; i++) {
            if (--g_BattleEffectCells[i].frames == -1) {
                pOrigin = g_BattleActor1.pModelNode->payload.pModel->pNodes[rand() % g_BattleActor1.pModelNode->payload.pModel->nodeCount];
                g_BattleEffectCells[i].x = pOrigin->rotMatrix.t[0] + g_BattleActor1.position.vx;
                g_BattleEffectCells[i].y = pOrigin->rotMatrix.t[1] + g_BattleActor1.position.vy;
                g_BattleEffectCells[i].z = pOrigin->rotMatrix.t[2] + g_BattleActor1.position.vz;
                g_BattleEffectCells[i].frames = rand() % 16 + 8;
            }
            if (g_BattleEffectCells[i].frames & 1) {
                BattleEffectAddSlotFromVector((VECTOR*)&g_BattleEffectCells[i], BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_RISING);
            }
        }
        break;
    case BATTLE_EVENT_STEP_FLASH:
        pActor->gaugeValue = 1;
        g_BattleScreenFadeLevel = 0xFF;
        g_BattleEventStep++;
    case BATTLE_EVENT_STEP_FADE_IN:
        BattleDrawEffectTile(g_BattleRootOrderingTable, g_BattleScreenFadeLevel, 0);
        if (g_BattleScreenFadeLevel < 0) {
            g_BattleScreenFadeLevel = 0;
        }
        g_BattleScreenFadeLevel -= 8;
fade:
        pActor->animSpeed = BATTLE_ANIM_SPEED_NORMAL;
        pActor->modelIndex = BATTLE_PART_INDEX_EVENT;
        pActor->animSpeedBonus = 0;
        pActor->gaugePoints = BATTLE_GAUGE_FULL;
        pActor->flags |= BATTLE_ACTOR_FLAG_RELEASE_ANIM;
        if (rand() & 1) {
            originCount = g_BattleActor1.pModelNode->payload.pModel->nodeCount;
            pOrigin = g_BattleActor1.pModelNode->payload.pModel->pNodes[rand() % originCount];
            vec.vx = pOrigin->rotMatrix.t[0] + g_BattleActor1.position.vx;
            vec.vy = pOrigin->rotMatrix.t[1] + g_BattleActor1.position.vy;
            vec.vz = pOrigin->rotMatrix.t[2] + g_BattleActor1.position.vz;
            BattleEffectAddSlotFromVector(&vec, BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_RISING_SUBTRACT);
            BattleEffectAddSlotFromVector(&vec, BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_HIT);
        }
        break;
    case BATTLE_EVENT_STEP_FADE_OUT:
        g_BattleScreenFadeLevel += 3;
        if (g_BattleScreenFadeLevel >= 0x100) {
            g_BattleScreenFadeLevel = 0xFF;
            g_BattleResultCode = BATTLE_RESULT_CODE_TUTORIAL_END;
            BattleClearScreen(0);
            BattleReturnToMainLoop();
        }
        BattleDrawEffectTile(g_BattleRootOrderingTable, g_BattleScreenFadeLevel, 1);
        goto fade;
    }
    BattleRunScript();
    if (g_BattleMessageIndex != g_BattleMessageShownIndex) {
        pMsg->glyphsPerStep = 1;
        SystemStringFreeBufferStack(pMsg);
        SystemStringPushBuffer(pMsg, GetStringEntry(g_BattleMessageStringTable, g_BattleMessageIndex));
        pMsg->maxRows = 2;
        pMsg->y = 0xB4;
        g_BattleMessageShownIndex = g_BattleMessageIndex;
    }
    BattleUpdateScriptCamera(g_BattleScriptCameraMode);
    g_BattleActor1.distance = 0;
}




void BattleEmptyFunction(void) {
}

extern BattleLightGroup* BattleCreateLightGroup(BattleOrderingTablePair* pOrderingTables);
extern BattleModelNode* BattleInitShadowTree(BattleModelNode* pSource);
extern void BattleActorResetForRound(BattlingActor* p);
extern BattlingActor* g_BattleRenderActor;
extern VECTOR g_BattleViewOrigin;
extern u8 g_BattleRenderToggleCount;
extern s32 g_BattleRenderAngleX;
extern s32 g_BattleRenderAngleYStep;
extern s32 g_BattleRenderOffsetY;
extern s32 g_BattleRenderOffsetZ;
extern s32 g_BattleRenderModelScale;
extern s16 g_BattleRenderAngleY;
// .data
BattleLightGroup* g_BattleLightGroup = NULL;
extern BattleModelNode* g_BattleNodeTree;

void BattleInitRenderScene(BattlingActor* pActor) {
    BattleActorScript* pScript;
    BattleLightGroup* pLightGroup;
    BattleModelNode* pModelNode;

    ModelSetEnvMapUvTransform(5, 4, 0x40, 0x40);
    pLightGroup = BattleCreateLightGroup(BattleCreateOrderingTablePair(0x10));
    pModelNode = pActor->pModelNode;
    g_BattleLightGroup = pLightGroup;
    g_BattleNodeTree = BattleInitShadowTree(pModelNode);
    BattleSetScreenResolution(BATTLE_SCREEN_WIDTH * 2, BATTLE_SCREEN_HEIGHT);
    SetGeomScreen(0x400);
    g_BattleDebugFlags = 0;
    g_BattleRenderActor = pActor;
    BattleActorResetForRound(pActor);
    g_BattleViewOrigin.vz = 0;
    g_BattleViewOrigin.vy = 0;
    g_BattleViewOrigin.vx = 0;
    pScript = pActor->pScript;
    g_BattleRenderToggleCount = 1;
    g_BattleRenderAngleX = pScript->renderAngleX;
    g_BattleRenderAngleYStep = pScript->renderAngleYStep;
    g_BattleRenderOffsetY = pScript->renderOffsetY;
    g_BattleRenderOffsetZ = pScript->renderOffsetZ;
    g_BattleRenderModelScale = pScript->renderModelScale;
    g_BattleRenderAngleY = pScript->renderAngleY;
}

extern void BattleYieldTask(void);
extern void BattleFreeNodeTree(BattleModelNode* pNode);
extern void BattleSetScreenResolution(s32 a0, s32 a1);
extern void BattleSetScreenMode(s32 mode);
extern void BattleSetTextScale(s32 value);
extern void BattleResetTextPrimQueue(void);

void BattleFreeRenderScene(void) {
    BattleYieldTask();
    BattleClearTextSpriteEntries();
    ModelSetEnvMapUvTransform(1, 1, 0x40, 0x40);
    BattleFreeLightGroup(g_BattleLightGroup);
    BattleFreeNodeTree(g_BattleNodeTree);
    BattleSetScreenResolution(BATTLE_SCREEN_WIDTH, BATTLE_SCREEN_HEIGHT);
    SetGeomScreen(BATTLE_PROJECTION_DISTANCE_FIGHT);
    BattleSetScreenMode(BATTLE_SCREEN_MODE_TILE_BLACK);
    BattleSetTextScale(0x100);
    BattleResetTextPrimQueue();
}

extern MATRIX g_BattleBaseMatrix;

void BattleComposeCameraMatrix(BattleModelNode* pNode, MATRIX* pCameraMatrix, MATRIX* pOut) {
    MATRIX mtx;

    *pOut = *pCameraMatrix;
    mtx = g_BattleBaseMatrix;
    mtx.t[0] = pNode->position.vx - g_BattleViewOrigin.vx;
    mtx.t[1] = -g_BattleViewOrigin.vy;
    mtx.t[2] = pNode->position.vz - g_BattleViewOrigin.vz;
    CompMatrix(pCameraMatrix, &mtx, &mtx);
    pOut->t[0] = mtx.t[0];
    pOut->t[1] = mtx.t[1];
    pOut->t[2] = mtx.t[2];
}

// The result screen's strings, in the overlay's shared rodata.
// The rotation RotMatrix is given for the character on the result screen; its vy
// is g_BattleRenderAngleY.
extern SVECTOR g_BattleResultModelRotation[];
extern s32 g_BattleRoundNumber;
extern u8 g_BattleTextPadIndex;
extern MATRIX g_BattleScaleMatrix;

extern void BattleSetTextCursor(s32 x, s32 y);
extern void BattleDrawElapsedTime(void);
extern void BattleClearOrderingTable(BattleOrderingTablePair *pWork);
extern void BattleActorInitModelState(BattlingActor* p, u8 unk4C);

// The frame of screen mode 6: the winner's model turning under the pad, with the
// match statistics that pad 0x1 toggles and Circle leaves.
void BattleUpdateWinnerStatsScreen(BattleLightGroup* pScene) {
    // retail's frame keeps a matrix-sized slot either side of mtx
    MATRIX unused;
    MATRIX mtx;
    MATRIX unused2;
    char text[0x40];
    BattlingActor* pActor;
    BattleModelNode* pNode;
    BattleModel* pModel;
    SVECTOR* pRot;
    u8 textY;

    pActor = g_BattleRenderActor;
    ControllerMergeStates();
    if (pActor->typeId != 7) {
        if (g_C1ButtonState & CTRL_BTN_RIGHT) {
            g_BattleRenderAngleYStep--;
        }
        if (g_C1ButtonState & CTRL_BTN_LEFT) {
            g_BattleRenderAngleYStep++;
        }
    }
    if (g_BattleRenderAngleYStep < -BATTLE_RESULT_SPIN_STEP_MAX) {
        g_BattleRenderAngleYStep = -BATTLE_RESULT_SPIN_STEP_MAX;
    }
    if (g_BattleRenderAngleYStep > BATTLE_RESULT_SPIN_STEP_MAX) {
        g_BattleRenderAngleYStep = BATTLE_RESULT_SPIN_STEP_MAX;
    }
    if (g_BattleTextPadIndex == 1) {
        if (g_C2ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
            BattleFreeRenderScene();
            return;
        }
        if (g_C2ButtonStateNewlyPressed & CTRL_BTN_L2) {
            g_BattleRenderToggleCount++;
        }
    } else {
        if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
            BattleFreeRenderScene();
            return;
        }
        if (g_C1ButtonStateNewlyPressed & CTRL_BTN_L2) {
            g_BattleRenderToggleCount++;
        }
    }
    if (g_BattleRenderToggleCount & 1) {
        textY = 0x86;
        if (g_BattleMode == BATTLE_MODE_VS_PLAYER || g_BattleMode == BATTLE_MODE_COM_VS_COM) {
            textY = 0x9A;
        }
        BattleSetTextScale(0x1C0);
        BattleSetTextCursor(0x18, textY);
        BattleDrawTextLeft("WINNER");
        if (g_BattleMode != BATTLE_MODE_VS_PLAYER && g_BattleMode != BATTLE_MODE_COM_VS_COM) {
            BattleDrawTextLeft("LEVEL");
        }
        BattleDrawTextLeft("MATCHES");
        BattleDrawTextLeft("TIME");
        BattleSetTextCursor(0xA8, textY);
        BattleDrawTextLeft(g_BattleFighterRecords[pActor->typeId].pName);
        if (g_BattleMode != BATTLE_MODE_VS_PLAYER && g_BattleMode != BATTLE_MODE_COM_VS_COM) {
            sprintf(text, "%s", BattleGetDifficultyText());
            BattleDrawTextLeft(text);
        }
        sprintf(text, "%d/%d VS %s", pActor->downCount, g_BattleRoundNumber,
                g_BattleFighterRecords[pActor->pTarget->typeId].pName);
        BattleDrawTextLeft(text);
        BattleDrawElapsedTime();
    }
    BattleDrawTextPrims(g_BattleRootOrderingTable);
    pRot = g_BattleResultModelRotation;
    pRot->vx = g_BattleRenderAngleX;
    g_BattleRenderAngleY += g_BattleRenderAngleYStep;
    g_BattleResultModelRotation[0].vz = 0;
    RotMatrix(pRot, &mtx);
    MulMatrix2(&g_BattleScaleMatrix, &mtx);
    mtx.t[0] = 0;
    mtx.t[1] = g_BattleRenderOffsetY;
    mtx.t[2] = g_BattleRenderOffsetZ;
    BattleClearOrderingTable(pScene->pOrderingTables);
    BattleActorInitModelState(pActor, 0);
    pActor->pModelNode->position.vx = pActor->pModelNode->position.vy = pActor->pModelNode->position.vz = 0;
    pActor->pModelNode->rotation.vy = 0;
    pModel = pActor->pModelNode->payload.pModel;
    pModel->scale.vx = pModel->scale.vy = pModel->scale.vz = g_BattleRenderModelScale;
    pActor->pObject->localMatrix = mtx;
    BattleUpdateNodeTree(pActor->pModelNode);
    BattleAttachActorPrims(pScene->pOrderingTables);
    BattleClearOrderingTable(g_BattleLightGroup->pOrderingTables);
    BattleComposeCameraMatrix(pActor->pModelNode, &mtx, &g_BattleNodeTree->localMatrix);
    BattleUpdateNodeTree(g_BattleNodeTree);
    pNode = g_BattleNodeTree;
    gte_SetRotMatrixRows_gpr(&pNode->localMatrix);
    gte_SetTransMatrix_gpr(&pNode->localMatrix);
    BattleDrawShadowTree(pNode);
    BattleAttachActorPrims(g_BattleLightGroup->pOrderingTables);
}
