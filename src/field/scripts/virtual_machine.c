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

// Best attempt: 74.92% (572 bytes vs 592; frame 0x30 vs 0x40, both with s0-s2+ra).
// Structural match: the count-guarded table loop, the player position.vy -= 8, the
// "if (i < g_FieldActiveActorCount) { if (flags12C_0) continue; } else if (mode == 0) deltas" /
// "if (mode == 1) deltas" pair, and the delta reads through one hoisted pointer to
// g_FieldScreenShakeMode with -0x16/-0x12/-0xE offsets (volatile, so gcc does not hoist them out of
// the loop - that alone was worth 7 points).  What is left:
//  1. the original materialises &g_FieldActorModelSlotCount ONCE ('lui v1,%hi; addiu v1,v1,%lo'), loads
//     the loop count through it ('lw v0,0(v1)') and derives the anim table from the same
//     register ('addiu s2,v1,-128') in the loop preheader, reloading the count as
//     'lw v0,0x80(s2)'.  This C gets three separate address materialisations because
//     gcc 2.7.2 folds '(u8*)&g_FieldActorModelSlotCount - 0x80' into 'la g_FieldActorModelSlotCount-128' and folds the
//     count load to %lo.  Tried: pCount/pAnimTable pointer locals, the inline form,
//     gcc-2.7.2-cdk (74.89%), -G0, -O3 - same shape every time.
//  2. per delta the original loads the delta value BETWEEN the g_FieldActors pointer load
//     and the 'addu' that finishes the actor address, which costs it a load-delay nop
//     (8 insns per field vs 7 here).  Loading the delta into a temp first, or storing
//     through a pointer local, does not move it.
//  3. the 0x10-byte-larger frame means the original had 0x30 bytes of locals this body
//     does not need; cosmetic next to (1) and (2).
// Round 41: (1) is the same fold_rtx wall as field/main/main.c func_80077884 - gcc folds
// the count load back to %lo and re-forms a separate lui/%lo for the table, so the two
// accesses are never expressed off one register.  Also tried the base-relative form
// 'for (i = 0; i < g_FieldActorModelSlotCount; i++) LibGearSetModelAnimation(i, 0, ((s16*)&g_FieldActorModelSlotCount)[i - 0x40);'
// - same result, and it drops the +0x80 reload shape.  (3) is 0x30 bytes of UNUSED locals in
// retail (its saved regs sit at 0x30-0x3C), so a dummy 0x30-byte local would fix the frame
// if the rest ever closes.
// Round 306: the model-animation loop can be made instruction-identical except its preheader.
// Best now 75.68% (568 bytes vs 592):
//     pAnimTable = (s16*)((u8*)&g_FieldActorModelSlotCount - 0x80);
//     for (i = 0; i < ((s32*)((u8*)pAnimTable + 0x80))[0]; i++)
//         LibGearSetModelAnimation(i, 0, pAnimTable[i]);
// reproduces the loop body exactly (lh 0(s0) walk, 'lw v0,0x80(s2)' count reload, the andi 0xFFFF
// in both branch delay slots). Retail's preheader materialises &g_FieldActorModelSlotCount into a
// call-clobbered register ('lui v1,%hi / addiu v1,v1,%lo / lw v0,0(v1)') and then derives the table
// base from it ('addiu s2,v1,-0x80'); the nearest spelling above emits 'lw %lo' + its own
// 'la count-0x80'. 'extern s32 g_FieldActorModelSlotCount[]' + pCount = <array> produces retail's
// la/lw preheader but hands the callee-saved register to &count instead of the table base.
extern s32 g_GamePartySkinsInitialized;
extern s32 g_FieldActorModelSlotCount[]; // animation id table ends 0x80 below the count word
extern s32 g_PlayerActorIndex;
extern s32 g_FieldActiveActorCount;
extern u_char g_FieldScreenShakeMode;
extern void func_800AD898(void);
extern void LibGearSetModelAnimation(u16 modelIndex, u16 bits, s32 arg2);

