#ifndef _XENO_FIELD_SCRIPT_VIRTUAL_MACHINE_H
#define _XENO_FIELD_SCRIPT_VIRTUAL_MACHINE_H

#define FIELD_SCRIPT_VM_VAR_UNSIGNED -1
#define FIELD_SCRIPT_VM_VAR_SIGNED 0

#define FIELD_SCRIPT_VM_COND_EQUAL 0x0
#define FIELD_SCRIPT_VM_COND_NOT_EQUAL2 0x1
#define FIELD_SCRIPT_VM_COND_GT 0x2
#define FIELD_SCRIPT_VM_COND_LT 0x3
#define FIELD_SCRIPT_VM_COND_GTE 0x4
#define FIELD_SCRIPT_VM_COND_LTE 0x5
#define FIELD_SCRIPT_VM_COND_AND 0x6
#define FIELD_SCRIPT_VM_COND_NOT_EQUAL 0x7
#define FIELD_SCRIPT_VM_COND_OR 0x8
#define FIELD_SCRIPT_VM_COND_AND2 0x9
#define FIELD_SCRIPT_VM_COND_AND_NOT 0xA

// Addresses / Slot IDs of global field script variables
#define SCRIPT_VAR_SCENARIO_FLAG 0x0
#define SCRIPT_VAR_EVENT_TIME 0xA
#define SCRIPT_VAR_SYSTEM_TIME_LOW 0xC // Seconds and minutes
#define SCRIPT_VAR_SYSTEM_TIME_HIGH 0xE // Hours

typedef void (*ScriptVMHandler)(void);

// Is Yielding maybe?
extern int g_FieldScriptVMStopFlag;
extern int g_FieldScriptBattleGate;
extern int g_FieldWorldMapGate;
extern int g_FieldMapTransitionGate;
extern int g_FieldEntryRoutineFinished;

extern int FieldScriptVMGetInstructionArgument(int);
extern int FieldScriptVMGetVariableSign(int);
extern int FieldScriptVMGetVariableValue(int);
extern short FieldScriptVMGetInstructionArgumentS16(int);
extern ScriptVMHandler g_FieldScriptVMHandlers[];
extern ScriptVMHandler g_FieldScriptVMHandlers2[];

// Shared by several field units
extern void FieldScriptSyncMemoryWithGameState(void);
extern void FieldScriptUpdateMemoryEachFrame(void);
extern u16 g_FieldScriptButtonsLatched; // Held buttons state?
extern s32 g_FieldScriptFadeDuration;
extern s32 g_FieldScriptFadeMode;
extern u8 g_FieldScriptMemoryUpdateLocked;
extern s32 g_FieldScriptRoutineRunning;
extern s32 g_FieldScriptSpritesBuilt;
extern s32 g_FieldScriptSuppressPanorama;
extern s32 g_FieldScriptVMScriptEndFlag;
extern s32 g_FieldScriptTimerFlags;
extern s32 g_FieldScriptTimerFrameCounter;

extern int FieldScriptArgument1(int index, int mask);
extern int FieldScriptArgument2(int index, int mask);
extern int FieldScriptArgument3(int index, int mask);
extern int FieldScriptArgument4(int index, int mask);
extern int FieldScriptArgument5(int index, int mask);
extern int FieldScriptArgument6(int index, int mask);
extern int FieldScriptArgument7(int index, int mask);
extern int FieldScriptArgument8(int index, int mask);
extern int FieldScriptGetBytecodeOffset(int scriptIndex, int routineIndex);
extern void FieldScriptMemoryWriteU16(int index, int value);
extern void FieldScriptPlaceActorOnWalkmesh(s32 nX, s32 nZ);
extern void FieldScriptRunActorRoutines(void);
extern void FieldScriptRunFirstActorRoutine3(void);
extern u32 FieldScriptVMGetActorIndex(int bytecodeOffset);
extern u32 FieldScriptVMGetActorIndexOrDefault(int bytecodeOffset);
extern int FieldScriptVMGetArgument(int index);
extern void FieldScriptVMHandlerEndScript(void);
extern int FieldScriptVMRun(int maxInstructionCount);
extern int FieldScriptVMStepActorWalk(int);
extern int FieldScriptWritePartyMemberPosition(int partyMemberIndex);

extern void FieldScriptRequestWdsBank(void);
extern void FieldScriptResetPartyMemberPosition(int partyMemberIndex);
extern void FieldScriptSetParticleBankDirections(int index);
extern void FieldScriptVMEmptyHook(void);
extern void FieldScriptVMHandlerChangeMap(void);
extern void FieldScriptVMHandlerMoveActorAtSpeed(s32 hasFrameCount);
extern void FieldScriptVMHandlerOpenTextBoxForActor(void);
extern void FieldScriptVMHandlerUpdatePlayerControl(void);
extern void FieldScriptVMResetActorHistory(void);
extern void FieldScriptVMSaveSceneState(void);
extern int FieldScriptVMStepActorMove(int frameLimit);
extern void FieldScriptWritePartyMemberIDs(void);

#endif
