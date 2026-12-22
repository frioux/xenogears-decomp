#include "common.h"
#include "main/game.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/script_vm.h"
#include "field/effects.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/debug.h"
#include "psyq/libgpu.h"
#include "psyq/libcd.h"

extern s32 g_FieldScriptVMScriptEndFlag;
extern s32 g_FieldCurActorIndex; // Current actor index
extern s32 g_FieldScriptVMStopFlag;

extern void func_800379C8(char*, ...);
extern char g_FieldScriptVMStackErrorFormat[]; // "STACKERR ACT=%d\n"

// Script variable addresses this file writes, named for what the stored value is
#define SCRIPT_VAR_PLAYER_DIRECTION 0x6
#define SCRIPT_VAR_CAMERA_DIRECTION 0x8
#define SCRIPT_VAR_PLAYER_POS_X 0x1E
#define SCRIPT_VAR_PLAYER_POS_Z 0x20
#define SCRIPT_VAR_PLAYER_POS_Y 0x22
#define SCRIPT_VAR_SCENE_DIP 0x24
#define SCRIPT_VAR_MAP_NUM 0x3C
#define SCRIPT_VAR_PARTY_MEMBER_1 0x3E
#define SCRIPT_VAR_PARTY_MEMBER_2 0x40
#define SCRIPT_VAR_PARTY_MEMBER_3 0x42
#define SCRIPT_VAR_BATTLE_CLOCK 0x44
#define SCRIPT_VAR_DISC_CHANGE_REQUEST 0x46

// ActorData::flags bit 20: the actor is excluded from the routine pass entirely.
#define ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE 0x100000
// A script slot's flags_0x12 when it holds no priority yet.
#define ACTOR_SCRIPT_PRIORITY_NONE 0xF
// A script slot that holds no script: currentIP/scriptId once the slot is idle or its script ended.
#define ACTOR_SCRIPT_CURRENT_IP_NONE 0xFFFF
#define ACTOR_SCRIPT_SCRIPT_ID_NONE 0xFF
// Instructions a VM pass may run: one actor's routine pass per frame, the count a pass is abandoned
// as a runaway script at, no budget at all, and the step the extend-limit opcode adds.
#define FIELD_SCRIPT_VM_ACTOR_INSTRUCTION_LIMIT 8
#define FIELD_SCRIPT_VM_INSTRUCTION_LIMIT 1024
#define FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_NONE 0xFFFF
#define FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_EXTEND 32
// Frames the script's map position pair waits before it steps once.
#define FIELD_SCRIPT_WALK_FRAME_COUNTER_MAX 31

// Store instruction pointer + 5 on stack
void FieldScriptVMHandlerCallScript(void) {
    if (g_FieldScriptVMCurActor->flags12C_0x6 != SCRIPT_MAX_STACK_SIZE) {
        g_FieldScriptVMCurActor->scriptPointersStack[g_FieldScriptVMCurActor->flags12C_0x6] = g_FieldScriptVMCurActor->scriptInstructionPointer + 5;
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(1);
        g_FieldScriptVMCurActor->flags12C_0x6++;
        return;
    }

    // Error
    if (g_FieldSystemMode == 0) {
        func_800379C8(g_FieldScriptVMStackErrorFormat, g_FieldCurActorIndex);
    }
    g_FieldScriptVMStopFlag = 1;
}

// Store instruction pointer + 3 on stack
void FieldScriptVMHandlerCallScriptShort(void) {
    if (g_FieldScriptVMCurActor->flags12C_0x6 != SCRIPT_MAX_STACK_SIZE) {
        g_FieldScriptVMCurActor->scriptPointersStack[g_FieldScriptVMCurActor->flags12C_0x6] = g_FieldScriptVMCurActor->scriptInstructionPointer + 3;
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(1);
        g_FieldScriptVMCurActor->flags12C_0x6++;
        return;
    }
    
    // Error
    if (g_FieldSystemMode == 0) {
        func_800379C8(g_FieldScriptVMStackErrorFormat, g_FieldCurActorIndex);
    }
    g_FieldScriptVMStopFlag = 1;
}

// Restore instruction pointer from stack
void FieldScriptVMHandlerReturn(void) {
    // Error, invalid stack value
    if (!g_FieldScriptVMCurActor->flags12C_0x6) {
        if (g_FieldSystemMode == 0) {
            func_800379C8(g_FieldScriptVMStackErrorFormat, g_FieldCurActorIndex);
        }
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x12 = 0xFF;
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].scriptId = ACTOR_SCRIPT_SCRIPT_ID_NONE;
        g_FieldScriptVMScriptEndFlag = 1;
        g_FieldScriptVMStopFlag = 1;
        return;
    }
    
    g_FieldScriptVMCurActor->flags12C_0x6--;
    g_FieldScriptVMCurActor->scriptInstructionPointer = g_FieldScriptVMCurActor->scriptPointersStack[g_FieldScriptVMCurActor->flags12C_0x6];
}

void FieldScriptVMHandlerResetScriptSlots(void) {
    int i;
    
    for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
        g_FieldScriptVMCurActor->scripts[i].waitTimer = 0;
        g_FieldScriptVMCurActor->scripts[i].state = SCRIPT_STATE_IDLE;
        g_FieldScriptVMCurActor->scripts[i].flags_0x12 = ACTOR_SCRIPT_PRIORITY_NONE;
        g_FieldScriptVMCurActor->scripts[i].currentIP = ACTOR_SCRIPT_CURRENT_IP_NONE;
        g_FieldScriptVMCurActor->scripts[i].isInUse = 0;
        g_FieldScriptVMCurActor->scripts[i].scriptId = ACTOR_SCRIPT_SCRIPT_ID_NONE;
        g_FieldScriptVMCurActor->scripts[i].flags_0 = 0xFFFF;
        g_FieldScriptVMCurActor->scripts[i].flags_0x17 = 0x0;
    }

    g_FieldScriptVMCurActor->curScriptIndex = 0;
    g_FieldScriptVMCurActor->waitScriptIndex = 0;
    g_FieldScriptVMCurActor->dialogFlags = 0;
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->flags12C_0x6 = 0;
}

