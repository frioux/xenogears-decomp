#include "common.h"
#include "main/game.h"
#include "system/archive.h"
#include "system/math.h"
#include "system/memory.h"
#include "libgear/main.h"
#include "field/script_vm.h"
#include "field/actor.h"
#include "field/world.h"
#include "field/state.h"
#include "field/text_box.h"
#include "field/main.h"
#include "system/controller.h"
#include "field/camera.h"
#include "field/stream.h"
#include "psyq/rand.h"

// Write-only
extern s16 D_800AFD20;
// Write-only: the party trail index when a jump starts
extern s32 g_FieldJumpStartTrailIndex;
extern u16 g_FieldPadFacingAngles[]; // Camera-relative facing angle per d-pad direction
extern u16 g_FieldAlternatePadFacingAngles[];

#define FIELD_JUMP_STAND_STILL_FRAMES_MAX 0x20 // Frames standing still on a no-jump material before a held jump button counts
// Script variables holding a party member's stored map id and position: three per
// member (map, x, z), six apart, the first member's map at 0x2A. These are the byte
// addresses of the variables main/game.h indexes as WORLD_MAP_VAR_PARTY_*.
#define FIELD_SCRIPT_VAR_PARTY_MAP(member) (0x2A + (member) * 6)
#define FIELD_SCRIPT_VAR_PARTY_X(member) (FIELD_SCRIPT_VAR_PARTY_MAP(member) + 2)
#define FIELD_SCRIPT_VAR_PARTY_Z(member) (FIELD_SCRIPT_VAR_PARTY_MAP(member) + 4)
#define FIELD_ARCHIVE_MODEL_ENTRY_COUNT 2

// FieldGetPartySlotByActorIndex for an actor that is no member's gear
#define FIELD_PARTY_SLOT_NONE 0xFF
// The start-script instructions' operand: the routine in the low bits, its priority above
#define FIELD_SCRIPT_START_ROUTINE_MASK 0x1F
// A first bytecode byte of this value is followed by a table of seven byte entrance
// records; a direction byte of it takes the direction from the script variables
#define FIELD_SCRIPT_ENTRANCE_TABLE 0xFF
#define FIELD_SCRIPT_ENTRANCE_RECORD_SIZE 7
#define FIELD_SCRIPT_ENTRANCE_DIRECTION_SAVED 0xFF
// A wandering actor turns once in this many frames (mask), and stops instead unless
// both of these bits of rand() are clear
#define FIELD_WANDER_PERIOD_MASK 0xF
#define FIELD_WANDER_STOP_RAND_MASK 0x30
// The second byte of the gear model instructions: hide, free and load, or create
#define FIELD_SCRIPT_MODEL_STOP 0
#define FIELD_SCRIPT_MODEL_LOAD 1
#define FIELD_SCRIPT_MODEL_CREATE 2