// PARKED 90.44% (604 bytes against retail's 592, 151 vs 148 insns). Was 85.58 / 592 / size-exact.
// THE LEVER WAS THE EMPTY do/while BARRIER: every one of the six shake updates must be its own
// statement boundary, `do { <update> } while (0);`. Without barriers gcc CSEs the element
// pointer across the three updates and the group shrinks from retail's 3x8=24 insns to 18
// (76.59%, 143 insns); with one barrier per update 5 of the 6 blocks come out VERBATIM as
// retail's 8-insn block
//     lui a0,%hi(g_FieldActors) / lw a0 / lw v1,DELTA(a2) / addu a0,a1,a0 /
//     lw v0,FIELD(a0) / nop / addu v0,v0,v1 / sw v0,FIELD(a0)
// (all three delta reads are then plain `*(volatile s32*)(pShake - 0x16/-0x12/-0xE)`: routing
// t[1] through a static-inline helper, which the old 85.58 body needed, is now WORSE - 88.06).
// What is left:
//  1. the t[1] and t[2] blocks (in BOTH groups) sink the delta load one instruction late:
//     `lw a0,g_FieldActors / nop / addu / lw v0,36(a0) / lw v1,-18(a2) / nop / addu / sw`
//     = 9 insns, retail 8. The addu is scheduled above the delta load in ours and below it in
//     retail; that is the whole 604 vs 592. Tried: the helper on t[1] only (88.06), the
//     barrier written after each update instead of around it (identical code), plain reads
//     with no barriers (76.59).
//  2. frame 0x30 vs retail's 0x40: retail carries vars=32 with NO sp reference anywhere, ours
//     16 - an unreachable 16-byte local in the original, not a spelling we can force.
//  3. anim loop preheader matches except the blez delay slot: ours takes `addiu s2,v0,-128`,
//     retail `andi a0,s1,0xFFFF`. Player block: retail keeps canInteract in $s1 and pActorData
//     in $v1, ours $v1/$a0 (allocator ties, same instruction count).
// Presets on this body: gcc-2.6.0 76.86, gcc-2.7.2-cdk compile-fails. Earlier rounds: permuter
// 3 runs on the 85.58 body, PERMUTER_BETTER each (3056->1867, 2606->2054, 2054->1926).
// ROUND 505: re-measured 90.44% / 604 bytes / 151 insns (retail 148 / 592), unchanged. New measurement: loading each shake delta into a shared `s32 nDelta` local one statement before its update is WORSE - 82.98% / 612 bytes / 153 insns - because the delta load then lands at the top of the block and the `lw g_FieldActors` delay slot gets a plain nop. The 4 bad blocks (t[1] and t[2] in BOTH groups; t[0] is verbatim in both) need the delta load in the `lw $a0,g_FieldActors` load-delay slot, i.e. RTL order lw a0 / lw v1,DELTA(a2) / addu / lw v0,FIELD(a0), which no statement order in C reaches: the `+=` expands the lvalue address first, so the delta load always comes after the element addu.
// ROUND 519: re-unparked and re-measured 90.44% / 604 bytes / 151 insns (retail 592 / 148), unchanged,
// so this note is live. Re-read of the diff this round: the anim-loop PREHEADER is now retail-shaped
// (the file declares `extern s32 g_FieldActorModelSlotCount[];`, so cc1 materialises the address and
// derives the table with addiu s2,v0,-128); what still differs there is only the blez delay slot
// (retail andi a0,s1,0xFFFF, ours addiu s2,v0,-128) and the address register name (v1/v0).
// Do not spend more rounds on item 1 of this note - it is closed. The 3-insn / 12-byte deficit is
// exactly the four t[1]/t[2] delta blocks (item 1 below), i.e. the delta load not reaching the
// lw $a0,g_FieldActors load-delay slot; the 0x30-vs-0x40 frame is retail having 0x30 bytes of
// locals this body does not need. Permuter: 3 runs on the 85.58 body (all PERMUTER_BETTER).
// Round 558 screen (90.44 body): cdk 90.50 (best), gcc-2.6.0 76.86, cdk -G0 75.60 - the 3-instruction / 12-byte deficit above is preset-independent.
// ROUND 5xx: re-measured the live body at 90.44% / 604 bytes / 151 insns (retail 592 / 148) - unchanged,
// so this park is still the best. Two more spellings measured dead on it, byte-identical:
// an empty do { } while (0); BETWEEN the three updates (loop-optimised away before the
// scheduler ever sees it) and the delta read with the volatile cast dropped
// (*(s32*)(pShake - 0x12) instead of *(volatile s32*)), so volatility is not the tie.
// The four t[1]/t[2] blocks are now READ OFF cc1's own .s instead of guessed: the two t[0]
// blocks match because the preceding branch starts a new EBB there, so sched2 slots the
// delta load straight into the lw $4,%lo(g_FieldActors) load delay
// (lw $4,g_FieldActors / lw $3,-22($6) / addu / lw $2,32($4) / #nop / addu / sw = retail).
// In t[1]/t[2] the same update is a continuation of the block that ends with the previous
// sw, and 2.7.2's scheduler compares memory refs with no alias information
// (true_dependence takes no alias set), so the delta load cannot be scheduled above that
// store and stays after the field load, one slot too late:
// lw $4,g_FieldActors / #nop / addu / lw $2,36($4) / lw $3,-18($6) / #nop / addu / sw
// = 9 insns against retail's 8, i.e. exactly the 4 instructions / 12 bytes that separate
// 604 from 592. It is a scheduler tie, not a spelling: a separate delta local in RTL
// position (after the store, before the t[1] lui) measured 612/153 in ROUND 505 above,
// because sched2 keeps it there instead of sinking the two slots retail has it in.
// ROUND 632: item 2 (the frame) is CLOSED, and it was the dead-array lever. An unreferenced
// `u_long unusedFrame[4];` declared FIRST gets a stack slot at expand time and nothing else,
// so the frame goes 0x30 -> retail's 0x40 with all four saves on retail's offsets
// (0x30/0x34/0x38/0x3C): 73 -> 53 differing lines and 90.44 -> 90.51% at the same 604 bytes /
// 151 insns. Every epilogue line now matches. That lever also explains the old 'retail has 16
// bytes of locals this body does not need' reading: the original had a 16-byte addressable
// local (an array or aggregate) whose uses the optimiser deleted, not a different live set.
// What is left is unchanged and is NOT the frame: the four t[1]/t[2] delta blocks (+4 insns),
// the pShake materialisation sitting above the loop-entry branch instead of below it (moving
// `pShake = &g_FieldScreenShakeMode;` inside the loop body measured 616 bytes / 154 insns /
// 90.26 - loop.c does not hoist it back to retail's slot), and two register/delay-slot ties in
// the anim loop and the player block.
// PARKED 90.51% (604 bytes against retail's 592, 151 vs 148 insns).
// ROUND 660: re-unparked and re-measured 90.51% / 604 bytes / 151 insns, unchanged, so this
// park is still the best. Three more delta-block spellings measured dead on it, all of them
// trying to get the t[1]/t[2] delta load ABOVE the previous update's `sw` in RTL order (retail's
// pre-sched2 order must have it there, because sched2 will not cross the store): the three deltas
// loaded into three separate locals BEFORE the group (82.74% / 612 bytes / 153 insns), three
// separate locals interleaved one-per-update (83.05% / 612 / 153), and the update written
// `t[n] = *(volatile s32*)(pShake - K) + t[n]` so expand emits the delta load first (77.82% /
// 652 / 163 - gcc then also re-forms the actor pointer per block). All three float the loads to
// the top of the group and buy nothing, so the tie is real: with the delta load in source order
// after the field load, retail's exact 8-insn block is out of reach.
// ROUND 666: dropped the pointer local and wrote the deltas as `*(volatile s32*)((u8*)&g_FieldScreenShakeMode - K)`
// with `(g_FieldScreenShakeMode & 0x7F)` for the tests: 88.00% / 600 bytes / 150 insns. It proves the
// shape is forced: (a) gcc never CSEs `&sym - K` into one base, so each of the six delta loads carries
// its own lui/addiu (retail's shared `-0x16(a2)` needs the pointer local); (b) a NON-volatile mode read is
// hoisted out of the loop as `lbu`+`andi` into a callee-saved register, so the volatile anchor is
// mandatory too; (c) with the full two-insn address the volatile delta load DOES land in the
// `lw a0,%lo(g_FieldActors)` delay slot in all six blocks - reorg cannot move a volatile load into a
// slot, so retail's placement came from sched2 and the remaining tie is sched2's, not the spelling's.
// ROUND 674 (re-measured, unchanged): 90.51% / 604 bytes / 151 insns against retail 592 / 148; the whole deficit is four hazard nops.
// ROUND 674 NEW MEASUREMENT, closing the 'delta load first' family for good: the delta read hoisted into a
// shared s32 nDelta one statement before each update (both groups) measures 83.05 / 612 / 153 - the SAME
// number the note above records, and it shows WHY: the load lands early (retail's slot) but the allocator
// then hands the delta $a0 and the element $v1, so the block reads 'addu v1,a1,v1 / lw v0,F(a1+v1) /
// addu v0,v0,a0' against retail's element-in-$a0. So the two families are exclusive: retail's REGISTER
// assignment comes from the delta load being emitted AFTER the field load (this body), and retail's
// POSITION comes from it being emitted BEFORE the addu. Nothing in the source has both.
// The four bad blocks are all mid-block, and retail's six blocks are UNIFORM ([lw a0,%lo(g_FieldActors)]
// [lw v1,-K(a2)][addu a0,a1,a0][lw v0,F(a0)][nop][addu][sw]), i.e. in retail that order is EXPAND order,
// not sched2's: this body's t[0] blocks (which start a new EBB after beqz/bnez) come out in exactly that
// shape, so sched2 reproduces retail whenever the load is hoistable, and the four mid-block ones cannot be
// because the previous update's 'sw' pins them. reorg cannot fill a load delay slot with a volatile load,
// and a 2-insn address is required for it to be hoistable at all (round 666, 88.00 / 600 / 150).
// NOT RUN: the permuter. This unit still cannot be permuted (the file-scope
// 'extern s32 g_FieldNumActorsWords[] __asm__("g_FieldNumActors");' that func_800A3C8C needs makes the
// permuter's parser fail with 'conversion to non-scalar type requested' - permute.sh --minutes 0 reproduces
// it), so the 99%-and-better permuter rule cannot be exercised here at all. Presets: cdk 90.50 (best),
// 2.6.0 76.86, cdk -G0 75.60 - all below this body, so not a preset question either.
// ROUND 694 (re-measured after re-unparking, unchanged): 90.51% / 604 bytes / 151 insns, retail 592 / 148.
// The whole deficit is the four t[1]/t[2] delta blocks: one hazard nop each, the delta load landing three slots
// after the lw $a0,g_FieldActors it should fill the delay slot of. 2.7.2 sched2 will not hoist it above the
// previous block's sw (true_dependence takes no alias set), and expand emits the lhs address before an
// rhs operand, so the earlier-load family always also flips the element register out of $a0 (measured 82.74 /
// 83.05 / 612-616 bytes above). Tie is closed; do not re-open without a new idea about expand order.
// NEW FACT this round, names only (neither spelling can match, both were measured or are forced):
// - the s16 table retail derives as (g_FieldActorModelSlotCount - 0x80) IS the named global
//   g_FieldModelAnimationIds (0x800B21E4), and the shake deltas ARE g_FieldScreenShakeOffsetX/Y/Z
//   (0x800B21BC/C0/C4) = exactly -0x16/-0x12/-0xE from %lo(g_FieldScreenShakeMode). Retail materialises ONE
//   symbol address per pair and reaches count and table (or mode and deltas) through it, so writing the two
//   named globals separately emits a second lui/addiu and cannot match: the pointer-arithmetic forms in this
//   body are forced, not lazy, and are what the original compiled.
// - the anim preheader's remaining tie is only the blez delay slot (retail andi a0,s1,0xFFFF, ours
//   addiu s2,v0,-128) plus the player-block register names; both are reorg/allocator ties at equal insn count.
// ROUND 716 (re-measured after unparking): 90.51% / 604 bytes / 151 insns against retail 592 / 148,
// 53 differing lines - exactly the body the round-694 note left, so the tie below still stands.
// NEW MEASUREMENT - the load-bearing part of the parked body is the STATEMENT BOUNDARY, not the
// `do { X; } while (0)` wrapper: the same six updates written as plain statements with nothing between
// them measure 76.66% / 572 bytes / 143 insns, because gcc then CSEs the per-statement reload of
// g_FieldActors and retail's six `lw a0,0(a0)` disappear (retail reloads the base once per update: the
// store through the pointer may alias the pointer global itself). One empty `do { } while (0);` between
// every pair of updates restores 90.51 / 604 / 151 BYTE-IDENTICALLY, and a wrapper plus an empty barrier
// together are identical again, so one barrier per boundary is all the work and this body keeps the plain
// statements instead of the six wrappers (`[do X while 0]` is worth 0.00% here, the barrier is everything).
// The empty-barrier spelling was tried on purpose to let sched2 hoist the mid-block delta load into the
// `lw a0,0(a0)` delay slot (levers round 647 pinned this file's CLUT arms with exactly this idiom): it does
// not - the barrier restores only the reload/CSE boundary, and within the resulting region the delta load is
// still emitted after the field load, so the four t[1]/t[2] blocks keep their extra hazard nop (+4 insns,
// -1 for the preheader nop = the +3 deficit). Levers consulted: round 647/604 barrier idiom, round 677
// allocno live-length enumeration (two values only, not applicable), round 692 barrier-breaks-hoist (the
// opposite direction, not applicable). Presets unchanged from round 694 (cdk 90.50, 2.6.0 76.86, cdk -G0
// 75.60) and the permuter still cannot read this file (file-scope `__asm__` label alias in func_800A3C8C).
// ROUND 736: re-unparked and re-measured 90.51% / 604 bytes / 151 insns (retail 592 / 148), unchanged.
// ONE NEW measurement, the last shape rounds 505/660/716 had not covered: the round-665 volatile-load lever
// (read the delta as the LAST statement of the previous region, arithmetic inside the following barrier:
// `t[n] += *(volatile s32*)(pShake - K); nDelta = *(volatile s32*)(pShake - K2); do { } while (0);
//  t[n+1] += nDelta; ...`) is WORSE - 85.75% / 604 bytes / 151 insns, 101 differing lines. With the read
// in the earlier region sched2 keeps it there (it cannot be pulled back across the region edge), so the four
// mid-block blocks put the delta load one slot EARLY instead of one late, and the two t[0] blocks lose their
// verbatim shape. So the barrier does not make t[1]/t[2] a new scheduling region (round 716's finding) and
// moving the read does not either: the residual needs the delta load BETWEEN `lw a0,%lo(g_FieldActors)` and
// the `addu`, which is expand order, not scheduling. Tie stays closed.
// ROUND 774 (re-park, re-measured): 90.51% / 604 bytes / 151 insns, retail 592 / 148 - unchanged from 716.
// TWO NEW MEASUREMENTS, both on the barrier body, both recorded so the next lane does not repeat them:
// (1) the six delta loads are NOT pinned by their volatile qualifier: rewriting them as plain
//     '*(s32*)(pShake - K)' through the volatile u_char* pointer compiles BYTE-IDENTICALLY (90.51 / 604 / 151),
//     so 'reorg will not fill a load-delay slot with a volatile load' is not the cause.
// (2) the empty 'do { } while (0)' barrier is load-bearing for INSTRUCTION COUNT, not just for CSE: all six
//     barriers removed is 83.30% / 588 bytes / 147 insns, and removing only the two after t[1] is
//     85.77% / 580 / 145 - i.e. the barriers are worth six instructions of redundant volatile-global reloads.
//     Moving each barrier from after its statement to before it measures 90.51 / 604 / 151 again, so only the
//     NUMBER of boundaries matters, not their side. (The round-716 note's 'plain statements 76.66 / 572 / 143'
//     reading is stale: g_FieldActors is 'FieldActor* volatile' in include/field/actor.h, so the per-statement
//     reload is the volatile qualifier's, and the barriers' job is a different one.)
// New raw-asm fact: cc1's own .s marks the 'lw $4,g_FieldActors' with '#.set volatile', and every one of the
// six retail blocks puts the delta load in the load-delay placeholder directly after that volatile load, while
// our cc1 emits the delta load after the field load in the four mid-block cases only (block 1 of each body is
// already right) - so it is cc1's order in those four, not gas reorg, that has to change, and no spelling or
// barrier placement measured here does. Cause stands as expand/scheduling region order. Tie stays closed.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/scripts/virtual_machine", func_800A24C4);
#else
void func_800A24C4(void) {
    u_long unusedFrame[4];
    int i;
    ActorData* pActorData;
    s32* pCount;
    s16* pAnimTable;
    volatile u_char* pShake;

    if (!g_GamePartySkinsInitialized) {
        return;
    }

    FieldScriptRunFirstActorRoutine(2);
    func_800AD898();

    pCount = g_FieldActorModelSlotCount;
    pAnimTable = (s16*)pCount - 0x40;
    for (i = 0; i < ((s32*)((u8*)pAnimTable + 0x80))[0]; i++) {
        LibGearSetModelAnimation(i, 0, pAnimTable[i]);
    }

    pActorData = g_FieldActors[g_PlayerActorIndex].pActorData;
    if (pActorData->canInteract != 0xFF) {
        pActorData->position.vy -= 8;
    }

    // The shake deltas sit at -0x16..-0xE from the mode byte
    pShake = &g_FieldScreenShakeMode;
    for (i = 0; i < g_FieldNumActors; i++) {
        if (i < g_FieldActiveActorCount) {
            if (g_FieldActors[i].pActorData->flags12C_0) {
                continue;
            }
        } else {
            if ((pShake[0] & 0x7F) == 0) {
                g_FieldActors[i].transformMatrix.t[0] += *(s32*)(pShake - 0x16);
                do { } while (0);
                g_FieldActors[i].transformMatrix.t[1] += *(s32*)(pShake - 0x12);
                do { } while (0);
                g_FieldActors[i].transformMatrix.t[2] += *(s32*)(pShake - 0xE);
            }
        }

        if ((pShake[0] & 0x7F) == 1) {
            g_FieldActors[i].transformMatrix.t[0] += *(s32*)(pShake - 0x16);
            do { } while (0);
            g_FieldActors[i].transformMatrix.t[1] += *(s32*)(pShake - 0x12);
            do { } while (0);
            g_FieldActors[i].transformMatrix.t[2] += *(s32*)(pShake - 0xE);
        }
    }
}
#endif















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