// Yield / Stop, but change IP conditionally
void FieldScriptVMHandlerStopAndRetargetQueuedScripts(void) {
    int i;

    for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
        if (g_FieldScriptVMCurActor->scripts[i].flags_0x12 == 7) {
            g_FieldScriptVMCurActor->scripts[i].currentIP = FieldScriptGetBytecodeOffset(g_FieldCurActorIndex, 1);
        }
    }

    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x12 = 0xFF;
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].scriptId = ACTOR_SCRIPT_SCRIPT_ID_NONE;
    g_FieldScriptVMStopFlag = 1;
}

// Yield / Stop Handler
void FieldScriptVMHandlerEndScript(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x12 = 0xFF;
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].scriptId = ACTOR_SCRIPT_SCRIPT_ID_NONE;
    g_FieldScriptVMScriptEndFlag = 1;
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptVMHandlerConditionalJmp(void) {
    int nValue2;
    int nValue1;
    int nArgumentsType;
    int nCondCheck;
    int nCondResult;
    int nConditionType;

    nValue2 = 0;
    nValue1 = 0;
    nArgumentsType = SCRIPT_READ_U8_REL(5) & 0xF0;
    switch (nArgumentsType) {
    case 0x0:
        nValue1 = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(1) & 0xFFFF);
        nValue2 = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(3) & 0xFFFF);
        if (FieldScriptVMGetVariableSign(FieldScriptVMGetInstructionArgument(1) & 0xFFFF) != FIELD_SCRIPT_VM_VAR_SIGNED) {
            nValue2 = (u_short)nValue2;
        } else {
            nValue2 = (short)nValue2;
        }
        break;
    case 0x40:
        nValue1 = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(1) & 0xFFFF);
        nValue2 = FieldScriptVMGetInstructionArgumentS16(3);
        if (FieldScriptVMGetVariableSign(FieldScriptVMGetInstructionArgument(1) & 0xFFFF) != FIELD_SCRIPT_VM_VAR_SIGNED) {
            nValue2 = (u_short)nValue2;
        }
        break;
    case 0x80:
        nValue1 = FieldScriptVMGetInstructionArgumentS16(1);
        nValue2 = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(3) & 0xFFFF);
        if (FieldScriptVMGetVariableSign(FieldScriptVMGetInstructionArgument(3) & 0xFFFF) != FIELD_SCRIPT_VM_VAR_SIGNED) {
            nValue1 = (u_short)nValue1;
        }
        break;
    case 0xC0:
        nValue1 = FieldScriptVMGetInstructionArgumentS16(1);
        nValue2 = FieldScriptVMGetInstructionArgumentS16(3);
        break;
    }
    
    nCondResult = 0;
    nConditionType = SCRIPT_READ_U8_REL(5) & 0xF;
    switch (nConditionType) {
        case FIELD_SCRIPT_VM_COND_EQUAL:
            if (nValue1 == nValue2) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_NOT_EQUAL2:
            if (nValue1 != nValue2) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_LT:
            nCondCheck = nValue2 < nValue1;
            if (nCondCheck) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_LT2:
            nCondCheck = nValue1 < nValue2;
            if (nCondCheck) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_GTE:
            if (nValue1 >= nValue2) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_GTE2:
            if (nValue2 >= nValue1) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_AND:
            nCondCheck = nValue1 & nValue2;
            if (nCondCheck) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_NOT_EQUAL:
            if (nValue1 != nValue2) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_OR:
            nCondCheck = nValue1 | nValue2;
            if (nCondCheck) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_AND2:
            nCondCheck = nValue1 & nValue2;
            if (nCondCheck) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_NAND:
            nCondCheck = ~nValue1 & nValue2;
            if (nCondCheck) nCondResult++;
            break;
    }
    
    if (nCondResult == 1) {
        g_FieldScriptVMCurActor->scriptInstructionPointer = g_FieldScriptVMCurActor->scriptInstructionPointer + 8;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(6);
    }
}

void FieldScriptVMHandlerJmp(void) {
    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(1);
}