void FieldScriptVMHandlerDisableDialogActivation(void) {
    g_FieldScriptVMCurActor->scriptFlags.fields.isDialogActivationDisabled = TRUE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerEnableDialogActivation(void) {
    g_FieldScriptVMCurActor->scriptFlags.fields.isDialogActivationDisabled = FALSE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerDisableTouchActivation(void) {
    g_FieldScriptVMCurActor->scriptFlags.fields.isTouchActivationDisabled = TRUE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerEnableTouchActivation(void) {
    g_FieldScriptVMCurActor->scriptFlags.fields.isTouchActivationDisabled = FALSE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerDisableAndHideActor(void) {
    int nTextBoxIndex;
    ActorData* pActor;
    FieldActor* pFieldActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        pActor->scriptFlags.fields.isDisabled = TRUE;
        pActor->flags |= ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE;
        pFieldActor = &g_FieldActors[FieldScriptVMGetActorIndex(1)];
        pFieldActor->status |= ACTOR_STATUS_INVISIBLE;
        if (FieldTextBoxFindCurrentActorTextBox(&nTextBoxIndex) == 0) {
            g_FieldTextBoxes[nTextBoxIndex].status = FIELD_TEXT_BOX_STATUS_CLOSE;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerEnableActorVM(void) {
    ActorData* pActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        pActor->scriptFlags.fields.isDisabled = FALSE;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerDisableActorAndResetMotion(void) {
    ActorData* pActor;
    int nTextBoxIndex;
    short nNewRotation;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        pActor->moveModified.vx = 0;
        pActor->moveModified.vy = 0;
        pActor->moveModified.vz = 0;
        pActor->move.vx = 0;
        pActor->move.vy = 0;
        pActor->move.vz = 0;
        pActor->scriptFlags.fields.isDisabled = TRUE;
        nNewRotation = pActor->rotation.vx | ACTOR_HEADING_STOPPED;
        pActor->rotation.vy = nNewRotation;
        pActor->rotation.vx = nNewRotation;
        if (FieldTextBoxFindCurrentActorTextBox(&nTextBoxIndex) == 0) {
            g_FieldTextBoxes[nTextBoxIndex].status = FIELD_TEXT_BOX_STATUS_CLOSE;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerSleep(void) {
    u_char nScriptId;

    nScriptId = g_FieldScriptVMCurActor->curScriptIndex;

    // Initialize the value with the argument as the time to sleep, else count down
    if (g_FieldScriptVMCurActor->scripts[nScriptId].waitTimer == 0) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].waitTimer = FieldScriptVMGetArgument(1);
    } else {
        g_FieldScriptVMCurActor->scripts[nScriptId].waitTimer--;
    }
    
    // When the timer has reached 0, we move to the next instruction
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].waitTimer == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    }

    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptVMHandlerShowActorById(void) {
    FieldActor* pFieldActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pFieldActor = &g_FieldActors[FieldScriptVMGetActorIndex(1)];
        if (!(pFieldActor->pActorData->flags & ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE)) {
            pFieldActor->status &= ~ACTOR_STATUS_INVISIBLE;
            pFieldActor->pActorData->flags &= ~ACTOR_FLAG_SPRITE_HIDDEN;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerHideActorById(void) {
    FieldActor* pFieldActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pFieldActor = &g_FieldActors[FieldScriptVMGetActorIndex(1)];
        pFieldActor->status |= ACTOR_STATUS_INVISIBLE;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerShowActor(void) {
    FieldActor* pActor = &g_FieldActors[g_FieldCurActorIndex];
    pActor->status &= ~ACTOR_STATUS_INVISIBLE;
    g_FieldScriptVMCurActor->curAnimationId = FIELD_ANIMATION_ID_NONE;
    g_FieldScriptVMCurActor->flags &= ~ACTOR_FLAG_SPRITE_HIDDEN;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerHideActorSpriteAndShadowById(void) {
    FieldActor* pFieldActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pFieldActor = &g_FieldActors[FieldScriptVMGetActorIndex(1)];
        pFieldActor->pActorData->flags |= ACTOR_FLAG_SPRITE_HIDDEN;
        pFieldActor->pActorData->flags |= ACTOR_FLAG_HIDDEN;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerHideActorSpriteAndShadow(void) {
    g_FieldScriptVMCurActor->flags |= ACTOR_FLAG_SPRITE_HIDDEN | ACTOR_FLAG_HIDDEN;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerHideActor(void) {
    FieldActor* pActor = &g_FieldActors[g_FieldCurActorIndex];
    pActor->status |=  ACTOR_STATUS_INVISIBLE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

// Update sprite movement or animation speed?
void FieldScriptVMHandlerSetActorMoveSpeed(void) {
    unsigned short nMoveSpeed;

    nMoveSpeed = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->moveSpeed = nMoveSpeed;
    SpriteSetSpeedScale(g_FieldActors[g_FieldCurActorIndex].pSpriteData, nMoveSpeed);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerSetScriptFlagsFromArgument(void) {
    int nValue;
    int nFlags;

    nValue = FieldScriptVMGetArgument(1);
    nFlags = (nValue & 0x1) << 7;
    if (nValue & 0x4) {
        nFlags |= 0x20;
    }
    if (nValue & 0x8) {
        nFlags |= FIELD_SCRIPT_FLAG_NOT_PUSHABLE;
    }
    if (nValue & 0x10) {
        nFlags |= 0x8;
    }
    if (nValue & 0x20) {
        nFlags |= 0x4;
    }
    if (nValue & 0x40) {
        nFlags |= 0x8000000;
    }
    g_FieldScriptVMCurActor->scriptFlags.flags &= 0xF7FFFF43;
    g_FieldScriptVMCurActor->scriptFlags.flags |= nFlags;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerSetActorFlagsFromArgument(void) {
    u32 nValue;

    nValue = SCRIPT_READ_U8_REL(1) & 7;
    g_FieldScriptVMCurActor->flags &= ~7;
    g_FieldScriptVMCurActor->flags |= nValue;
    
    nValue = (SCRIPT_READ_U8_REL(1) >> 1) & ACTOR_FLAG_NO_MATERIALS_MASK;
    g_FieldScriptVMCurActor->flags &= ~ACTOR_FLAG_NO_MATERIALS_MASK;
    g_FieldScriptVMCurActor->flags |= nValue;
    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerClearActorYOverride(void) {
    g_FieldScriptVMCurActor->scriptYPos = 0;
    g_FieldScriptVMCurActor->scriptFlags.fields.hasScriptYPos = FALSE;
    g_FieldScriptVMCurActor->scriptFlags.fields.isAwaitingLanding = TRUE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
    g_FieldScriptVMCurActor->curYPos = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
}

void FieldScriptVMHandlerMoveActorToPosition(void) {
    FieldScriptPlaceActorOnWalkmesh(
        FieldScriptVMGetInstructionArgumentS16(1),
        FieldScriptVMGetInstructionArgumentS16(3)
    );
    FieldScriptSetActorYPosition(FieldScriptVMGetInstructionArgumentS16(5));
    g_FieldScriptVMCurActor->scriptFlags.fields.hasScriptYPos = TRUE;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptVMHandlerSetActorYFromArgument(void) {
    FieldScriptSetActorYPosition(FieldScriptArgument1(1, SCRIPT_READ_U8_REL(3)));
    g_FieldScriptVMCurActor->scriptFlags.fields.hasScriptYPos = TRUE;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

// Read short from bytecode, absolute offset
short FieldScriptReadInstructionS16(int offset) {
    return SCRIPT_READ_U8(offset) + (SCRIPT_READ_U8(offset + 1) << 8);
}

void FieldScriptVMHandlerMoveActorToIndirectPositionWithWalkmesh(void) {
    g_FieldScriptVMCurActor->walkmeshId = SCRIPT_READ_U8_REL(5);
    FieldScriptPlaceActorOnWalkmesh(
        FieldScriptArgument1(1, SCRIPT_READ_U8_REL(6)), 
        FieldScriptArgument2(3, SCRIPT_READ_U8_REL(6))
    );
    g_FieldScriptVMCurActor->flags &= ~0x200000;
    g_FieldScriptVMCurActor->scriptFlags.fields.isOffWalkmesh = FALSE;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptVMHandlerSnapActorToWalkmesh(void) {
    ActorData* pActor;

    g_FieldScriptVMCurActor->walkmeshId = SCRIPT_READ_U8_REL(1);
    pActor = g_FieldActors[g_FieldCurActorIndex].pActorData;
    FieldScriptPlaceActorOnWalkmesh(
        CONV_TO_GTE(pActor->position.vx), 
        CONV_TO_GTE(pActor->position.vz)
    );
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerMoveActorToIndirectPosition(void) {
    FieldScriptPlaceActorOnWalkmesh(
        FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5)), 
        FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5))
    );
    g_FieldScriptVMCurActor->flags &= ~0x200000;
    g_FieldScriptVMCurActor->scriptFlags.fields.isOffWalkmesh = FALSE;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

// Puts the current actor at (nX, nZ) on the walkmesh and clears its motion
void FieldScriptPlaceActorOnWalkmesh(s32 nX, s32 nZ) {
    VECTOR normals[4];
    SVECTOR points[4];
    ActorData* pActor;
    SpriteData* pSprite;
    int i;

    pSprite = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    for (i = 0; i < g_FieldWalkmesh.walkmeshCountPlusOne - 1; i++) {
        g_FieldScriptVMCurActor->walkmeshTriIds[i] = FieldWalkmeshFindTriangle(nX, nZ, i, &points[i], &normals[i]);
    }
    g_FieldScriptVMCurActor->curWalkmeshTriMaterial = FieldActorGetWalkmeshTriMaterial(g_FieldScriptVMCurActor);
    pActor = g_FieldScriptVMCurActor;
    pActor->curTriNormal.vx = (pActor->walkmeshId + normals)->vx;
    pActor->curTriNormal.vy = (pActor->walkmeshId + normals)->vy;
    pActor->curTriNormal.vz = (pActor->walkmeshId + normals)->vz;
    g_FieldActors[g_FieldCurActorIndex].childMatrix.t[0] = g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[0] = nX;
    g_FieldActors[g_FieldCurActorIndex].childMatrix.t[1] = g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[1] = points[pActor->walkmeshId].vy;
    g_FieldActors[g_FieldCurActorIndex].childMatrix.t[2] = g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[2] = nZ;
    pSprite->groundY = points[pActor->walkmeshId].vy;
    pActor->position.vx = nX << 16;
    pActor->position.vy = points[pActor->walkmeshId].vy << 16;
    pActor->position.vz = nZ << 16;
    pActor->curYPos = points[pActor->walkmeshId].vy;
    pSprite->position.x = pActor->position.vx;
    pSprite->position.y = pActor->position.vy;
    pSprite->position.z = pActor->position.vz;
    pActor->move.vx = 0;
    pActor->move.vy = 0;
    pActor->move.vz = 0;
    pActor->moveModified.vx = 0;
    pActor->moveModified.vy = 0;
    pActor->moveModified.vz = 0;
    pActor->moveStep.vx = 0;
    pActor->moveStep.vy = 0;
    pActor->moveStep.vz = 0;
    pActor->positionOffset.vy = 0;
    pActor->positionOffset.vx = 0;
    pActor->positionOffset.vz = 0;
    pSprite->step.x = 0;
    pSprite->step.y = 0;
    pSprite->step.z = 0;
    pActor->fallSpeed = 0;
    pActor->scriptYPos = 0;
    pActor->curYPos = pActor->position.vy >> 16;
    pActor->scriptFlags.flags = (pActor->scriptFlags.flags & ~FIELD_SCRIPT_FLAG_SCRIPT_Y_POS) | FIELD_SCRIPT_FLAG_AWAITING_LANDING;
}

// Writes the actor's Y position (fixed point) and the cached short copies
void FieldScriptSetActorYPosition(short nY) {
    u8 unused[0x18]; // original has an unused stack slot; reproduces the frame

    g_FieldScriptVMCurActor->position.vy = nY * 0x10000;
    g_FieldScriptVMCurActor->scriptYPos = nY;
    g_FieldScriptVMCurActor->curYPos = nY;
}

void FieldScriptVMHandlerSetActorCollisionSize(void) {
    unsigned char width;
    unsigned char zWidth;
    unsigned char height;
    unsigned char solidRange;

    width = SCRIPT_READ_U8_REL(1);
    if (width) {
        g_FieldScriptVMCurActor->width = width * 2;
    }
    
    zWidth = SCRIPT_READ_U8_REL(2);
    if (zWidth) {
        g_FieldScriptVMCurActor->zWidth = zWidth * 2;
    }
    
    height = SCRIPT_READ_U8_REL(3);
    if (height) {
        g_FieldScriptVMCurActor->height = height * 2;
    }
    
    solidRange = SCRIPT_READ_U8_REL(4);
    if (solidRange) {
        g_FieldScriptVMCurActor->solidRange = SCRIPT_READ_U8_REL(4) * 2;
    }
    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerSetActorZone2D(void) {
    if (!g_FieldScriptVMCurActor->flags12C.fields.hasScriptArgs) {
        g_FieldScriptVMCurActor->pScriptArgs = HeapAlloc(sizeof(FieldScriptArgs), 0x0);
    }
    g_FieldScriptVMCurActor->flags12C.fields.hasScriptArgs = 1;
    g_FieldScriptVMCurActor->pScriptArgs->arg1 = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg2 = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg3 = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg4 = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg5 = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg6 = FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg7 = FieldScriptArgument7(0xD, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg8 = FieldScriptArgument8(0xF, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x12;
}

// -1: Actor has a script slot occupied w/ target ID
//  0: Actor has no script slot w/ target ID
int FieldActorGetScriptStatus(ActorData* pActor, int targetId) {
    int i;

    for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
        if (targetId == pActor->scripts[i].scriptId) {
            return ACTOR_SCRIPT_EXISTS;
        }
    }
    return 0;
}

void FieldScriptVMHandlerStartActorScript(void) {
    ActorData* pActor;
    int actorIndex;
    int i;
    int curScriptId;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        actorIndex = FieldScriptVMGetActorIndex(1);
        pActor = g_FieldActors[actorIndex].pActorData;
        if (pActor->flags & ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE) {
            curScriptId = g_FieldScriptVMCurActor->curScriptIndex;
            g_FieldScriptVMCurActor->scripts[curScriptId].state = SCRIPT_STATE_IDLE;
            pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 0;
        } else if (FieldActorGetScriptStatus(pActor, SCRIPT_READ_U8_REL(2) & FIELD_SCRIPT_START_ROUTINE_MASK) != ACTOR_SCRIPT_EXISTS) {
            for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
                if (pActor->scripts[i].priority != ACTOR_SCRIPT_PRIORITY_NONE || pActor->scripts[i].isInUse) {
                    continue;
                }
                
                pActor->scripts[i].currentIP = FieldScriptGetBytecodeOffset(actorIndex, SCRIPT_READ_U8_REL(2) & FIELD_SCRIPT_START_ROUTINE_MASK);
                pActor->scripts[i].priority = SCRIPT_READ_U8_REL(2) >> 0x5;
                pActor->scripts[i].scriptId = SCRIPT_READ_U8_REL(2) & FIELD_SCRIPT_START_ROUTINE_MASK;
                g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
                return;
            }
            return;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerStartActorScriptAndWaitForStart(void) {
    ActorData* pActor;
    int actorIndex;
    int i;

    if (FieldScriptVMGetActorIndex(1) == ACTOR_ID_INVALID) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
        return;
    }
    
    actorIndex = FieldScriptVMGetActorIndex(1);
    pActor = g_FieldActors[actorIndex].pActorData;
    if (pActor->flags & ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_IDLE;
        pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 0;
    } else {
        switch (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state) {
        case SCRIPT_STATE_IDLE:
            if (FieldActorGetScriptStatus(pActor, SCRIPT_READ_U8_REL(2) & FIELD_SCRIPT_START_ROUTINE_MASK) == ACTOR_SCRIPT_EXISTS) {
                break;
            }
            
            for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
                if (pActor->scripts[i].priority != ACTOR_SCRIPT_PRIORITY_NONE || pActor->scripts[i].isInUse) {
                    continue;
                }
                pActor->scripts[i].currentIP = FieldScriptGetBytecodeOffset(actorIndex, SCRIPT_READ_U8_REL(2) & FIELD_SCRIPT_START_ROUTINE_MASK);
                pActor->scripts[i].priority = SCRIPT_READ_U8_REL(2) >> 5;
                pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 1;
                pActor->scripts[i].scriptId = SCRIPT_READ_U8_REL(2) & FIELD_SCRIPT_START_ROUTINE_MASK;
                g_FieldScriptVMCurActor->waitScriptIndex = i;
                g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_AWAITING_START;
                break;
            }
            return;
        case SCRIPT_STATE_AWAITING_START:
            if ((pActor->curScriptIndex == g_FieldScriptVMCurActor->waitScriptIndex) || pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].priority == ACTOR_SCRIPT_PRIORITY_NONE) {
                g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
                g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_IDLE;
                pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 0;
            } else {
                g_FieldScriptVMStopFlag = g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state;
            }
            return;
        default:
            return;
        }
    }
    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerStartActorScriptAndWaitForEnd(void) {
    ActorData* pActor;
    s32 actorIndex;
    int i;

    if (FieldScriptVMGetActorIndex(1) == ACTOR_ID_INVALID) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
        return;
    }
    
    actorIndex = FieldScriptVMGetActorIndex(1);
    pActor = g_FieldActors[actorIndex].pActorData;
    if (pActor->flags & ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_IDLE;
        pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 0;
    } else {
        switch (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state) {
        case SCRIPT_STATE_IDLE:
            if (FieldActorGetScriptStatus(pActor, SCRIPT_READ_U8_REL(2) & FIELD_SCRIPT_START_ROUTINE_MASK) == ACTOR_SCRIPT_EXISTS) {
                g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
                break;
            }
            
            for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
                if (pActor->scripts[i].priority != ACTOR_SCRIPT_PRIORITY_NONE || pActor->scripts[i].isInUse) {
                    continue;
                }
                pActor->scripts[i].currentIP = FieldScriptGetBytecodeOffset(actorIndex, SCRIPT_READ_U8_REL(2) & FIELD_SCRIPT_START_ROUTINE_MASK);
                pActor->scripts[i].priority = SCRIPT_READ_U8_REL(2) >> 5;
                pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 1;
                g_FieldScriptVMCurActor->waitScriptIndex = i;
                g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_AWAITING_START;
                pActor->scripts[i].scriptId = SCRIPT_READ_U8_REL(2) & FIELD_SCRIPT_START_ROUTINE_MASK;
                return;
            }
            break;
        case SCRIPT_STATE_AWAITING_START:
            if ((pActor->curScriptIndex == g_FieldScriptVMCurActor->waitScriptIndex) || pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].priority == ACTOR_SCRIPT_PRIORITY_NONE) {
                g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_AWAITING_END;
                return;
            }
            g_FieldScriptVMStopFlag = 1;
            break;
        case SCRIPT_STATE_AWAITING_END:
            if (pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].priority == ACTOR_SCRIPT_PRIORITY_NONE) {
                g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_IDLE;
                pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 0;
                g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
                return;
            }
            g_FieldScriptVMStopFlag = 1;
            break;
        }
        return;
    }
    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// Randomize X rotation
void FieldScriptVMHandlerWander(void) {
    int nRotation;
    
    nRotation = g_FieldScriptVMCurActor->rotation.vy;
    g_FieldScriptVMCurActor->frameCounter++;
    if (!(g_FieldScriptVMCurActor->frameCounter & FIELD_WANDER_PERIOD_MASK)) {
        if (!(rand() & 0x1)) {
            nRotation = PSX_ANGLE(g_FieldScriptVMCurActor->rotation.vy + PSX_DEGREES(45));
        } else {
            nRotation = PSX_ANGLE(g_FieldScriptVMCurActor->rotation.vy - PSX_DEGREES(45));
        }
    }
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->rotation.vx = nRotation;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerWanderWithStops(void) {
    short nSpecialRotation;
    int nRotation;
    int nRand;
    int nDeltaRotation;
    int delta;

    nRotation = g_FieldScriptVMCurActor->rotation.vy;
    g_FieldScriptVMCurActor->frameCounter++;
    if (!(g_FieldScriptVMCurActor->frameCounter & FIELD_WANDER_PERIOD_MASK)) {
        nRand = rand();
        if (nRand & FIELD_WANDER_STOP_RAND_MASK) {
            nSpecialRotation = g_FieldScriptVMCurActor->rotation.vy | ACTOR_HEADING_STOPPED;
            nRotation = nSpecialRotation;
            g_FieldScriptVMCurActor->rotation.vy = nSpecialRotation;
        } else {
            delta = PSX_DEGREES(45);
            if (!(nRand & 1)) {
                nDeltaRotation = g_FieldScriptVMCurActor->rotation.vy + delta;
            } else {
                nDeltaRotation = g_FieldScriptVMCurActor->rotation.vy - delta;
            }
            nRotation = PSX_ANGLE(nDeltaRotation);
        }
    }
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->rotation.vx = nRotation;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerPlayerControlLoop(void) {
    unsigned short nStoredIP = g_FieldScriptVMCurActor->scriptInstructionPointer;
    FieldScriptVMHandlerUpdatePlayerControl();
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer = nStoredIP;
}

// Per-frame player control: while a textbox is free and control is not locked,
// steps the random encounter counters, handles the jump button and turns
// the actor to the d-pad direction (relative to the camera). Called by
// FieldScriptVMHandlerPlayerControlLoop, which undoes the trailer's IP advance.
void FieldScriptVMHandlerUpdatePlayerControl(void) {
    // Retail's frame is 0x60 and stores nothing but $ra.
    u8 pad[0x48];
    u16 nAngle;
    s32 nTextBoxIndex;
    s32 nInputFree;
    ActorData* pActor;

    nAngle = 0;
    if (g_FieldScriptVMCurActor->scriptFlags.flags & FIELD_SCRIPT_FLAG_PLAYER_ACTOR) {
        for (nTextBoxIndex = 0; nTextBoxIndex < FIELD_TEXTBOX_COUNT; nTextBoxIndex++) {
            if (g_FieldTextBoxes[nTextBoxIndex].cursor.visibility == FIELD_TEXT_BOX_VISIBLE) {
                break;
            }
        }
        nInputFree = -(nTextBoxIndex == FIELD_TEXTBOX_COUNT);
        if (nInputFree == -1 && g_FieldControl.isPlayerControlLocked == FIELD_CONTROL_UNLOCKED) {
            if ((g_FieldP1ButtonsHeld >> 12) != 0) {
                FieldUpdateRandomEncounter();
            }
            g_FieldPlayerInputEnabled = 1;
            if (g_FieldScriptVMCurActor->curWalkmeshTriMaterial & FIELD_MATERIAL_SLIDE) {
                if (g_FieldScriptVMCurActor->prevPosition.x == ((s16*)&g_FieldScriptVMCurActor->position.vx)[1]
                    && g_FieldScriptVMCurActor->prevPosition.y == ((s16*)&g_FieldScriptVMCurActor->position.vy)[1]
                    && g_FieldScriptVMCurActor->prevPosition.z == ((s16*)&g_FieldScriptVMCurActor->position.vz)[1]) {
                    g_FieldJumpStandStillFrames++;
                }
            } else {
                g_FieldJumpStandStillFrames = 0;
            }
            if (g_FieldJumpStandStillFrames > FIELD_JUMP_STAND_STILL_FRAMES_MAX) {
                g_FieldJumpStandStillFrames = FIELD_JUMP_STAND_STILL_FRAMES_MAX;
                if ((g_FieldP1ButtonsHeld & CTRL_BTN_SQUARE)
                    && !(g_FieldScriptVMCurActor->scriptFlags.flags & (FIELD_SCRIPT_FLAG_JUMPING | 0x1000))
                    && g_FieldRequestCode == FIELD_REQUEST_CODE_NONE) {
                    goto jump;
                }
            }
            if (g_FieldJumpButtonActionMode != 0) {
                goto action;
            }
            if (!(g_FieldP1ButtonsNewlyPressed & CTRL_BTN_SQUARE)
                || (g_FieldScriptVMCurActor->scriptFlags.flags & (FIELD_SCRIPT_FLAG_JUMPING | 0x1000))
                || (g_FieldScriptVMCurActor->curWalkmeshTriMaterial & FIELD_MATERIAL_SLIDE)
                || g_FieldRequestCode != FIELD_REQUEST_CODE_NONE) {
                goto buttons;
            }
        jump:
            if (!FieldActorTestMaterialScriptMask(g_FieldScriptVMCurActor)) {
                g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_JUMPING;
                g_FieldJumpStartTrailIndex = g_FieldPartyTrailIndices[0];
            }
            goto buttons;
        action:
            if ((g_FieldP1ButtonsNewlyPressed & CTRL_BTN_SQUARE) && g_FieldState.jumpButtonCooldownTimer == 0
                && g_FieldRequestCode == FIELD_REQUEST_CODE_NONE
                && !FieldActorTestMaterialScriptMask(g_FieldScriptVMCurActor)) {
                pActor = g_FieldScriptVMCurActor;
                pActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_JUMPING;
                g_FieldJumpStartTrailIndex = g_FieldPartyTrailIndices[0];
                pActor->curAnimationId = FIELD_ANIMATION_ID_NONE;
                g_FieldState.jumpButtonCooldownTimer = g_FieldState.jumpButtonCooldownFrames;
            }
            if (g_FieldState.jumpButtonCooldownTimer != 0) {
                g_FieldState.jumpButtonCooldownTimer--;
            }
        buttons:
            if (g_FieldAlternatePadAngles == 0) {
                nAngle = g_FieldPadFacingAngles[(g_FieldP1ButtonsHeld >> 12) ^ 0xF];
            } else {
                nAngle = g_FieldAlternatePadFacingAngles[(g_FieldP1ButtonsHeld >> 12) ^ 0xF];
            }
            if (!(nAngle & ACTOR_HEADING_STOPPED)) {
                s32 nCameraAngle = g_CamInterpolation.targetAngleY;

                nAngle = (nAngle - nCameraAngle) & FIELD_ANGLE_MASK;
            }
            g_FieldScriptVMCurActor->rotation.vx = nAngle;
        } else {
            g_FieldScriptVMCurActor->rotation.vx = nAngle | ACTOR_HEADING_STOPPED;
        }
    } else if (g_FieldPartyMoveStepRan == 0) {
        g_FieldScriptVMCurActor->scriptFlags.flags |= 0x1000000;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

int FieldCharacterIdToPartySlot(int characterId) {
    int i;

    if (characterId == CHARACTER_ID_NONE) {
        return -1;
    }
    
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_GamePartyMembers[i] == CHARACTER_ID_NONE)
            return -1;
        
        if (g_GamePartyMembers[i] == characterId) {
            return i;
        }
    }

    return -1;
}

// Reads the instruction's seven-byte record: moves the actor to it, then sets the scene angle
// and the actor's facing (0xFF takes either from script variables 8 and 6)
s32 FieldScriptPlaceActorAtEntrance(s32 entranceIndex) {
    s32 nOffset;
    s32 nX;
    s32 nZ;
    u8 nByte;
    s32 nAngle;

    if (SCRIPT_READ_U8(0) == FIELD_SCRIPT_ENTRANCE_TABLE) {
        nOffset = entranceIndex * FIELD_SCRIPT_ENTRANCE_RECORD_SIZE;
        g_FieldScriptVMCurActor->walkmeshId = SCRIPT_READ_U8(nOffset + 5);
        nX = (s16)FieldScriptReadInstructionS16(nOffset + 1);
        nZ = (s16)FieldScriptReadInstructionS16(nOffset + 3);
        FieldScriptPlaceActorOnWalkmesh(nX, nZ);

        nByte = SCRIPT_READ_U8(nOffset + 6);
        nAngle = ((nByte + NUM_8DIR_MOVEMENT_DIRECTIONS / 2) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) << 9;
        if (nByte == FIELD_SCRIPT_ENTRANCE_DIRECTION_SAVED) {
            nAngle = ((FieldScriptVMGetVariableValue(SCRIPT_VAR_CAMERA_DIRECTION) + NUM_8DIR_MOVEMENT_DIRECTIONS / 2) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) << 9;
        }
        g_Scene.sceneAngle.vy = nAngle;
        g_Scene.sceneAngleYTarget = (s16)nAngle;
        g_Scene.sceneAngleCurrent = nAngle << 16;

        nByte = SCRIPT_READ_U8(nOffset + 7);
        nAngle = ((nByte - 2) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) << 9 | ACTOR_HEADING_STOPPED;
        if (nByte == FIELD_SCRIPT_ENTRANCE_DIRECTION_SAVED) {
            nAngle = ((FieldScriptVMGetVariableValue(SCRIPT_VAR_PLAYER_DIRECTION) - 2) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) << 9 | ACTOR_HEADING_STOPPED;
        }
        g_FieldScriptVMCurActor->rotation.vz = g_FieldScriptVMCurActor->rotation.vy = g_FieldScriptVMCurActor->rotation.vx = nAngle;
        return 0;
    }
    return 0;
}

void FieldScriptVMHandlerReloadSceneMapData(void) {
    g_GameSceneMapNum |= FIELD_MAP_GEAR_SKINS_MASK;
    GameWaitForCdData();
    GamePartySyncSkinData();
    GamePartySyncStreamedData();
    g_FieldSceneReloadFlags = SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

int FieldGetPartySlotByActorIndex(int actorIndex) {
    int i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_FieldPartyGearActorIndices[i] == actorIndex) {
            return i;
        }
    }
    
    return FIELD_PARTY_SLOT_NONE;
}

void FieldScriptPartyMemberRideGear(void) {
    int index = FieldScriptVMGetArgument(1);
    if (index >= MAX_PARTY_MEMBERS) {
        index = MAX_PARTY_MEMBERS - 1;
    }
    g_pGameState->gearRide[index] = 1;
    FieldScriptResetPartyMemberPosition(index);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptPartyMemberDisembarkGear(void) {
    int index = FieldScriptVMGetArgument(1);
    if (index >= MAX_PARTY_MEMBERS) {
        index = MAX_PARTY_MEMBERS - 1;
    }
    g_pGameState->gearRide[index] = 0;
    FieldScriptResetPartyMemberPosition(index);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptResetPartyMemberPosition(int partyMemberIndex) {
    switch (partyMemberIndex) { 
        case 0:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(0), g_GameSceneMapNum & FIELD_MAP_NUM_MASK);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(0), 0);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(0), 0);
            break;
        case 1:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(1), g_GameSceneMapNum & FIELD_MAP_NUM_MASK);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(1), 0);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(1), 0);
            break;
        case 2:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(2), g_GameSceneMapNum & FIELD_MAP_NUM_MASK);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(2), 0);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(2), 0);
            break;
    }
}

void FieldScriptVMHandlerPartyMemberBoardGear(void) {
    int partyMemberIndex;

    partyMemberIndex = FieldGetPartySlotByActorIndex(g_FieldCurActorIndex);
    if (partyMemberIndex != FIELD_PARTY_SLOT_NONE && g_pGameState->gearRide[partyMemberIndex] == 0) {
        FieldPartyMemberBoardGear(partyMemberIndex);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

extern void FieldPartyMemberLeaveGear(void);

void FieldScriptVMHandlerPartyMemberLeaveGear(void) {
    u8 index;

    index = SCRIPT_READ_U8_REL(1);
    if (g_GamePartyMembers[index] != CHARACTER_ID_NONE && g_pGameState->gearRide[index]) {
        FieldPartyMemberLeaveGear();
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

// The non-void return type is required: declared void, cc1 (reorg) moves `sll
// v0,v1,1` into the `beq nActorIndex,0xFF` delay slot instead of a `nop`.
// position is 16.16 fixed point, so halves 1 and 5 are the integer vx and vz
// that the script variables hold; no ActorData field names those halfwords.
int FieldScriptWritePartyMemberPosition(int partyMemberIndex) {
    s32* pActorSlots;
    s32 nActorIndex;
    s32 nWalkmeshFlags;
    ActorData* pActorData;

    pActorSlots = g_FieldPartyActorSlots;
    nActorIndex = pActorSlots[partyMemberIndex];
    if (nActorIndex == ACTOR_ID_INVALID) {
        return;
    }
    pActorData = g_FieldActors[nActorIndex].pActorData;
    nWalkmeshFlags = pActorData->walkmeshId << 14;
    switch (partyMemberIndex) {
        case 0:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(0), (g_GameSceneMapNum & FIELD_MAP_NUM_MASK) | nWalkmeshFlags);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(0), ((s16*)&g_FieldActors[pActorSlots[0]].pActorData->position)[1]);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(0), ((s16*)&g_FieldActors[pActorSlots[0]].pActorData->position)[5]);
            break;
        case 1:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(1), (g_GameSceneMapNum & FIELD_MAP_NUM_MASK) | nWalkmeshFlags);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(1), ((s16*)&g_FieldActors[pActorSlots[1]].pActorData->position)[1]);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(1), ((s16*)&g_FieldActors[pActorSlots[1]].pActorData->position)[5]);
            break;
        case 2:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(2), (g_GameSceneMapNum & FIELD_MAP_NUM_MASK) | nWalkmeshFlags);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(2), ((s16*)&g_FieldActors[pActorSlots[2]].pActorData->position)[1]);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(2), ((s16*)&g_FieldActors[pActorSlots[2]].pActorData->position)[5]);
            break;
    }
}

void FieldScriptReadPartyMemberPosition(s32 partyIndex, s32* pMapData, s32* pX, s32* pZ) {
    switch (partyIndex) {
        case 0:
            *pMapData = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_MAP(0));
            *pX = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_X(0));
            *pZ = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_Z(0));
            break;
        case 1:
            *pMapData = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_MAP(1));
            *pX = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_X(1));
            *pZ = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_Z(1));
            break;
        case 2:
            *pMapData = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_MAP(2));
            *pX = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_X(2));
            *pZ = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_Z(2));
            break;
    }
}