// Builds every actor's sprite from the source its script data selected, swaps the party's
// riders onto their gear's sprites, then runs each actor's script VM.
// PARKED at 90.87% (1744 bytes / 436 insns against retail's 1772 / 443, 179 differing lines).
// THE STRUCTURE (round 499): retail calls func_80076AC0 inside BOTH arms of the spriteSource test,
// with a different 3rd argument, and the CLUT switch lives in the `spriteSource & 0x80` arm ONLY -
// the party-buffer arm ends with `j .L800A2BAC` (the loop tail) at 0x29B4, skipping the switch.
// PARTY LOOP (residual 3, closed round 555): retail reads the volatile base FIVE times for the arm's
// SEVEN statements - one read (0x2C28) serves the two scaled addresses of the swap's first three
// statements, then the statement after the first store re-reads it (0x2C74/0x2CA0/0x2CE0/0x2D20). A
// local `FieldActor* pActors = g_FieldActors;` inside the gearRide arm reproduces that read, and the
// swap's statements must be ordered SLOT FIRST (`pSwap = pActors[slots[i]].pSpriteData;`,
// `pSpriteData = pActors[indices[i]].pSpriteData;`, then the store back to the slot): retail scales the
// SLOT index in the beqz delay slot and keeps that sum in $v1. 88.52 -> 90.87%, 214 -> 179 lines.
// CLUT ARMS (residuals 1/5, closed round 555): every element base must be the OFFSET-FIRST CAST SUM
// `(FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors)`; the typed `&g_FieldActors[i]` emits
// base-first `addu a2,v0,s0` where retail has index-first `addu a0,s0,v0` (see
// c-cast-sum-with-the-offset-term-first-flips-a-global-pointer-base).
// WHAT IS LEFT, register hand-out only: (1) the cast sum's destination is $a2 while retail destroys the
// base in place ($v0, so `lw v1,4(v0)` / `lw v0,76(v0)` follow it) - the nine switch statements; the
// embedded-assignment temp was measured BYTE-IDENTICAL, so this is not an address-expression question.
// (2) the else branch's first loop preheader: retail emits `blez count` BEFORE `lui/addiu s2`; this
// body's `ppFieldActors = ...` sits before the `for`, so the materialisation comes first. (3) the body
// is 7 instructions short of retail (436 vs 443), i.e. the missing hazard nops follow from (1).
// KEPT: the else branch (both VM loops and the FieldScriptVMRun fallback) - retail's $s2 there is
// `ppFieldActors = (FieldActor**)&g_FieldActors;` (one `lw v0,0(s2)` per use, the misc.c idiom).
// ActorData::flags130 / flags134 are UNSIGNED in retail, so every shift needs its (u_int) cast; the
// first VM loop's bytecode offset is a u16 local, the second stores the callee's return value directly.
// Tried and reverted: cdk preset 83.51, gcc-2.6.0 will not compile the unit, a separate pCurActor
// variable for the arms, six declaration orders, a local `j`, the embedded-assignment temp in the
// six CLUT statements (byte-identical), a non-volatile g_FieldActors (402 insns, hoists the base).
// Round 558 screen (90.87 body): cdk 86.82, gcc-2.6.0 86.83 (it DOES compile now - the older '2.6.0 will not compile the unit' line above is stale), cdk -G0 72.93 - no preset switch reaches retail.
// Round 630 re-measure: still 90.87 / 1744 bytes. Assigning `ppFieldActors = (FieldActor**)&g_FieldActors;`
// inside EVERY `for` (instead of once before the first) is WORSE: 90.30, 201 differing lines - gcc hoists
// it to one preheader anyway, so residual (2) is not the assignment's position. New evidence for loop 3:
// retail loads the blob as `lw a2,12(s2)` off the `&g_FieldActors` base (0x800AFB10 + 0xC = 0x800AFB1C,
// g_FieldSpriteData: the two globals share a %hi page), so retail's base register is live across the
// whole else branch and reused for both. Ours re-forms `lui %hi(g_FieldSpriteData)` - the residual is
// that base's liveness, not the address expression; nothing in C reaches it.
// Builds every actor's sprite from the source its script data selected, swaps the party's
// riders onto their gear's sprites, then runs each actor's script VM.
// PARKED at 94.93% (1760 bytes / 440 insns against retail's 1772 / 443, 177 differing lines).
// ROUND 648 re-measured the park: 94.93 / 1760 / 440 / 177, unchanged, so the note below is honest.
// What round 648 ADDED, so the next agent does not redo it:
//  - tools/scripts/probe_clut.c (cc1_probe.sh) compiles ONE CLUT statement on its own, and the
//    spelling this body uses already emits retail's exact shape there (`addu` in place, `lw v1,0x4C`,
//    `lw a0,4`, `sh v0,4(v1)`). So the arm statements are NOT mis-spelled; the arm sum only loses the
//    in-place tie under the whole function's register pressure. Not a spelling problem, so a census
//    of spellings cannot fix it.
//  - Splitting the shared pointer into one variable per case arm (pClutActor1 / pClutActor2) is
//    BYTE-IDENTICAL (94.93, 177 lines): gcc already treats each arm's pointer as a block-local qty,
//    so the SHARED-PSEUDO lever does not apply here.
//  - The else branch written as `pFieldActor = &g_FieldActors[i]` (no ppFieldActors local) is WORSE:
//    94.65% / 199 differing lines, and it does NOT move the `lui s2/addiu s2` pair after the `blez`,
//    so residual (4) is not the assignment's spelling either.
//  - Retail's dispatch pointer is `$a0` where ours is `$v1` - a qty live across the switch, i.e. a
//    global.c assignment, not a local tie; retail's five arm sums are `$v0` in place.
//  - The three missing instructions are: (a) retail's `move a0,s1` sits right after the `lw v0,76(v0)`
//    of the first arm (ours emits it after `srl a3,a3,0x1c`), (b) the `nop` in the else branch's
//    preheader, (c) retail's second `lui/addiu` of `&g_FieldActors` for the else-branch loops.
// ROUND 640 WIN - BLOCK BOUNDARIES: an empty do-while(0) placed BETWEEN the CLUT arms' five
// statements stopped gcc pipelining each statement one step into the next (the 90.87% body had the
// sum's operand order right, but every statement's volatile base reload was hoisted into the middle
// of the previous statement's use block). 90.87 -> 94.93, 1744 -> 1760 bytes, 179 -> 177 differing
// lines, and the first loop's `addu v0,s0,v0` / `lw v1,76(v0)` now match as well. A barrier after the
// func_80076AC0 call in the sprite arm is a no-op (measured byte-identical), so only the five arm
// statements need one. These barriers are scaffolding: re-test without them once the ties below close.
// THE STRUCTURE (round 499, still true): retail calls func_80076AC0 inside BOTH arms of the
// spriteSource test, with a different 3rd argument, and the CLUT switch lives in the
// `spriteSource & 0x80` arm ONLY - the party-buffer arm ends with `j .L800A2BAC`, the loop tail.
// PARTY LOOP (closed round 555): a local `FieldActor* pActors = g_FieldActors;` inside the gearRide
// arm reproduces retail's five reads of the volatile base, and the swap's statements must be ordered
// SLOT FIRST. Byte-identical now, do not touch.
// CLUT ARMS: every element base must be the OFFSET-FIRST CAST SUM
// `(FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors)`; the typed `&g_FieldActors[i]` emits
// base-first `addu` where retail has index-first.
// WHAT IS LEFT - three instructions, allocator ties only, each measured against this body:
// (1) the CLUT arms' sum lands in $v1 where retail puts it IN PLACE in $v0 (`addu v0,s0,v0`, then
//     `lw v1,76(v0)` / `lw a0,4(v0)`); ours keeps the base in $v0 and destroys it with the first load.
//     In-place `addu v0,v0,s0` IS reachable from C - the else branch's first loop now gets it - so this
//     is a per-pseudo local-alloc tie, not a wall, but no spelling tried moves it.
// (2) the dispatch block swaps two registers: ours sums into $v1 and masks into $a0, retail the reverse.
// (3) the else branch's three loops sum into $v1/$a2 where retail keeps it in $v0 in place
//     (`addu v0,v0,s0`); `*ppFieldActors + i` and `&(*ppFieldActors)[i]` are BYTE-IDENTICAL here.
// (4) retail's preheader (`lui/addiu $s2`, the address of g_FieldActors) sits AFTER the `blez count`
//     exit test in both else-branch loops; ours hoists it before the test. Round 630 tried the
//     assignment inside every for: 90.30, gcc hoists it to one preheader anyway.
// (5) the last loop's sprite blob: retail loads it as `lw a2,12(s2)` off the `&g_FieldActors` base
//     (0x800AFB1C is g_FieldSpriteData; the two globals sit 12 bytes apart in one %hi page) with NO
//     relocation, so retail's object proves cc1 folded two SYMBOLS - not reachable from C with two
//     extern declarations, and this unit's data belongs to splat, so leave it.
// Presets on this body: cdk 86.82, gcc-2.6.0 86.83, cdk -G0 72.93 (round 558) - no switch reaches retail.
// ROUND 655, the else branch's single preheader: retail re-forms `&g_FieldActors` before EACH of the two
// loops (two lui/addiu pairs, 443 insns); this body's `ppFieldActors` local keeps one $s2 live across both
// (440). Deleting the local and spelling the three uses `&g_FieldActors[i]` (legal - the header has
// `FieldActor* volatile`) and the cast form `&(*(FieldActor**)&g_FieldActors)[i]` BOTH still emit ONE
// lui/addiu and score 94.65% / 1760 / 440 with 199 differing lines: loop.c does not re-hoist the address
// per loop either way, so the missing 2 instructions are not source-reachable from this spelling, and the
// shared local is the better body.
// Tried and reverted: a separate pCurActor variable, six declaration orders, a local `j`, an
// embedded-assignment temp in the six CLUT statements (byte-identical), a non-volatile g_FieldActors
// (402 insns, hoists the base), cdk / gcc-2.6.0 / -G0 presets.
// Best body: 94.93% / 1760 bytes / 440 insns (retail 1772 / 443), 177 differing lines. Everything left is
// register choice and instruction placement; see the notes above for what round 648 ruled out.
// ROUND 664 re-measured this park: 94.93% / 1760 bytes / 440 insns / 177 differing lines, unchanged and honest.
// ROUND 664 - the residual set, re-derived by an LCS alignment of the two bodies instead of the paired diff:
// every differing line is one of two shapes. (i) A symmetric two-quantity register swap: retail keeps the
// summed actor pointer in $v0 IN PLACE (`lw v0,0(s2)` / `addu v0,v0,s0` / `lw v1,76(v0)` / store v0 = the
// field actor, store v1 = its ActorData) where this body gets $v1 for the sum and $v0 for the ActorData, in
// all five sites (both halves of VM loop 1, VM loop 3, the CLUT dispatch). (ii) In the sprite arm retail's
// `move a0,s1` sits one instruction earlier, right after `lw v0,76(v0)`.
// WHAT THE COUNTS ARE: 443 against 440. The three instructions this body does not emit are the second
// `lui/addiu` pair of `&g_FieldActors` in VM loop 3's preheader (one base is CSE'd across both loops here),
// the reorg `nop` at .L800A2EDC that the earlier `blez` branches to, and - in the other direction - retail
// spends ONE instruction where this body spends two for the sprite blob.
// WHY THAT BLOB LOAD CANNOT BE WRITTEN AS C HERE (new, round 664): retail loads it as `lw a2,12(s2)` off
// s2 = `&g_FieldActors`, i.e. g_FieldSpriteData is reached as a DISPLACEMENT from the g_FieldActors base.
// The whole block is contiguous - 0x800AFB0C g_FieldNumActors, +0x4 g_FieldActors, +0x8 g_FieldModelFile,
// +0xC g_FieldWalkmesh, +0x10 g_FieldSpriteData - so retail's source reached `spriteData` as a member of ONE
// base object. cc1 cannot fold two distinct extern SYMBOL_REFs that way, and include/field/actor.h owns
// those externs (shared header, and this unit's data belongs to splat), so the last instruction needs a
// field-state struct declared repo-wide - escalated in the round report, not attempted here.
// Tried and reverted this round: a named local for the ActorData in VM loop 3
// (`pActor = pFieldActor->pActorData;` before the two stores) is WORSE - 94.38% / 195 differing lines.
// (Retail's per-loop `lui/addiu` also rules out every 'hoist the base out' spelling: that pair is NOT in
// retail once, it is in retail twice.)
// ROUND 687 - 94.93 -> 95.34% (1760 -> 1756 bytes, 440 -> 439 insns, 177 -> 150 differing
// lines), and the whole VM-loop register swap closed. TWO edits, both from levers already in the book:
// (1) lever b-base-plus-index-written-in-place-gets-both-the-order-and-v0 (round 540): the sum must be
//     STORED INTO THE GLOBAL and the global re-read, so the sum has no pointer local to be copied out
//     of and it takes the base's own register: `g_FieldScriptVMCurFieldActor = (FieldActor*)((u8*)
//     pActorTable->actors + i * sizeof(FieldActor)); g_FieldCurActorIndex = i;
//     g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;` gives retail's
//     `lw v0,0(s2) / addu v0,v0,s0 / lw v1,76(v0)` at all three VM loop sites. The integer cast sum
//     `(FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors)` is WRONG once the ppFieldActors
//     local is gone: it emits index-first `addu v0,s0,v0` there (94.75%, 181 lines). Retail's operand
//     order in the VM loops is base-first, unlike the CLUT arms below.
// (2) the field-state struct view: ppFieldActors -> `FieldActorTable* pActorTable` over
//     `extern FieldActorTable g_FieldActorTable __asm__("g_FieldActors");` (members actors/modelFile/
//     walkmesh/spriteData at 0/4/8/0xC). With the bases reached as a DISPLACEMENT off that one typed
//     pointer, the sprite blob comes out `lui s2 / lw a2,12(s2)` (retail) instead of re-forming
//     `%hi/%lo(g_FieldSpriteData)` - the item this park called "not reachable from C with two extern
//     declarations". Spelling it as a bare `g_FieldActorTable.spriteData` (no pointer local) is
//     NEUTRAL: 95.10 / 1760 / 153, cc1 forms `lui t0 / lw t0,12(t0)` off g_FieldActors without merging
//     it into $s2, so the sharing needs the typed POINTER LOCAL.
// THE RESIDUAL NOW: (a) the six CLUT-arm sites, unchanged - retail `addu v0,s0,v0` / `lw v1,76(v0)` /
// `lw a0,4(v0)`, ours `addu v1,s0,v0` / `lw v0,76(v1)` / `lw v1,4(v1)`; lever (1) does not transfer
// because those arms store through the sprite blob and never write the actor pointer to a global, so
// there is no destination pseudo to fold the sum into. (b) loop 3's second `lui s2 / addiu s2` (2
// insns) - one typed pointer local cannot be re-formed per loop. (c) the reorg `nop` at .L800A2EDC.
// So the 4 missing instructions are (b) x2 + (c) + 1 more, all placement/CSE, not spelling.
// PARKED 95.34% (1756 bytes / 439 insns, retail 1772 / 443; 150 differing lines). Six CLUT-arm `addu` destinations + loop 3's missing `lui/addiu` preheader + a reorg nop. See ROUND 687 above.
// ROUND 695 re-measured this park unchanged: 95.34% / 1756 bytes / 439 insns / 150 differing lines (retail 1772 / 443), so the round-687 number is honest.
// PERMUTER IS UNAVAILABLE ON THIS BODY: tools/scripts/permute.sh ... --minutes 3 prints 'Unable to compile
// permuter/func_800A28D4/base.c' with seven 'conversion to non-scalar type requested' errors - the permuter's C
// parser chokes on this unit's spellings (the FieldActorTable pointer view and the struct-typed cast sums), so
// this 95% body cannot be searched by the permuter; do not re-run it.
// twin_for.py reports NO TWIN for this function. The residual is the same six CLUT-arm 'addu' destinations,
// loop 3's missing lui/addiu preheader and the reorg nop that rounds 640-687 measured; nothing in this lane moved
// them, so treat the body as closed rather than one edit short.
// ROUND 748 - CLOSED THE ONE SPELLING THE NOTES HAD NOT TRIED, un-parked and re-measured at 95.34 / 1756 / 439 /
// 150 (honest, same as rounds 687/695). The lever reading was b-in-place-addu-flips-but-loads-base-early: the six
// CLUT-arm statements want BOTH retail's in-place destination (`addu v0,s0,v0`) AND its index-first operand order,
// and the two are mutually exclusive in this cc1. Measured both ways on the arm statements only (the dispatch and
// the loops left alone):
//  - two statements `pFieldActor = (FieldActor*)(u32)g_FieldActors; pFieldActor = (FieldActor*)(i *
//    sizeof(FieldActor) + (u32)pFieldActor);` DOES buy the in-place tie (`addu v1,v1,s0` - dest on the base) but
//    flips the operands to base-first: 95.00% / 1756 bytes / 439 insns / 174 differing lines.
//  - the `pFieldActor = (FieldActor*)(u32)g_FieldActors; pFieldActor += i;` form is BYTE-IDENTICAL to it (95.00 /
//    174 lines), so cc1 canonicalises the `+=` back into the cast sum; the one-statement cast sum above is the only
//    spelling that keeps index-first, and it is the one that keeps a fresh $v1 destination.
// So the arm residual is a choice between the right destination and the right operand order, not a spelling hunt;
// the 4-instruction shortfall (2 preheader + reorg nop + 1) is untouched by it. Nothing else in this lane moved the
// body, which is the 11th round to measure it unchanged: leave it parked.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/scripts/virtual_machine", func_800A28D4);
#else
void func_800A28D4(void) {
    ActorData* pActor;
    FieldSpriteDataBlob* pSpriteDataBlob;
    FieldActor* pFieldActor;
    FieldActorTable* pActorTable;
    void* pAnimFile;
    void* pSwap;
    void* pSpriteData;
    u16 offset;
    int i;

    if (g_GamePartySkinsInitialized) {
        FieldRestoreStateFromSaveBlock();

        for (i = 0; i < g_FieldActiveActorCount; i++) {
            pActor = g_FieldActors[i].pActorData;
            if (!(pActor->spriteSource & 0x80)) {
                func_80076AC0(i, pActor->spriteId, g_PartyDataBuffers[pActor->spriteSource],
                              (u_int)pActor->flags130 >> 28, pActor->flags134 & 0xF,
                              g_FieldActors[i].pActorData->spriteSource,
                              (u_int)g_FieldActors[i].pActorData->flags134 >> 4 & 1);
            } else {
                pSpriteDataBlob = g_FieldSpriteData;
                func_80076AC0(i, pActor->spriteId,
                              (void*)(pSpriteDataBlob->offsets[pActor->spriteSource & 0x7F] + (s32)pSpriteDataBlob),
                              (u_int)pActor->flags130 >> 28, pActor->flags134 & 0xF,
                              g_FieldActors[i].pActorData->spriteSource,
                              (u_int)g_FieldActors[i].pActorData->flags134 >> 4 & 1);

            pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
            switch (pFieldActor->pActorData->flags12C_0x10) {
            case 1:
                SpriteAllocClutRect(pFieldActor->pSpriteData, 2, 0);
                pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
                ((u_short*)((SpriteDataI3*)((SpriteData*)pFieldActor->pSpriteData)->field_0x7C)->field_0x18)[2] =
                    pFieldActor->pActorData->flags12C_0x12;
                do {
                } while (0);
                pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
                ((u_short*)((SpriteDataI3*)((SpriteData*)pFieldActor->pSpriteData)->field_0x7C)->field_0x18)[3] =
                    pFieldActor->pActorData->flags130 & 0x1FF;
                break;
            case 2:
                SpriteAllocClutRect(pFieldActor->pSpriteData, 3, 0);
                pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
                ((u_short*)((SpriteDataI3*)((SpriteData*)pFieldActor->pSpriteData)->field_0x7C)->field_0x18)[2] =
                    pFieldActor->pActorData->flags12C_0x12;
                do {
                } while (0);
                pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
                ((u_short*)((SpriteDataI3*)((SpriteData*)pFieldActor->pSpriteData)->field_0x7C)->field_0x18)[3] =
                    pFieldActor->pActorData->flags130 & 0x1FF;
                do {
                } while (0);
                pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
                ((u_short*)((SpriteDataI3*)((SpriteData*)pFieldActor->pSpriteData)->field_0x7C)->field_0x18)[4] =
                    (u_int)pFieldActor->pActorData->flags130 >> 9 & 0x3FF;
                do {
                } while (0);
                pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
                ((u_short*)((SpriteDataI3*)((SpriteData*)pFieldActor->pSpriteData)->field_0x7C)->field_0x18)[5] =
                    (u_int)pFieldActor->pActorData->flags130 >> 19 & 0x1FF;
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
                        FieldActor* pActors = g_FieldActors;
                        pSwap = pActors[g_FieldPartyActorSlots[i]].pSpriteData;
                        pSpriteData = pActors[g_FieldPartyActorIndices[i]].pSpriteData;
                        pActors[g_FieldPartyActorSlots[i]].pSpriteData = pSpriteData;
                        g_FieldActors[g_FieldPartyActorIndices[i]].pSpriteData = pSwap;

                        g_FieldActors[g_FieldPartyActorIndices[i]].pActorData->scriptFlags.flags |= 0x200;
                        g_FieldActors[g_FieldPartyActorIndices[i]].pActorData->scriptFlags.flags &= ~0x500;
                        g_FieldActors[g_FieldPartyActorIndices[i]].status |= ACTOR_STATUS_INVISIBLE;
                    } else {
                        g_FieldActors[g_FieldPartyActorIndices[i]].pActorData->scriptFlags.flags |= 0x400;
                        g_FieldActors[g_FieldPartyActorIndices[i]].pActorData->scriptFlags.flags &= ~0x300;
                    }
                }
            }
        }
    } else {
        FieldScriptMemoryWriteU16(0x10, 0x0);
        FieldScriptWritePartyMemberIDs();
        pActorTable = &g_FieldActorTable;

        for (i = 0; i < g_FieldActiveActorCount; i++) {
            g_FieldScriptVMCurFieldActor = (FieldActor*)((u8*)pActorTable->actors + i * sizeof(FieldActor));
            g_FieldCurActorIndex = i;
            g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
            offset = FieldScriptGetBytecodeOffset(i, 2);
            g_FieldScriptVMCurActor->scriptInstructionPointer = offset;
            if (SCRIPT_READ_U8(offset) == 0) {
                g_FieldScriptVMCurActor->flags |= 0x4000000;
            }

            g_FieldScriptVMCurFieldActor = (FieldActor*)((u8*)pActorTable->actors + i * sizeof(FieldActor));
            g_FieldCurActorIndex = i;
            g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
            g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptGetBytecodeOffset(i, 0);
        }

        for (i = 0; i < g_FieldActiveActorCount; i++) {
            g_FieldScriptVMCurFieldActor = (FieldActor*)((u8*)pActorTable->actors + i * sizeof(FieldActor));
            g_FieldCurActorIndex = i;
            g_FieldScriptSpritesBuilt = 0;
            g_FieldScriptVMScriptEndFlag = 0;
            g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
            FieldScriptVMRun(0xFFFF);

            // The script chose no sprite of its own, so the actor takes the blob's first one.
            if (g_FieldScriptSpritesBuilt == 0) {
                pSpriteDataBlob = pActorTable->spriteData;
                func_80076AC0(i, 0, (void*)(pSpriteDataBlob->offsets[0] + (s32)pSpriteDataBlob), 0, 0, 0x80, 0);
                g_FieldScriptVMCurActor->flags |= 0x800;
            }
        }
    }
}
#endif
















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