void FieldScriptVMHandlerExtendInstructionLimit(void) {
    g_FieldScriptMaxInstructionCount += FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_EXTEND;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMRun(int maxInstructionCount) {
    int nInstructionCount;
    u_short nInstructionPointer;
    u_char nHandlerIndex;

    g_FieldScriptVMStopFlag = 0;
    g_FieldScriptMaxInstructionCount = maxInstructionCount;

    for (nInstructionCount = 0; nInstructionCount < g_FieldScriptMaxInstructionCount; nInstructionCount++) {
        /* TODO: delete this asm() when we hit 100% matching.
         *
         * The current working theory is that there was some debugging code injected here, most likely a break
         * instruction, and they just changed the define to an empty string for the release build. This caused
         * the loop optimization for this function to break, which is why you see a noop in the jump's delay
         * slot. From all testing done with code structure and compiler arguments, this appears to be the only
         * way to make the function match.
         */
        asm(ASM_BREAKPOINT);
        if (nInstructionCount > FIELD_SCRIPT_VM_INSTRUCTION_LIMIT) {
            if (g_FieldSystemMode == SYSTEM_PC_HARDDRIVE) {
                func_800379C8(g_FieldScriptVMEventLoopErrorFormat, g_FieldCurActorIndex); // Error printing
            }
            return;
        }
        nInstructionPointer = g_FieldScriptVMCurActor->scriptInstructionPointer;
        nHandlerIndex = SCRIPT_READ_U8(nInstructionPointer);
        g_FieldScriptVMHandlers[nHandlerIndex]();

        if (g_FieldScriptVMScriptEndFlag == 0) {
            g_FieldScriptMaxInstructionCount = FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_NONE;
        }

        // Various exit checks
        if ((g_FieldEntryRoutineFinished != 0 && (g_FieldMapChangeRequestGate == 0 ||  g_FieldEntryStateGate == 0 ||  g_FieldMapTransitionGate == 0))) {
            return;
        }

        if (g_FieldScriptVMStopFlag == 1 && g_FieldScriptVMScriptEndFlag == g_FieldScriptVMStopFlag) {
            return;
        }

    }

}

// Two spellings are load-bearing for this match (100.00%, retail's exact 636 bytes / 159 insns):
// 1. the loop pointer is a `volatile FieldActor*` - retail loads pActorData (0x4C) twice, a dead
//    temp for the flags guard and a fresh one in the join block, and every non-volatile spelling
//    lets gcc 2's extended-basic-block cse merge the two (628 bytes, 2 insns short).
// 2. the "no free script slot" arm reads g_FieldScriptVMCurActor into its own local (pArmActor)
//    instead of reusing pActor: one variable used on two disjoint paths is one global allocno,
//    and reusing it kept pActorData in $a1 where retail has it in $a0.
extern s32 g_FieldMode;
extern s32 g_FieldActiveActorCount;
extern s32 g_FieldPlayerInputEnabled;
extern s32 g_FieldTextBoxOpenCount;
extern u_char g_FieldPartyMoveInProgress;
extern s32 g_FieldPartyActorSlots[MAX_PARTY_MEMBERS];
extern FieldActor* g_FieldScriptVMCurFieldActor;

void FieldScriptRunActorRoutines(void) {
    int i;
    int j;
    int nActorCount;
    int nMinPriority;
    u_short nInstructionPointer;
    ActorData* pActor;
    ActorData* pArmActor;
    volatile FieldActor* pFieldActor;
    u_char bSlotLocked;
    u_int nScriptFlags;

    if (g_FieldMode == 1) {
        nActorCount = 1;
    } else {
        nActorCount = g_FieldActiveActorCount;
    }
    g_FieldPlayerInputEnabled = 0;
    g_FieldTextBoxOpenCount = 0;

    for (i = 0; i < nActorCount; i++) {
        pFieldActor = (volatile FieldActor*)(i * sizeof(FieldActor) + (s32)g_FieldActors);
        if (!(pFieldActor->status & 0xF00)) {
            continue;
        }

        if (pFieldActor->pActorData->flags & ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE) {
            continue;
        }

        if (g_FieldEntryRoutineFinished != 0 && (g_FieldMapChangeRequestGate == 0 || g_FieldEntryStateGate == 0 || g_FieldMapTransitionGate == 0)) {
            return;
        }

        pActor = pFieldActor->pActorData;
        nScriptFlags = pActor->scriptFlags.flags;
        nScriptFlags &= ~0x1000000;
        do { } while (0);
        pActor->scriptFlags.flags = nScriptFlags;
        bSlotLocked = g_FieldPartyMoveInProgress;

        g_FieldScriptVMCurFieldActor = pFieldActor;
        g_FieldCurActorIndex = i;
        g_FieldScriptVMCurActor = pActor;

        // Pick the script slot with the lowest priority
        nMinPriority = ACTOR_SCRIPT_PRIORITY_NONE;
        if (bSlotLocked != 0) {
            for (j = 0; j < MAX_PARTY_MEMBERS; j++) {
                if (g_FieldPartyActorSlots[j] != ACTOR_ID_INVALID && g_FieldPartyActorSlots[j] == i) {
                    goto next_actor;
                }
            }
        }

        for (j = 0; j < ACTOR_MAX_NUM_SCRIPTS; j++) {
            if (g_FieldScriptVMCurActor->scripts[j].flags_0x12 <= nMinPriority) {
                nMinPriority = g_FieldScriptVMCurActor->scripts[j].flags_0x12;
                g_FieldScriptVMCurActor->curScriptIndex = j;
            }
        }

        if (nMinPriority == ACTOR_SCRIPT_PRIORITY_NONE) {
            nInstructionPointer = FieldScriptGetBytecodeOffset(i, 1);
            pArmActor = g_FieldScriptVMCurActor;
            pArmActor->scripts[0].currentIP = nInstructionPointer;
            pArmActor->curScriptIndex = 0;
            pArmActor->scripts[0].flags_0x12 = 7;
        }

        nInstructionPointer = g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].currentIP;
        g_FieldScriptVMScriptEndFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer = nInstructionPointer;
        if (!(g_FieldScriptVMCurActor->scriptFlags.flags & 1)) {
            FieldScriptVMRun(FIELD_SCRIPT_VM_ACTOR_INSTRUCTION_LIMIT);
        }
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].currentIP = g_FieldScriptVMCurActor->scriptInstructionPointer;

    next_actor:
        ;
    }
}




// Changes current actor to the top of the field actor array and runs a script routine on it
extern FieldActor* g_FieldScriptVMCurFieldActor;
extern s32 g_FieldEntryRoutineFinished;
void FieldScriptRunFirstActorRoutine(int scriptRoutineIndex) {
    int i;
    ActorData* pNewActor;

    // Change current actor to the first actor in the list
    g_FieldScriptVMCurFieldActor = g_FieldActors;
    g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
    pNewActor = HeapAlloc(sizeof(ActorData), 0x1);
    *pNewActor = *g_FieldScriptVMCurFieldActor->pActorData;

    // Reset all event slots
    for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
        g_FieldScriptVMCurActor->scripts[i].waitTimer = 0;
        g_FieldScriptVMCurActor->scripts[i].state = SCRIPT_STATE_IDLE;
        g_FieldScriptVMCurActor->scripts[i].flags_0x12 = ACTOR_SCRIPT_PRIORITY_NONE;
        g_FieldScriptVMCurActor->scripts[i].currentIP = ACTOR_SCRIPT_CURRENT_IP_NONE;
        g_FieldScriptVMCurActor->scripts[i].isInUse = 0x0;
        g_FieldScriptVMCurActor->scripts[i].scriptId = ACTOR_SCRIPT_SCRIPT_ID_NONE;
        g_FieldScriptVMCurActor->scripts[i].flags_0 = 0xFFFF;
        g_FieldScriptVMCurActor->scripts[i].flags_0x17 = 0x0;
    }
    
    g_FieldCurActorIndex = 0;
    g_FieldEntryRoutineFinished = 0;
    g_FieldScriptVMScriptEndFlag = 0;

    // Run entry point routine
    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptGetBytecodeOffset(0, scriptRoutineIndex);
    FieldScriptVMRun(FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_NONE);
    g_FieldEntryRoutineFinished = 1;

    // Running VM bytecode will likely have changed some fields, so they are copied back into the top
    // of the actor array.
    *g_FieldScriptVMCurFieldActor->pActorData = *pNewActor;
    HeapFree(pNewActor);
}