extern void FieldScriptVMHandlerSetActorModelFromSpriteIndex0(void);

void FieldScriptVMHandlerSetUpPartyGearActor(void) {
    int partyIndex;
    int nFlag;
    s32 nMapData;
    s32 nX;
    s32 nY;
    FieldActor* pFieldActor;
    ActorData* pCurActor;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    partyIndex = FieldScriptVMGetArgument(1);
    if (partyIndex >= MAX_PARTY_MEMBERS) {
        partyIndex = MAX_PARTY_MEMBERS - 1;
    }
    g_FieldPartyGearActorIndices[partyIndex] = g_FieldCurActorIndex;
    nFlag = 1;
    if (g_GamePartyMembers[partyIndex] != CHARACTER_ID_NONE &&
        GameCharacterGetGearID(g_GamePartyMembers[partyIndex]) != CHARACTER_ID_NONE) {
        FieldScriptReadPartyMemberPosition(partyIndex, &nMapData, &nX, &nY);
        pCurActor = g_FieldScriptVMCurActor;
        pCurActor->walkmeshId = (nMapData >> 14) & 3;
        if ((g_GameSceneMapNum & FIELD_MAP_NUM_MASK) != (nMapData & FIELD_MAP_NUM_BITS)) {
            nFlag = 0;
            nX = 0;
            nY = 0;
            pCurActor->walkmeshId = 0;
        }
        if (g_pGameState->gearRide[partyIndex] != 0) {
            nFlag = 0;
        } else if (g_GamePartyMembers[partyIndex] == CHARACTER_ID_CHUCHU) {
            nFlag = 0;
        }
        pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
        FieldCreateActorSprite(g_FieldCurActorIndex, partyIndex, g_PartyDataBuffers[partyIndex], FIELD_SPRITE_KIND_PARTY, 0, partyIndex, TRUE);
        g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
        if ((g_GameSceneMapNum & FIELD_MAP_NUM_MASK) != (nMapData & FIELD_MAP_NUM_BITS)) {
            g_FieldScriptVMCurActor->walkmeshId = 0;
        }
        FieldScriptPlaceActorOnWalkmesh(nX, nY);
        FieldActorApplyPositionTransform();
        g_FieldScriptVMCurActor->scriptFlags.flags = (g_FieldScriptVMCurActor->scriptFlags.flags | FIELD_SCRIPT_FLAG_TYPE_PLAYER) & ~(FIELD_SCRIPT_FLAG_TYPE_PEOPLE | FIELD_SCRIPT_FLAG_TYPE_ROBOT);
        if (nFlag == 0) {
            g_FieldActors[g_FieldCurActorIndex].status |= ACTOR_STATUS_INVISIBLE;
        }
    } else {
        FieldScriptVMHandlerSetActorModelFromSpriteIndex0();
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        g_FieldScriptVMCurActor->flags |= ACTOR_FLAG_HIDDEN;
        return;
    }
    if (g_FieldWalkmeshTriCount - 1 < g_FieldScriptVMCurActor->walkmeshId) {
        g_FieldScriptVMCurActor->walkmeshId = 0;
    }
    g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_NO_DIALOG;
    g_FieldScriptVMCurActor->flags |= (ACTOR_FLAG_UPDATE_OFFSCREEN | ACTOR_FLAG_HIDDEN);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldActorCopyTransform(int dstActorIndex, int srcActorIndex) {
    ActorData* pDst;
    ActorData* pSrc;
    int i;

    pDst = g_FieldActors[dstActorIndex].pActorData;
    pSrc = g_FieldActors[srcActorIndex].pActorData;
    for (i = 0; i < FIELD_WALKMESH_SET_COUNT; i++) {
        pDst->walkmeshTriIds[i] = pSrc->walkmeshTriIds[i];
    }
    pDst->walkmeshId = pSrc->walkmeshId;
    pDst->scriptYPos = pSrc->scriptYPos;
    pDst->curYPos = pSrc->curYPos;
    pDst->curTriNormal.vx = pSrc->curTriNormal.vx;
    pDst->curTriNormal.vy = pSrc->curTriNormal.vy;
    pDst->curTriNormal.vz = pSrc->curTriNormal.vz;
    pDst->position.vx = pSrc->position.vx;
    pDst->position.vy = pSrc->position.vy;
    pDst->position.vz = pSrc->position.vz;
    FieldMatrixCopyRotation(&g_FieldActors[dstActorIndex].transformMatrix, &g_FieldActors[srcActorIndex].transformMatrix);
    FieldMatrixCopyTranslation(&g_FieldActors[dstActorIndex].transformMatrix, &g_FieldActors[srcActorIndex].transformMatrix);
    g_FieldActors[dstActorIndex].pSpriteData->position.x = g_FieldActors[srcActorIndex].pActorData->position.vx;
    g_FieldActors[dstActorIndex].pSpriteData->position.y = g_FieldActors[srcActorIndex].pActorData->position.vy;
    g_FieldActors[dstActorIndex].pSpriteData->position.z = g_FieldActors[srcActorIndex].pActorData->position.vz;
}

void FieldScriptVMHandlerSetActorModelFromPartyMember(void) {
    FieldActor* pFieldActor;
    u_short nStatus;
    int partyId;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    partyId = FieldCharacterIdToPartySlot(FieldPartySlotToCharacter(FieldScriptVMGetArgument(1)));
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    if (partyId != -1) {
        FieldCreateActorSprite(g_FieldCurActorIndex, partyId, g_PartyDataBuffers[partyId], FIELD_SPRITE_KIND_PARTY_ALT_PAGE, 0, partyId, TRUE);
        nStatus = g_FieldActors[g_FieldCurActorIndex].status;
        D_800AFD20 = -0xC0;
        g_FieldActors[g_FieldCurActorIndex].status = nStatus & ~ACTOR_STATUS_INVISIBLE;
        FieldActorApplyPositionTransform();
        g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_PEOPLE;
        g_FieldScriptVMCurActor->scriptFlags.flags &= ~FIELD_SCRIPT_FLAG_MAP_TRANSITION;
        g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
    } else {
        FieldCreateActorSprite(g_FieldCurActorIndex, 0, g_PartyDataBuffers[0], FIELD_SPRITE_KIND_PARTY, 0, 0, TRUE);
        g_FieldScriptVMCurActor->scriptFlags.fields.isDisabled = TRUE;
        g_FieldScriptVMScriptEndFlag = 1;
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->flags |= ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern u8 g_FieldCharacterSpriteIndices[];

void FieldScriptVMHandlerSetActorModelFromPartySlot(void) {
    FieldActor* pFieldActor;
    s32 nReloadFlags;
    void* pSprite;
    void* pOldSprite;
    int characterId;
    int partyId;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    characterId = FieldPartySlotToCharacter(FieldScriptVMGetArgument(1));
    partyId = FieldCharacterIdToPartySlot(characterId);
    g_FieldScriptVMCurActor->characterId = characterId;
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    if (partyId != -1) {
        if (partyId == 0) {
            g_PlayerActorIndex = g_FieldCurActorIndex;
            g_FieldPlayerActorIndex16 = g_FieldCurActorIndex;
            g_FieldScriptVMCurActor->scriptFlags.flags |= (FIELD_SCRIPT_FLAG_TYPE_PLAYER | FIELD_SCRIPT_FLAG_PLAYER_ACTOR);
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~FIELD_SCRIPT_FLAG_MAP_TRANSITION;
        }
        g_FieldPartyActorSlots[partyId] = g_FieldCurActorIndex;
        nReloadFlags = g_FieldSceneReloadFlags;
        if (nReloadFlags != 0) {
            // Declared here, not at the top: the offset chain folds into the load if
            // these allocnos are created earlier. The separate byte offset local is what
            // splits retail's two caller-saved registers.
            FieldSpriteDataBlob* pSpriteData = g_FieldSpriteData;
            s32* pOffsets = &pSpriteData->offsets[g_FieldCharacterSpriteIndices[characterId]];
            s32 nByteOffset = nReloadFlags * 4;
            pSprite = (void*)(*(s32*)((u8*)pOffsets + nByteOffset) + (s32)pSpriteData);
            FieldCreateActorSprite(g_FieldCurActorIndex, g_FieldCharacterSpriteIndices[characterId] + nReloadFlags, pSprite, FIELD_SPRITE_KIND_MAP, 0,
                (g_FieldCharacterSpriteIndices[characterId] + g_FieldSceneReloadFlags) | FIELD_SPRITE_SOURCE_MAP, TRUE);
            g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_PLAYER;
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_TYPE_PEOPLE | FIELD_SCRIPT_FLAG_TYPE_ROBOT);
            if (g_pGameState->gearRide[partyId] != 0) {
                pOldSprite = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
                g_FieldActors[g_FieldCurActorIndex].pSpriteData = g_FieldActors[g_FieldPartyGearActorIndices[partyId]].pSpriteData;
                g_FieldActors[g_FieldPartyGearActorIndices[partyId]].pSpriteData = pOldSprite;
                g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_ROBOT;
                g_FieldScriptVMCurActor->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_TYPE_PEOPLE | FIELD_SCRIPT_FLAG_TYPE_PLAYER);
            }
        } else {
            FieldCreateActorSprite(g_FieldCurActorIndex, partyId, g_PartyDataBuffers[partyId], FIELD_SPRITE_KIND_PARTY, 0, partyId, TRUE);
            g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_PLAYER;
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_TYPE_PEOPLE | FIELD_SCRIPT_FLAG_TYPE_ROBOT);
        }
        g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
        D_800AFD20 = -0xC0;
        FieldScriptPlaceActorAtEntrance(FieldScriptVMGetVariableValue(SCRIPT_VAR_NEXT_MAP_FLAGS));
        FieldActorApplyPositionTransform();
        g_FieldScriptVMCurActor->flags &= ~ACTOR_FLAG_HIDDEN;
    } else {
        FieldCreateActorSprite(g_FieldCurActorIndex, 0, g_PartyDataBuffers[0], FIELD_SPRITE_KIND_PARTY, 0, 0, TRUE);
        g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_DISABLED;
        g_FieldScriptVMScriptEndFlag = 1;
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->flags |= ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE;
    }
    g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_NO_DIALOG;
    g_FieldScriptVMCurActor->flags |= ACTOR_FLAG_UPDATE_OFFSCREEN;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldPlayerSetMapTransitionFlag(void) {
    g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags |= FIELD_SCRIPT_FLAG_MAP_TRANSITION;
}

// pPosition views the 16.16 fixed-point position as its halves: 1, 3 and 5 are
// the integer vx, vy and vz.
void FieldActorApplyPositionTransform(void) {
    SpriteData* pSpriteData;
    ActorData* pActor;
    s16* pPosition;
    u16 curY;

    pActor = g_FieldScriptVMCurActor;
    pPosition = (s16*)&pActor->position;
    pSpriteData = g_FieldActors[g_FieldCurActorIndex].pSpriteData;

    g_FieldActors[g_FieldCurActorIndex].childMatrix.t[0] = g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[0] = pPosition[1];
    g_FieldActors[g_FieldCurActorIndex].childMatrix.t[1] = g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[1] = pPosition[3];
    g_FieldActors[g_FieldCurActorIndex].childMatrix.t[2] = g_FieldActors[g_FieldCurActorIndex].transformMatrix.t[2] = pPosition[5];

    pSpriteData->position.x = pActor->position.vx;
    pSpriteData->position.y = pActor->position.vy;
    pSpriteData->position.z = pActor->position.vz;
    pSpriteData->step.y = 0;

    curY = ((u16*)pPosition)[3];
    pSpriteData->groundY = curY;
    pActor->curYPos = curY;
}

void FieldScriptVMHandlerSetActorModelFromSpriteIndex0(void) {
    FieldSpriteDataBlob* pSpriteData;

    pSpriteData = g_FieldSpriteData;
    FieldCreateActorSprite(g_FieldCurActorIndex, 0, (void*)(pSpriteData->offsets[0] + (s32)pSpriteData), FIELD_SPRITE_KIND_MAP, 0, FIELD_SPRITE_SOURCE_MAP, TRUE);
    FieldActorApplyPositionTransform();
    g_FieldScriptVMCurActor->scriptFlags.fields.blockedByMaterialP = TRUE;
    g_FieldScriptVMCurActor->flags |= ACTOR_FLAG_HIDDEN;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerSetGearObjectCapacity(void) {
    g_FieldGearObjectCapacity = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerStoreDiscNumber(void) {
    int nAddress;

    nAddress = FieldScriptVMGetInstructionArgument(1) & 0xFFFF;
    FieldScriptMemoryWriteU16(nAddress, ArchiveGetDiscNumber());
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerWaitWhileFieldModeSet(void) {
    if (g_FieldMode == FIELD_MODE_PLAIN) {
        g_FieldScriptVMCurActor->scriptInstructionPointer++;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer--;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptVMHandlerStepStream(void) {
    g_FieldScriptVMStopFlag = 1;
    g_FieldStreamStepRequests++;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerReleaseActorModel(void) {
    ActorData* pActor;
    s32 nModelIndex;

    pActor = g_FieldScriptVMCurActor;
    nModelIndex = pActor->flags12C.fields.gearModelSlot;
    pActor->flags &= ~ACTOR_FLAG_GEAR_MODEL;
    switch (SCRIPT_READ_U8_REL(1)) {
        case FIELD_SCRIPT_MODEL_STOP:
            g_LibGearModels[nModelIndex]->doUpdate = 0;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;
        case FIELD_SCRIPT_MODEL_LOAD:
            LibGearFreeModel(pActor->flags12C.fields.gearModelSlot);
            g_FieldActorModelSlotCount--;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptVMHandlerUpdateActorModelSlot(void) {
    ActorData* pActor;
    s32 nSlot;
    s32 modelId;
    s32 nOffset;
    void* pBuffer;
    s16* pPosition;
    s16 nScale;
    s32 nPositionY;
    Model* pModel;
    ActorData* pSpriteActor;

    if (g_FieldArchiveStreamActive || FieldArchiveTryDataSync() != 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer--;
        g_FieldScriptVMStopFlag = 1;
        return;
    }

    pActor = g_FieldScriptVMCurActor;
    nSlot = pActor->flags12C.fields.gearModelSlot;
    pActor->flags &= ~ACTOR_FLAG_GEAR_MODEL;
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);

    switch (SCRIPT_READ_U8_REL(1)) {
        case FIELD_SCRIPT_MODEL_STOP:
            g_LibGearModels[nSlot]->doUpdate = 0;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;

        case FIELD_SCRIPT_MODEL_LOAD:
            LibGearFreeModel(g_FieldScriptVMCurActor->flags12C.fields.gearModelSlot);
            modelId = FieldScriptVMGetArgument(5);
            g_FieldActorModelSlotArchiveBase[nSlot] = modelId * FIELD_ARCHIVE_MODEL_ENTRY_COUNT;
            g_FieldModelStreamQueue[0].archiveIndex = modelId * FIELD_ARCHIVE_MODEL_ENTRY_COUNT + FIELD_ARCHIVE_MODEL_ENTRY;
            pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldActorModelSlotArchiveBase[nSlot] + FIELD_ARCHIVE_MODEL_ENTRY), 0);
            g_FieldActorModelSlotDataBuffers[nSlot] = pBuffer;
            g_FieldModelStreamQueue[0].pData = pBuffer;
            g_FieldModelStreamQueue[1].archiveIndex = g_FieldActorModelSlotArchiveBase[nSlot] + FIELD_ARCHIVE_MODEL_ENTRY + 1;
            pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldActorModelSlotArchiveBase[nSlot] + FIELD_ARCHIVE_MODEL_ENTRY + 1), 1);
            g_FieldActorModelSlotSpriteBuffers[nSlot] = pBuffer;
            g_FieldModelStreamQueue[1].pData = pBuffer;
            g_FieldModelStreamQueue[2].archiveIndex = 0;
            g_FieldModelStreamQueue[2].pData = NULL;
            ArchiveStartStreamQueue(g_FieldModelStreamQueue, 0, 0);
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;

        case FIELD_SCRIPT_MODEL_CREATE:
            if (ArchiveCdDataSync(1) == 0) {
                FieldScriptVMGetArgument(2); // the original calls it and drops the result
                nOffset = nSlot + g_FieldActorModelSpriteRow[nSlot];
                LibGearCreateModel(nSlot, 0, g_FieldActorModelSlotDataBuffers[nSlot], g_FieldActorModelSlotSpriteBuffers[nSlot],
                    FIELD_MODEL_TEXTURE_X - (nOffset * FIELD_MODEL_TEXTURE_WIDTH), FIELD_MODEL_TEXTURE_Y, 0,
                    nSlot + FIELD_MODEL_CLUT_Y, &g_FieldState.modelSlotVectors[nSlot]);
                g_FieldState.modelSlotScales[nSlot] = g_LibGearModels[nSlot]->scale;
                HeapFree(g_FieldActorModelSlotSpriteBuffers[nSlot]);

                pSpriteActor = g_FieldScriptVMCurActor;
                pSpriteActor->scriptInstructionPointer += 4;
                pSpriteActor->flags |= ACTOR_FLAG_GEAR_MODEL;
                nScale = (s16)pSpriteActor->scaleX;
                pPosition = (s16*)&pSpriteActor->position;
                g_LibGearModels[nSlot]->scale = (nScale * 5) >> 6;
                // The y is a fixed-point half-word: an int local keeps the sign-extending load.
                pModel = g_LibGearModels[nSlot];
                nPositionY = pPosition[3];
                pModel->groundY = nPositionY;
                g_LibGearModels[nSlot]->pSkeleton->translation.x = pPosition[1];
                g_LibGearModels[nSlot]->pSkeleton->translation.z = pPosition[5];
            } else {
                g_FieldScriptVMCurActor->scriptInstructionPointer--;
            }
            break;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptVMHandlerAllocateActorModelSlot(void) {
    int archiveBase;
    FieldActor* pFieldActor;
    FieldSpriteDataBlob* pSpriteData;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    archiveBase = FieldScriptVMGetArgument(1);
    pSpriteData = g_FieldSpriteData;
    FieldCreateActorSprite(g_FieldCurActorIndex, 0, (void*)(pSpriteData->offsets[0] + (s32)pSpriteData), FIELD_SPRITE_KIND_MAP, 0, FIELD_SPRITE_SOURCE_MAP, TRUE);
    archiveBase *= FIELD_ARCHIVE_MODEL_ENTRY_COUNT;
    FieldActorApplyPositionTransform();
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_PEOPLE;
    g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
    g_FieldScriptVMCurActor->flags |= ACTOR_FLAG_GEAR_MODEL;
    g_FieldScriptVMCurActor->flags &= ~ACTOR_FLAG_HIDDEN;
    g_FieldActorModelSlotArchiveBase[g_FieldActorModelSlotCount] = archiveBase;
    g_FieldActorModelSpriteRow[g_FieldActorModelSlotCount] = 0;
    g_FieldScriptVMCurActor->flags12C.fields.gearModelSlot = g_FieldActorModelSlotCount & 7;
    g_FieldActorModelSlotCount++;
}

void FieldScriptVMHandlerSetActorModelFromSpriteIndexWithClut(void) {
    int spriteIndex;
    int clutIndex;
    FieldActor* pFieldActor;
    FieldSpriteDataBlob* pSpriteData;
    void* pSprite;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    spriteIndex = FieldScriptVMGetArgument(1);
    pSpriteData = g_FieldSpriteData;
    pSprite = (void*)(pSpriteData->offsets[spriteIndex] + (s32)pSpriteData);
    clutIndex = FieldScriptVMGetArgument(3);
    FieldCreateActorSprite(g_FieldCurActorIndex, spriteIndex, pSprite, FIELD_SPRITE_KIND_MAP, clutIndex, spriteIndex | FIELD_SPRITE_SOURCE_MAP, TRUE);
    FieldActorApplyPositionTransform();
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_PEOPLE;
    g_FieldScriptVMCurActor->scriptFlags.flags &= ~FIELD_SCRIPT_FLAG_MAP_TRANSITION;
    g_FieldScriptVMCurActor->flags &= ~ACTOR_FLAG_HIDDEN;
    g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
}

void FieldScriptVMHandlerSetActorModelFromSpriteIndex(void) {
    int spriteIndex;
    FieldActor* pFieldActor;
    FieldSpriteDataBlob* pSpriteData;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    spriteIndex = FieldScriptVMGetArgument(1);
    pSpriteData = g_FieldSpriteData;
    FieldCreateActorSprite(g_FieldCurActorIndex, spriteIndex, (void*)(pSpriteData->offsets[spriteIndex] + (s32)pSpriteData), FIELD_SPRITE_KIND_MAP, 0, spriteIndex | FIELD_SPRITE_SOURCE_MAP, FALSE);
    FieldActorApplyPositionTransform();
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_PEOPLE;
    g_FieldScriptVMCurActor->scriptFlags.flags &= ~FIELD_SCRIPT_FLAG_MAP_TRANSITION;
    g_FieldScriptVMCurActor->flags &= ~ACTOR_FLAG_HIDDEN;
    g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
}