// Pulls the field state func_800A3F4C pushed into the save block back out.
// PARKED 97.01% (700 bytes, 175 insns against retail's 176 / 704 bytes).
// The head's STATEMENT ORDER is what the store elimination needs:
//     g_WorldMapSaveCursor = pSrc;
//     g_FieldNumActors     = pSrc[0];   /* or *pNumActors, same code */
//     g_WorldMapSaveCursor = pSrc + 0x3C;
//     memcpy((u8*)&g_FieldNumActors - 0xB8, pSrc + 0x3C, 0x74);
//     g_WorldMapSaveCursor += 0x920;    /* AFTER the memcpy, BEFORE the gear loop */
// The g_FieldNumActors store between the two cursor stores is an alias barrier, so
// both cursor stores survive (the old head, where the second store directly followed
// the first, lost the first one: 91.47%, 688 bytes). The 0x920 cursor update must come
// after the inlined memcpy for the same reason - its stores kill the known cursor
// value, so retail's load+addiu+store reappears instead of a fold into pSrc+0x95C -
// and it must come BEFORE the 3-entry gear loop, which is where retail emits it.
// 86.75 -> 88.71 -> 91.47 -> 97.01.
// Load-bearing spellings measured earlier:
//  - the actor loop must go through an element-pointer local that is re-assigned at the
//    top of each of its three blocks: retail re-reads the volatile g_FieldActors once per
//    block and reuses that one element pointer for every field in the block. Spelling
//    g_FieldActors[i].pSpriteData in the SpriteRestoreAnimState call instead costs 4 insns.
//  - the 0x12C flag is bit 12, i.e. the bitfield flags12C_0xD (retail's andi 0x1000): it
//    gates the same 0x10-byte pScriptArgs chunk that func_800A3F4C writes.
//  - `g_WorldMapSaveCursor += 0x920;` must sit after a memory store (here *pNumActors).
//    Placed directly after the `= pSrc + 0x3C;` store, gcc folds the two into one store
//    of pSrc+0x95C and the second store and its reload both disappear.
// What is left (all three are the same shape in the memcpy expansion):
//  1. retail emits `addiu t0,a1,172` (the block-move end pointer) once per alignment
//     path, 176 insns total; this body emits it once, shared, in the beqz delay slot,
//     hence 175 insns / 700 bytes. THE BODY IS ONE INSTRUCTION SHORT AND CANNOT LINK.
//     Tried without change: nothing in C reaches it; the size, the source expression
//     and the register holding the base are identical on both sides.
//  2. retail materialises &g_FieldNumActors into $a0, stores through it (sw v1,0(a0))
//     and derives the copy destination with addiu a3,a0,-0xB8. gcc 2.7.2 folds both
//     uses into a %lo addend (lui a3,%hi; addiu a3,-184) plus the assembler's $at store
//     - 2 insns for the store where retail spends 1 (its store lands in the beqz delay
//     slot, which is where this body's shared addiu t0 goes). Tried without change: the
//     pNumActors pointer local, the inline (u8*)&g_FieldNumActors - 0xB8 form, and the
//     store placed before/after/between the cursor stores.
//  3. allocator only, same instruction count: block 1 keeps the element pointer in $v0
//     and the cursor in $a1 where this compile uses $a1/$a2, and block 2's pActorData
//     lands in $a1 here against $a0 there - a one-register shift.
// Presets measured on this body: gcc-2.6.0 94.70, gcc-2.7.2-cdk 85.70, cdk -G0 73.59
// (measured on the 91.47 body), -G0 compile-fails, -O3 compile-fails.
// ROUND 505: re-measured 97.01% / 700 bytes / 175 insns, unchanged. NEW measurement: a struct-typed alias for the count word (typedef struct { int numActors; } FieldSaveHead; extern FieldSaveHead g_FieldSaveHead __asm__("g_FieldNumActors"); pNumActors->numActors = pSrc[0];) ALSO folds - same 700 bytes, same 175 insns - so the lever that materialises a struct base does not reach "&<scalar global> - 0xB8". The one-instruction deficit is the memcpy loop-end pointer: retail fill its beqz delay slot with the single-instruction store "sw v1,0(a0)", so retail must compute "addiu t0,a1,0xAC" on both paths; this body stores through "lui $at"/"sw" (2 insns), the slot takes the shared addiu, and the aligned path reuses it. Only a register-held count address reaches 176.
// PARKED 99.55% at retail's EXACT 704 bytes / 176 insns (was 97.01 / 700 / 175). The last
// instruction was bought by declaring the count word through an ARRAY-typed alias so cc1
// materialises its address instead of folding it into a %lo addend:
//     extern s32 g_FieldNumActorsWords[] __asm__("g_FieldNumActors");  // actor.h declares it as a scalar
//     pNumActors = g_FieldNumActorsWords;                               // not &g_FieldNumActors (that folds)
// That reproduces retail's whole memcpy preheader verbatim - la a0,g_FieldNumActors /
// addiu a3,a0,-184 / sw v1,0(a0) in the beqz delay slot / addiu t0,a1,172 on BOTH
// alignment paths (the missing one was the 175 vs 176).
// Two more load-bearing spellings on the actor loop (97.01 -> 99.55):
//  - block 1's element access must be the INLINE cast expression
//    (pActorData = ((FieldActor*)(i * sizeof(FieldActor) + (s32)g_FieldActors))->pActorData;),
//    no element-pointer local: that hands the element temp $v0 and the cursor $a1, which is
//    retail's block 1 exactly.
//  - blocks 2 and 3 need SEPARATE element-pointer locals (pFieldActor / pSavedActor); one
//    shared variable is one pseudo with ONE register, and retail keeps block 2's element in
//    $a0 and block 3's in $a1.
// LEFT: register names only, in blocks 2 and 3 (26 differing lines, 704 bytes / 176 insns
// on both sides, so the residual costs no byte and cannot link):
//  - block 2: retail addu a0,s1,v0 / lw a1,76(a0) (element $a0, pActorData $a1); this body
//    addu a1,s1,v0 / lw a0,76(a1). Retail's stream ties the pair: the element has 3
//    defs/uses (addu dest + the two `lw 76(...)` loads) and pActorData 3 (the load dest +
//    `lw 4(...)` + `lw 0(...)`), so local_alloc breaks an even tie by qty order and no
//    spelling moves either count without changing the emitted instructions.
//  - block 3: retail keeps element $a1, pActorData $v0 (tied to the g_FieldActors load base
//    that dies in the addu) and cursor $a0, i.e. four registers; this body spends five
//    (element $a2, pActorData $a0, cursor $a1).
// Tried with no change: pFieldActor declared before pActorData, the two-statement form
// (pActorData = pFieldActor->pActorData) instead of inline member chains in block 2, one
// shared element local for blocks 2+3 (99.43, element -> $a2), block 2 spelled with the
// inline member chain in both tests (no pActorData local - byte-identical, same 26 lines),
// and an empty one-iteration `do { } while (0);` between the pActorData assignment and
// block 2's `if` (byte-identical). A `-dl`/`-dg` dump of this body was taken with
// tools/gcc-2.7.2-psx/cc1 on build/src/field/scripts/virtual_machine.c.i and adds nothing:
// the pair is not a quotient gap. The permuter CANNOT run on this body: its parser rejects
// the __asm__ label declaration ("conversion to non-scalar type requested", base.c does not
// compile; `permute.sh ... --minutes 0` reproduces it).
// Round 558 screen (99.55 body): cdk 94.08, gcc-2.6.0 97.24, cdk -G0 77.91 - the blocks 2/3 register residual is preset-independent. The g_FieldNumActorsWords alias now sits at file scope above this note: park.py's un-park drops a declaration written inside the block.
// ROUND 559 PARK 99.60% at retail's exact 704 bytes / 176 insns (was 99.55, 26 differing lines -> 24): block 3's first test must read the flag through the ELEMENT (pSavedActor->pActorData->flags134), not through the shared pActorData local - that hands pActorData block 3's $v0 (the base-load register, retail's) and frees $a1/$a0. LEFT, two register swaps and nothing else: block 2 wants element $a0 / pActorData $a1 (this body has element $a1 / pActorData $a0, both pseudos 3 refs, pActorData's live range shorter, so it wins $a0 by quotient), block 3 wants element $a1 / cursor $a0 (this body element $a0 / cursor $a1). Round 559 measured with no change on the 99.60 body: pAnimActor as a SEPARATE variable for block 2's pActorData (identical 24 lines - CSE/copy-prop merges it), an empty do { } while (0); after block 3's last if (optimised away, identical), and the permuter again (permute.sh --minutes 0: 'conversion to non-scalar type requested' on the preprocessed unit, so this unit still cannot be permuted).
extern s32 g_FieldNumActorsWords[] __asm__("g_FieldNumActors");
// ROUND 574 PARK 99.60% at retail's exact 704 bytes / 176 insns, 24 differing lines = the same two caller-saved swaps round 559 named (block 2 wants element $a0 / pActorData $a1, this body has element $a1 / pActorData $a0; block 3 wants element $a1 / cursor $a0, this body has element $a0 / cursor $a1). Re-measured this round, three new facts:
//  (1) the alias is required and the round-559 aside 'not &g_FieldNumActors (that folds)' was the wrong reason: the &-form does NOT go gp-relative, it FOLDS the -0xB8 into the memcpy destination ('lui a3,%hi; addiu a3,a3,-0xB8') and rematerialises the byte store through $at, so the $a0 base register retail keeps across the memcpy setup is gone (4 extra differing lines in block 1).
//  (2) spelling the three element addresses as &g_FieldActors[i] costs the addu OPERAND ORDER ('addu a1,v0,s1' base-first against retail's index-first 'addu a0,s1,v0'): 99.49% / same 704 bytes / same 24 lines. The cast form (i * sizeof(FieldActor) + (s32)g_FieldActors) is what produces retail's index-first addu.
//  (3) block 3 with pCursor = g_WorldMapSaveCursor read BEFORE the element is byte-identical (sched2 restores retail's stream), so pseudo birth order is not the knob for the cursor swap.
// The permuter is still unusable on this unit: permute.sh --minutes 0 reproduces 'conversion to non-scalar type requested' three times from the permuter's own re-print of the body (the source itself compiles), so no permuter run on func_800A3C8C is possible.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/scripts/virtual_machine", func_800A3C8C);
#else
void func_800A3C8C(void) {
    int i;
    int nDiff;
    u8* pCursor;
    FieldActor* pFieldActor;
    ActorData* pActorData;
    FieldActor* pSavedActor;
    int* pNumActors;
    u8* pSrc;

    pSrc = g_WorldMapSaveBlock;
    pNumActors = g_FieldNumActorsWords;
    g_WorldMapSaveCursor = pSrc;
    *pNumActors = pSrc[0];
    g_WorldMapSaveCursor = pSrc + 0x3C;
    memcpy((u8*)pNumActors - 0xB8, pSrc + 0x3C, 0x74);
    g_WorldMapSaveCursor += 0x920;

    nDiff = 0;
    for (i = 0; i < 3; i++) {
        if (g_SavedGearRide[i] != g_pGameState->gearRide[i]) {
            nDiff++;
        }
    }

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pActorData = ((FieldActor*)(i * sizeof(FieldActor) + (s32)g_FieldActors))->pActorData;
        pCursor = g_WorldMapSaveCursor;
        g_WorldMapSaveCursor = pCursor + 0xC;
        if (pActorData->specialAnimArchiveIndex != -1 && pActorData->animationOverride != 0xFF) {
            *(u_short*)(pCursor + 0x20) = pActorData->animationOverride;
        }

        pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (s32)g_FieldActors);
        pActorData = pFieldActor->pActorData;
        if (!(pActorData->flags & 0x1000000) &&
            (g_FieldSceneReloadFlags == 0 || !(pActorData->scriptFlags.flags & 0x600) || nDiff == 0)) {
            SpriteRestoreAnimState(pFieldActor->pSpriteData, g_WorldMapSaveCursor);
        }

        pSavedActor = (FieldActor*)(i * sizeof(FieldActor) + (s32)g_FieldActors);
        pCursor = g_WorldMapSaveCursor;
        g_WorldMapSaveCursor = pCursor + 0x168;
        if (pSavedActor->pActorData->flags134 & 0x80) {
            g_WorldMapSaveCursor = pCursor + 0x174;
        }
        if (pSavedActor->pActorData->flags12C_0xD) {
            g_WorldMapSaveCursor += 0x10;
        }
    }
}
#endif