extern s32 g_FieldScriptRoutineRunning;
extern void func_800ACE24();
void FieldScriptRunFirstActorRoutine3(void) {
    g_FieldScriptRoutineRunning = 1;
    FieldScriptRunFirstActorRoutine(3);
    func_800ACE24();
    g_FieldScriptRoutineRunning = 0;
}

extern s32 g_GamePartySkinsInitialized;
extern s32 g_PlayerActorIndex;
extern s32 g_FieldActiveActorCount;
extern void func_800AD898(void);
extern void LibGearSetModelAnimation(u16 modelIndex, u16 bits, s32 arg2);

// Each model slot's animation id, then the slot count
typedef struct {
    s16 animationIds[0x40]; // 0x0
    s32 slotCount;          // 0x80
} FieldModelSlots;

// The screen shake's current offset and its mode
typedef struct {
    VECTOR offset; // 0x0
    u8 pad10[6];   // 0x10
    u8 mode;       // 0x16
} FieldScreenShake;

// The actor array pointer as a struct member: a store through an actor may then
// change it, so it is reloaded for every statement
typedef struct {
    FieldActor* actors;
} FieldActorList;

extern FieldModelSlots g_FieldModelSlots __asm__("g_FieldModelAnimationIds");
extern FieldScreenShake g_FieldScreenShake __asm__("g_FieldScreenShakeOffsetX");

#define FIELD_ACTORS (((FieldActorList*)&g_FieldActors)->actors)
#define FIELD_SCREEN_SHAKE_MODE_MASK 0x7F

// Restore the models' animations on return to the field, then apply the screen
// shake to the actors the scripts are not moving
void func_800A24C4(void) {
    int i;
    ActorData* pActorData;
    VECTOR unused; // the original frame has 16 bytes nothing touches

    if (!g_GamePartySkinsInitialized) {
        return;
    }

    FieldScriptRunFirstActorRoutine(2);
    func_800AD898();

    for (i = 0; i < g_FieldModelSlots.slotCount; i++) {
        LibGearSetModelAnimation(i, 0, g_FieldModelSlots.animationIds[i]);
    }

    pActorData = FIELD_ACTORS[g_PlayerActorIndex].pActorData;
    i = pActorData->canInteract;
    if (i != 0xFF) {
        pActorData->position.vy -= 8;
    }

    for (i = 0; i < g_FieldNumActors; i++) {
        if (i < g_FieldActiveActorCount) {
            if (FIELD_ACTORS[i].pActorData->flags12C_0) {
                continue;
            }
        } else if ((g_FieldScreenShake.mode & FIELD_SCREEN_SHAKE_MODE_MASK) == 0) {
            FIELD_ACTORS[i].transformMatrix.t[0] += g_FieldScreenShake.offset.vx;
            FIELD_ACTORS[i].transformMatrix.t[1] += g_FieldScreenShake.offset.vy;
            FIELD_ACTORS[i].transformMatrix.t[2] += g_FieldScreenShake.offset.vz;
        }

        if ((g_FieldScreenShake.mode & FIELD_SCREEN_SHAKE_MODE_MASK) == 1) {
            FIELD_ACTORS[i].transformMatrix.t[0] += g_FieldScreenShake.offset.vx;
            FIELD_ACTORS[i].transformMatrix.t[1] += g_FieldScreenShake.offset.vy;
            FIELD_ACTORS[i].transformMatrix.t[2] += g_FieldScreenShake.offset.vz;
        }
    }
}















extern s32 g_GamePartySkinsInitialized;
extern s32 g_FieldActiveActorCount;
void FieldLoadActorAnimationFiles(void) {
    ActorData* pActor;
    FieldActor* pFieldActors;
    int i;
    void* pData;

    if (g_GamePartySkinsInitialized) {
        // Read animation files
        for (i = 0; i < g_FieldActiveActorCount; i++) {
            ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0x0);
            pActor = g_FieldActors[i].pActorData;
            if (pActor->specialAnimArchiveIndex != -1) {
                g_FieldScriptVMCurActor = pActor;
                pData = HeapAlloc(ArchiveDecodeAlignedSize(pActor->specialAnimArchiveIndex, pActor) + 8, 0x0);
                g_FieldScriptVMCurActor->pSpecialAnimFile = pData;
                ArchiveReadFileToBuffer(g_FieldScriptVMCurActor->specialAnimArchiveIndex, pData, 0, CdlModeSpeed); // Read from disc into buffer
                ArchiveCdDataSync(0);
            }
        }

        // Set Special animation file
        for (i = 0; i < g_FieldActiveActorCount; i++) {
            pFieldActors = g_FieldActors;
            pActor = pFieldActors[i].pActorData;
            if (pActor->specialAnimArchiveIndex != -1) {
                SpriteSetSpecialAnimFile(pFieldActors[i].pSpriteData, pActor->pSpecialAnimFile);
            }
        }
        
        func_800A3C8C();
        
        if (g_FieldEffects.distortion.isActive) {
            FieldDistortionInitialize(1);
        }
        
        FieldScriptMemoryWriteU16(0x10, 0x0);
        FieldScriptWritePartyMemberIDs();

        // Apply rotation and scale
        for (i = 0; i < g_FieldActiveActorCount; i++) {
            FieldActorApplyRotationAndScale(i);
        }
    }
}

extern void FieldRestoreStateFromSaveBlock(void);
extern void func_80076AC0(int actorIndex, int spriteId, void* pAnimFile, int modelKind, int clutIndex, int spriteVariant,
                          int skipAnimTick);
extern void SpriteAllocClutRect(SpriteData* pSpriteData, s32 count, u_int allocFlags);
extern void* g_PartyDataBuffers[];
extern s32 g_GamePartySkinsInitialized;
extern s32 g_FieldSceneReloadFlags;
extern s32 g_FieldPartyActorIndices[MAX_PARTY_MEMBERS];
extern s32 g_FieldPartyActorSlots[MAX_PARTY_MEMBERS];
extern s32 g_FieldScriptSpritesBuilt;

// The sprite blob g_FieldSpriteData points at: one s32 offset per sprite, measured from the
// blob's own start, so the first sprite sits at offsets[0] (0x4).
typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ s32 offsets[1];
} FieldSpriteDataBlob;

// g_FieldActors and the model/walkmesh/sprite globals that follow it are one contiguous block of
// field state, which is how retail reaches the sprite blob: as 0xC off the actor table's address.
typedef struct {
    /* 0x0 */ FieldActor* volatile actors;
    /* 0x4 */ void* modelFile;
    /* 0x8 */ void* walkmesh;
    /* 0xC */ FieldSpriteDataBlob* spriteData;
} FieldActorTable;

extern FieldActorTable g_FieldActorTable __asm__("g_FieldActors");

// ActorData's words at 0x130/0x134 as the bitfields the sprite setup reads
typedef struct {
    u8 unk0[0x130];
    u32 clutSource0 : 9;
    u32 clutRow1 : 10;
    u32 clutSource1 : 9;
    u32 modelKind : 2;
    u32 unk130_30 : 2;
    u32 clutIndex : 4;
    u32 unk134_4 : 1;
} ActorSpriteBitsView;

#define ACTOR_BITS(p) ((ActorSpriteBitsView*)(p))
#define SPRITE_CLUT(i) \
    ((u_short*)((SpriteDataI3*)((SpriteData*)FIELD_ACTORS[i].pSpriteData)->field_0x7C)->field_0x18)

// Builds every actor's sprite from the source its script data selected, swaps the party's
// riders onto their gear's sprites, then (on a fresh entry) runs each actor's script VM.
void func_800A28D4(void) {
    ActorData* pActor;
    FieldSpriteDataBlob* pSpriteDataBlob;
    void* pSwap;
    void* pSpriteData;
    u16 offset;
    int i;

    if (g_GamePartySkinsInitialized) {
        FieldRestoreStateFromSaveBlock();

        for (i = 0; i < g_FieldActiveActorCount; i++) {
            pActor = FIELD_ACTORS[i].pActorData;
            if (!(pActor->spriteSource & 0x80)) {
                func_80076AC0(i, pActor->spriteId, g_PartyDataBuffers[pActor->spriteSource],
                              ACTOR_BITS(pActor)->modelKind, ACTOR_BITS(pActor)->clutIndex,
                              FIELD_ACTORS[i].pActorData->spriteSource,
                              ACTOR_BITS(FIELD_ACTORS[i].pActorData)->unk134_4);
            } else {
                func_80076AC0(i, pActor->spriteId,
                              (void*)(((FieldSpriteDataBlob*)g_FieldSpriteData)->offsets[pActor->spriteSource & 0x7F] + (s32)g_FieldSpriteData),
                              ACTOR_BITS(pActor)->modelKind, ACTOR_BITS(pActor)->clutIndex,
                              FIELD_ACTORS[i].pActorData->spriteSource,
                              ACTOR_BITS(FIELD_ACTORS[i].pActorData)->unk134_4);

            switch (FIELD_ACTORS[i].pActorData->flags12C_0x10) {
            case 1:
                SpriteAllocClutRect(FIELD_ACTORS[i].pSpriteData, 2, 0);
                SPRITE_CLUT(i)[2] = FIELD_ACTORS[i].pActorData->flags12C_0x12;
                SPRITE_CLUT(i)[3] = ACTOR_BITS(FIELD_ACTORS[i].pActorData)->clutSource0;
                break;
            case 2:
                SpriteAllocClutRect(FIELD_ACTORS[i].pSpriteData, 3, 0);
                SPRITE_CLUT(i)[2] = FIELD_ACTORS[i].pActorData->flags12C_0x12;
                SPRITE_CLUT(i)[3] = ACTOR_BITS(FIELD_ACTORS[i].pActorData)->clutSource0;
                SPRITE_CLUT(i)[4] = ACTOR_BITS(FIELD_ACTORS[i].pActorData)->clutRow1;
                SPRITE_CLUT(i)[5] = ACTOR_BITS(FIELD_ACTORS[i].pActorData)->clutSource1;
                break;
            }
            }
        }

        // A party member riding a gear shows the gear's sprite, so the two actors' sprites are
        // handed over; a rider on foot gets its own model flagged instead.
        if (g_FieldSceneReloadFlags) {
            for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (g_FieldPartyActorSlots[i] != ACTOR_ID_INVALID) {
                    if (g_pGameState->gearRide[i]) {
                        FieldActor* pActors = FIELD_ACTORS;
                        pSwap = pActors[g_FieldPartyActorSlots[i]].pSpriteData;
                        pSpriteData = pActors[g_FieldPartyActorIndices[i]].pSpriteData;
                        pActors[g_FieldPartyActorSlots[i]].pSpriteData = pSpriteData;
                        FIELD_ACTORS[g_FieldPartyActorIndices[i]].pSpriteData = pSwap;

                        FIELD_ACTORS[g_FieldPartyActorIndices[i]].pActorData->scriptFlags.flags |= 0x200;
                        FIELD_ACTORS[g_FieldPartyActorIndices[i]].pActorData->scriptFlags.flags &= ~0x500;
                        FIELD_ACTORS[g_FieldPartyActorIndices[i]].status |= ACTOR_STATUS_INVISIBLE;
                    } else {
                        FIELD_ACTORS[g_FieldPartyActorIndices[i]].pActorData->scriptFlags.flags |= 0x400;
                        FIELD_ACTORS[g_FieldPartyActorIndices[i]].pActorData->scriptFlags.flags &= ~0x300;
                    }
                }
            }
        }
    } else {
        FieldScriptMemoryWriteU16(0x10, 0x0);
        FieldScriptWritePartyMemberIDs();

        for (i = 0; i < g_FieldActiveActorCount; i++) {
            g_FieldScriptVMCurFieldActor = &g_FieldActorTable.actors[i];
            g_FieldCurActorIndex = i;
            g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
            offset = FieldScriptGetBytecodeOffset(i, 2);
            g_FieldScriptVMCurActor->scriptInstructionPointer = offset;
            if (SCRIPT_READ_U8(offset) == 0) {
                g_FieldScriptVMCurActor->flags |= 0x4000000;
            }

            g_FieldScriptVMCurFieldActor = &g_FieldActorTable.actors[i];
            g_FieldCurActorIndex = i;
            g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
            g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptGetBytecodeOffset(i, 0);
        }

        for (i = 0; i < g_FieldActiveActorCount; i++) {
            g_FieldScriptVMCurFieldActor = &g_FieldActorTable.actors[i];
            g_FieldCurActorIndex = i;
            g_FieldScriptSpritesBuilt = 0;
            g_FieldScriptVMScriptEndFlag = 0;
            g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
            FieldScriptVMRun(0xFFFF);

            // The script chose no sprite of its own, so the actor takes the blob's first one.
            if (g_FieldScriptSpritesBuilt == 0) {
                pSpriteDataBlob = g_FieldActorTable.spriteData;
                func_80076AC0(i, 0, (void*)(pSpriteDataBlob->offsets[0] + (s32)pSpriteDataBlob), 0, 0, 0x80, 0);
                g_FieldScriptVMCurActor->flags |= 0x800;
            }
        }
    }
}
