// Pushes the field state the world map is about to overwrite into the save block,
// one memcpy per block, then the actors' animation state and the script memory.
// func_800A3C8C pulls it back.
// PARKED 99.94% at retail's exact 2044 bytes (511 insns both sides, 8 differing lines).
// The cursor advances must be spelled as a COMPOUND ASSIGNMENT ON THE GLOBAL, with the
// global as the memcpy argument:
//     g_WorldMapSaveCursor += N;
//     memcpy(g_WorldMapSaveCursor, src, N);
// at the four state-chunk sites AND the actor loop's +0x30 site, and the head as
//     g_WorldMapSaveCursor = g_WorldMapSaveBlock;
//     g_WorldMapSaveBlock[0] = g_FieldNumActors;
//     g_WorldMapSaveCursor += 4;
//     memcpy(g_WorldMapSaveCursor, g_FieldScreenEffectData, 0x38);
// That is what makes the sum reuse the loaded pointer's $2 (retail's addiu v0,v0,N);
// the `pDst = g_WorldMapSaveCursor + N; g_WorldMapSaveCursor = pDst;` copy spelling
// always takes a fresh $3 and parks at 99.26 (the a-memcpy-dst-sum-tie lever calls that
// unreachable - the += is a different RTL and wins it). 99.26 -> 99.94%.
// Left, two ties only:
//  1. the script-memory copy at the tail prints `or v0,a2,a3` where retail has
//     `or v0,a3,a2` - same registers and same roles (a3 = cursor/dst, a2 = src), only
//     the commutative IOR operand order.
//  2. the tail's `&g_WorldMapSaveBlock` lands in $v1; retail keeps it in $s1
//     (lui s1 / addiu s1 / subu a1,a1,s1). Round 421 measured why this is a CLASS
//     difference rather than a spelling: $s1 is callee-saved, and local_alloc hands out
//     REG_ALLOC_ORDER's caller-saved registers first to a value that lives in one block,
//     so retail's address was a global allocno live across a call. The one spelling that
//     makes it one - pSaveBlock assigned at the head and used again at the tail -
//     measures 99.04% / 2044 bytes with the frame at 0x34: it buys $s2 and an extra
//     save/restore instead of reusing the $s1 the actor and gear index already saves,
//     i.e. the free reuse retail shows is not reachable by sharing one variable.
// Round 421 re-measured this body: 99.94% / 2044 bytes / 511 insns, unchanged, and the
// permuter from it is again base=30 best=30 (1375 iterations, 3 min). Also rejected this
// round: a pSaveBlock local for the tail subtraction alone (2044, identical code), and
// do { } while (0) around the tail (2044, identical code).
// Measured and rejected earlier: nSaveSize passed to the SAVESIZE printf twice
// (2048 bytes), &g_FieldScriptMemory inlined at the copy (2060), pScriptMemory moved
// down to its use (2060), u8* pScriptMemory (no change), pActorData hoisted above the
// 0x30 cursor update (2052), pDst defined before the base store (2040), embedded cursor
// store (2040), a pSave local for the head only, cursor store moved after the memcpy
// (2024), gcc-2.6.0 (98.88), gcc-2.7.2-cdk (compile fails). Seven earlier permuter runs
// (3-12 min) empty, six of them from the 99.26 body.
// ROUND 540 re-measure of this exact body: 99.94% / 2044 bytes / 511 insns both sides, 8 differing lines (the two residual tails below), unchanged since round 421. An eighth permuter run (--minutes 4 -j 2, 1482 iterations) on it is base=30 best=30, so the residual is not a register shuffle the permuter can find either. Two new measurements on the tail block: (1) the dead `nSaveSize = g_WorldMapSaveCursor - g_WorldMapSaveBlock;` assignment IS load-bearing and must stay - with it deleted sched2 sinks the cursor and block-base loads INTO the taken branch (bnez delay slot becomes nop) and the body is 513 insns / 2052 bytes / 98.17%, two instructions long; (2) the `nSystemMode` local is not needed - `if (g_FieldSystemMode == 0)` inline is byte-identical at 2044 / 511, so the parked body below drops that local. Residual 1 is the movstrsi alignment test at the tail: every other copy in this function prints (src, dst) as or v0,a2,a3 in BOTH objects, and only retail's tail copy prints the reverse (dst, src) with the same two registers in the same roles, so the operand order lives inside the builtin block-move expansion and no source spelling reaches it.
// Round 558 screen (99.94 body): cdk 97.27, gcc-2.6.0 99.57, cdk -G0 82.89 - the movstrsi operand-order residual is preset-independent.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/scripts/virtual_machine", func_800A3F4C);
#else
void func_800A3F4C(void) {
    ActorData* pActorData;
    void** pScriptMemory;
    u8* pDst;
    SVECTOR* pRot;
    s32 nStatus;
    s32 nSaveSize;
    int i;

    g_WorldMapSaveCursor = g_WorldMapSaveBlock;
    g_WorldMapSaveBlock[0] = g_FieldNumActors;
    g_WorldMapSaveCursor += 4;
    memcpy(g_WorldMapSaveCursor, g_FieldScreenEffectData, 0x38);

    pScriptMemory = &g_FieldScriptMemory;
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
        SpriteSaveAnimState((g_FieldActors + i)->pSpriteData, pDst);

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

    memcpy(g_WorldMapSaveCursor, pScriptMemory, 0x800);
    g_WorldMapSaveCursor += 0x800;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_SavedGearRide[i] = g_pGameState->gearRide[i];
    }

    nSaveSize = g_WorldMapSaveCursor - g_WorldMapSaveBlock;
    if (g_FieldSystemMode == 0) {
        func_800379C8(D_8006FD9C, g_WorldMapSaveCursor - g_WorldMapSaveBlock, g_WorldMapSaveCursor - g_WorldMapSaveBlock);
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