void FieldScriptVMHandlerNop(void) {
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

// Script files contains a sections of sign bits for variables. 
// This function is a bit of a convoluted way to check if a bit in section of data is set or not.
int FieldScriptVMGetVariableSign(int index) {
    return -((g_FieldCurScriptFile->signBits[index >> 6] & (1 << ((index >> 1) & 0x1F))) != 0);
}

int FieldScriptVMGetVariableValue(int index) {
    if (!(g_FieldCurScriptFile->signBits[index >> 6] & (1 << ((index >> 1) & 0x1F)))) {
        return ((short*)&g_FieldScriptMemory)[index >> 1];
    } else {
        return ((u_short*)&g_FieldScriptMemory)[index >> 1];
    }
}

// The dead second test is what keeps the shift in its own register: a plain store coalesces
// both shifts onto $a0 (a global.c allocno tie), while here the same store in two branches
// gcc cross-jumps away emits no branch and leaves the shift to $a2.
void FieldScriptMemoryWriteU16(int index, int value) {
    u_short uValue;
    int nOffset;
    int nStoreOffset;

    uValue = value;
    nOffset = index >> 1;
    if (uValue) {
        ((u_short*)&g_FieldScriptMemory)[index >> 1] = uValue;
    } else if (index || nStoreOffset) {
        nStoreOffset = nOffset;
        ((u_short*)&g_FieldScriptMemory)[nStoreOffset] = uValue;
    } else {
        nStoreOffset = nOffset;
        ((u_short*)&g_FieldScriptMemory)[nStoreOffset] = uValue;
    }
}

// scriptIndex here refers to the index of the script, which will (always?) correspond to an entity index
// routineIndex is an index into the offset table, which points to a bytecode routine in that script.
u_short FieldScriptGetBytecodeOffset(int scriptIndex, int routineIndex) {
    u_short* pOffsets;
    int nOffset;

    pOffsets = (u_short*)&g_FieldCurScriptFile->metadata;
    nOffset = (scriptIndex * (SCRIPT_OFFSET_TABLE_SIZE / sizeof(u_short)) + routineIndex);
    return pOffsets[nOffset];
}

void FieldScriptWritePartyMemberIDs(void) {
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PARTY_MEMBER_1, g_GamePartyMembers[0]);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PARTY_MEMBER_2, g_GamePartyMembers[1]);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PARTY_MEMBER_3, g_GamePartyMembers[2]);
}

extern u16 g_BattleClock;
extern u_char g_GameDiscChangeRequest;
extern s32 g_GameRequestedWdsBankIndex;
extern s32 g_GameSceneMapNum;
extern int FieldGetPlayerActorDirection(void);
extern int FieldGetCameraDirection(void);
void FieldScriptSyncMemoryWithGameState(void) {
    int i;

    g_pGameState->mapNum = g_GameSceneMapNum;
    g_pGameState->wdsBankIndex = g_GameRequestedWdsBankIndex;
    g_pGameState->nextMapFlags = g_pGameState->fieldScriptMemory[1];
    g_pGameState->entryAngle = g_pGameState->fieldScriptMemory[4] << 9;
    FieldScriptMemoryWriteU16(SCRIPT_VAR_BATTLE_CLOCK, g_BattleClock);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_DISC_CHANGE_REQUEST, g_GameDiscChangeRequest);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PLAYER_DIRECTION, FieldGetPlayerActorDirection() & 0xFFFF);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_CAMERA_DIRECTION, FieldGetCameraDirection() & 0xFFFF);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_SCENE_DIP, g_Scene.sceneDIP);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_MAP_NUM, g_GameSceneMapNum);
    FieldScriptWritePartyMemberIDs();

    for (i = 0; i < 0x200; i++) {
        g_pGameState->fieldScriptMemory[i] = ((u_short*)&g_FieldScriptMemory)[i];
    }
}

extern u16 g_FieldScriptButtonsHeld;
extern u16 g_FieldP1ButtonsPressed;
extern char g_PlayTimeSeconds;
extern char g_PlayTimeMinutes;
extern char g_PlayTimeHours;
extern s32 g_PlayerActorIndex;
extern u8 g_FieldScriptMemoryUpdateLocked;
extern s32 g_FieldScriptWalkFrameCounter;
extern s32 g_FieldScriptWalkFlags;
extern s32 D_8004F2F4;
extern void FieldScriptWritePartyMemberPosition(int actorIndex);

// Refreshes the script memory from the field state, and every 0x1F calls walks the map position pair
void FieldScriptUpdateMemoryEachFrame(void) {
    int i;
    int nValue;
    int nLow;
    int nHigh;

    if (g_FieldScriptMemoryUpdateLocked == 1) {
        return;
    }

    g_FieldScriptButtonsHeld |= g_FieldP1ButtonsPressed;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_pGameState->partyMembers[i] = g_GamePartyMembers[i];
    }

    FieldScriptSyncMemoryWithGameState();
    D_8004F2F4 = 0;
    g_FieldScriptWalkFrameCounter++;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_pGameState->gearRide[i] == 1) {
            FieldScriptWritePartyMemberPosition(i);
        }
    }

    if (g_FieldScriptWalkFrameCounter >= FIELD_SCRIPT_WALK_FRAME_COUNTER_MAX) {
        g_FieldScriptWalkFrameCounter = 0;

        // Step the map position pair in the direction the script asked for
        if (!(g_FieldScriptWalkFlags & 0x80)) {
            nValue = FieldScriptVMGetVariableValue(0xA);
            nLow = nValue & 0xFF;
            nHigh = (nValue >> 8) & 0xFF;

            if (!(g_FieldScriptWalkFlags & 4)) {
                if (nLow != 0xFF3B) {
                    nLow++;
                    if (nLow >= 0x3D) {
                        nLow = 0;
                        nHigh++;
                    }
                }
            } else {
                if (nLow == 0) {
                    if (nHigh != 0) {
                        nLow = 0x3B;
                        nHigh--;
                    }
                } else {
                    nLow--;
                }
            }

            FieldScriptMemoryWriteU16(0xA, (nHigh << 8) | (nLow & 0xFF));
        }
    }

    FieldScriptMemoryWriteU16(SCRIPT_VAR_SYSTEM_TIME_LOW, g_PlayTimeSeconds | (g_PlayTimeMinutes << 8));
    FieldScriptMemoryWriteU16(SCRIPT_VAR_SYSTEM_TIME_HIGH, g_PlayTimeHours);

    FieldScriptMemoryWriteU16(SCRIPT_VAR_PLAYER_POS_X, ((s16*)&g_FieldActors[g_PlayerActorIndex].pActorData->position)[1]);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PLAYER_POS_Z, ((s16*)&g_FieldActors[g_PlayerActorIndex].pActorData->position)[5]);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PLAYER_POS_Y, ((s16*)&g_FieldActors[g_PlayerActorIndex].pActorData->position)[3]);
}

extern u8 g_WorldMapSaveBlock[];
extern u8* g_WorldMapSaveCursor;
extern s32 g_FieldActiveActorCount;
extern s32 g_SavedGearRide[3];
extern u_int* g_FieldWalkmeshMaterialFlags;
extern VECTOR g_CameraEye;
extern u8 g_FieldScreenEffectData[];
extern char D_8006FD9C[]; // "SAVESIZE=%d %x\n"
extern void SpriteSaveAnimState(SpriteData* pSpriteData, void* pState);

// Pulls the field state that func_800A3F4C pushed into the save block back out, one memcpy per block,
// then each actor's rotation/status/ActorData and the script memory.
//
// Three scheduler artifacts are load-bearing and cannot be read as intent: the pScriptWorkWords
// restore is a volatile store (without it sched2 hoists the next statement's volatile
// `lw g_FieldActors` above it, which costs the function one instruction and the link), the two
// HeapAlloc results keep their `do {} while (0)` blocks, and taking `pFieldActor` once per iteration
// is what makes the rotation copy's destination address base-first, as retail has it.
void FieldRestoreStateFromSaveBlock(void) {
    int i;
    void* pScriptWorkWords;
    ActorData* pActorData;
    void** pScriptMemory;
    FieldActor* pFieldActor;
    int nStatus;

    g_WorldMapSaveCursor = g_WorldMapSaveBlock;
    g_FieldNumActors = g_WorldMapSaveBlock[0];
    g_WorldMapSaveCursor += 4;
    memcpy(g_FieldScreenEffectData, g_WorldMapSaveCursor, 0x38);

    g_WorldMapSaveCursor += 0x38;
    memcpy((u8*)&g_Scene + 0xC4, g_WorldMapSaveCursor, 0x74);

    g_WorldMapSaveCursor += 0x74;
    memcpy(g_FieldWalkmeshMaterialFlags, g_WorldMapSaveCursor, 0x400);

    g_WorldMapSaveCursor += 0x400;
    memcpy(&g_FieldEffects, g_WorldMapSaveCursor, 0x2E4);

    g_WorldMapSaveCursor += 0x2E4;
    memcpy(&g_CameraEye, g_WorldMapSaveCursor, 0x1C8);

    g_WorldMapSaveCursor += 0x1C8;

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pFieldActor = &g_FieldActors[i];
        memcpy(&pFieldActor->rotation, g_WorldMapSaveCursor, 8);
        g_WorldMapSaveCursor += 8;
        memcpy(&nStatus, g_WorldMapSaveCursor, 4);
        g_FieldActors[i].status = nStatus;

        pActorData = g_FieldActors[i].pActorData;
        pScriptWorkWords = pActorData->pScriptWorkWords;
        g_WorldMapSaveCursor += 0x34;
        memcpy(pActorData, g_WorldMapSaveCursor, sizeof(ActorData));
        ((ActorData volatile*)g_FieldActors[i].pActorData)->pScriptWorkWords = pScriptWorkWords;
        g_WorldMapSaveCursor += 0x138;

        if (g_FieldActors[i].pActorData->flags134 & 0x80) {
            do {
                g_FieldActors[i].pActorData->pTargetTrack = HeapAlloc(0xC, 0);
            } while (0);
            memcpy(g_FieldActors[i].pActorData->pTargetTrack, g_WorldMapSaveCursor, 0xC);
            g_WorldMapSaveCursor += 0xC;
        }
        if (g_FieldActors[i].pActorData->flags12C_0xD) {
            do {
                g_FieldActors[i].pActorData->pScriptArgs = HeapAlloc(0x10, 0);
            } while (0);
            memcpy(g_FieldActors[i].pActorData->pScriptArgs, g_WorldMapSaveCursor, 0x10);
            g_WorldMapSaveCursor += 0x10;
        }
    }

    pScriptMemory = &g_FieldScriptMemory;
    memcpy(pScriptMemory, g_WorldMapSaveCursor, 0x800);
    g_WorldMapSaveCursor += 0x800;
}

// g_FieldNumActors, declared as an array so that its address stays in a register
extern s32 g_FieldNumActorsWords[] __asm__("g_FieldNumActors");

// Pull back the field state func_800A3F4C pushed into the world map save block.
// Parked at 99.77% with retail's 704 bytes: in the SpriteRestoreAnimState block
// retail keeps the element in a0 and its pActorData in a1, cc1 the other way round.
// Ruled out: a second ActorData or element local, FIELD_ACTORS + i, an inline
// element getter, no pActorData local, declaration order, permuter (4 min).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/scripts/virtual_machine", func_800A3C8C);
#else
void func_800A3C8C(void) {
    int i;
    int nDiff;
    u8* pCursor;
    FieldActor* pFieldActor;
    ActorData* pActorData;
    int* pNumActors;

    pNumActors = g_FieldNumActorsWords;
    g_WorldMapSaveCursor = g_WorldMapSaveBlock;
    *pNumActors = g_WorldMapSaveCursor[0];
    g_WorldMapSaveCursor += 0x3C;
    memcpy((u8*)pNumActors - 0xB8, g_WorldMapSaveCursor, 0x74);
    g_WorldMapSaveCursor += 0x920;

    nDiff = 0;
    for (i = 0; i < 3; i++) {
        if (g_SavedGearRide[i] != g_pGameState->gearRide[i]) {
            nDiff++;
        }
    }

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pActorData = FIELD_ACTORS[i].pActorData;
        pCursor = g_WorldMapSaveCursor;
        g_WorldMapSaveCursor += 0xC;
        if (pActorData->specialAnimArchiveIndex != -1 && pActorData->animationOverride != 0xFF) {
            *(u_short*)(pCursor + 0x20) = pActorData->animationOverride;
        }

        pFieldActor = &FIELD_ACTORS[i];
        pActorData = pFieldActor->pActorData;
        if (!(pActorData->flags & 0x1000000) &&
            (g_FieldSceneReloadFlags == 0 || !(pActorData->scriptFlags.flags & 0x600) || nDiff == 0)) {
            SpriteRestoreAnimState(pFieldActor->pSpriteData, g_WorldMapSaveCursor);
        }

        g_WorldMapSaveCursor += 0x168;
        if (FIELD_ACTORS[i].pActorData->flags134 & 0x80) {
            g_WorldMapSaveCursor += 0xC;
        }
        if (FIELD_ACTORS[i].pActorData->flags12C_0xD) {
            g_WorldMapSaveCursor += 0x10;
        }
    }
}
#endif

// Push the field state the world map overwrites into the save block, one memcpy per
// block, then the actors' animation state and the script memory. func_800A3C8C
// pulls it back.
// Parked at 99.65% (2048 bytes, retail 2044): retail keeps &g_WorldMapSaveBlock in
// s1 for the size subtraction and passes one result to both printf arguments; cc1
// puts the address in a temporary and uses one more instruction.
// Lead: computing nSaveSize and then writing the expression out again in both
// arguments (nSaveSize unread) gives 99.96% at 2044 bytes, leaving only s1; a dead
// store, so something else must read the size. Permuter's only gain is a probe
// (identical if/else around the call).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/scripts/virtual_machine", func_800A3F4C);
#else
extern u8 g_FieldScriptMemoryBytes[0x800] __asm__("g_FieldScriptMemory");

void func_800A3F4C(void) {
    ActorData* pActorData;
    u8* pDst;
    SVECTOR* pRot;
    s32 nStatus;
    s32 nSaveSize;
    int i;

    g_WorldMapSaveCursor = g_WorldMapSaveBlock;
    g_WorldMapSaveBlock[0] = g_FieldNumActors;
    g_WorldMapSaveCursor += 4;
    memcpy(g_WorldMapSaveCursor, g_FieldScreenEffectData, 0x38);

    g_WorldMapSaveCursor += 0x38;
    memcpy(g_WorldMapSaveCursor, (u8*)&g_Scene + 0xC4, 0x74);

    g_WorldMapSaveCursor += 0x74;
    memcpy(g_WorldMapSaveCursor, g_FieldWalkmeshMaterialFlags, 0x400);

    g_WorldMapSaveCursor += 0x400;
    memcpy(g_WorldMapSaveCursor, &g_FieldEffects, 0x2E4);

    g_WorldMapSaveCursor += 0x2E4;
    memcpy(g_WorldMapSaveCursor, &g_CameraEye, 0x1C8);

    g_WorldMapSaveCursor += 0x1C8;

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pRot = &g_FieldActors[i].rotation;
        memcpy(g_WorldMapSaveCursor, pRot, 8);
        nStatus = (u_short)g_FieldActors[i].status;
        pDst = (g_WorldMapSaveCursor = g_WorldMapSaveCursor + 8);
        memcpy(pDst, &nStatus, 4);

        pDst = (g_WorldMapSaveCursor = g_WorldMapSaveCursor + 4);
        SpriteSaveAnimState(g_FieldActors[i].pSpriteData, pDst);

        g_WorldMapSaveCursor += 0x30;
        memcpy(g_WorldMapSaveCursor, g_FieldActors[i].pActorData, sizeof(ActorData));

        pDst = (g_WorldMapSaveCursor = g_WorldMapSaveCursor + 0x138);
        pActorData = g_FieldActors[i].pActorData;
        if (pActorData->flags134 & 0x80) {
            memcpy(pDst, pActorData->pTargetTrack, 0xC);
            g_WorldMapSaveCursor += 0xC;
        }
        pActorData = g_FieldActors[i].pActorData;
        if (pActorData->flags12C_0xD) {
            memcpy(g_WorldMapSaveCursor, pActorData->pScriptArgs, 0x10);
            g_WorldMapSaveCursor += 0x10;
        }
    }

    memcpy(g_WorldMapSaveCursor, g_FieldScriptMemoryBytes, 0x800);
    g_WorldMapSaveCursor += 0x800;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_SavedGearRide[i] = g_pGameState->gearRide[i];
    }

    nSaveSize = g_WorldMapSaveCursor - g_WorldMapSaveBlock;
    if (g_FieldSystemMode == 0) {
        func_800379C8(D_8006FD9C, nSaveSize, nSaveSize);
    }
}
#endif

void FieldCopyScreenToFadeTexture(void) {
    FieldCopyScreenToVram(0x2c0,0x100);
}

void FieldCopyScreenToVram(int x, int y) {
    RECT rect;

    rect.w = SCREEN_WIDTH;
    rect.y = 0;
    rect.x = 0;
    rect.h = SCREEN_HEIGHT;
    SetGeomScreen(0x200);
    MoveImage(&rect, x, y);
    FieldRenderSync();
}