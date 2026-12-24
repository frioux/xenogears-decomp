#ifndef _XENO_FIELD_SCRIPT_VIRTUAL_MACHINE_H
#define _XENO_FIELD_SCRIPT_VIRTUAL_MACHINE_H

#include "main/game.h"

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

// Addresses / Slot IDs of global field script variables: byte offsets into the
// u16 array, so an element index is the address >> 1
#define SCRIPT_VAR_SCENARIO_FLAG 0x0
#define SCRIPT_VAR_NEXT_MAP_FLAGS 0x2   // entry argument of the next map
#define SCRIPT_VAR_PREVIOUS_MAP_NUM 0x4 // written when the scene is left
#define SCRIPT_VAR_PLAYER_DIRECTION 0x6
#define SCRIPT_VAR_CAMERA_DIRECTION 0x8
#define SCRIPT_VAR_EVENT_TIME 0xA
#define SCRIPT_VAR_SYSTEM_TIME_LOW 0xC // Seconds and minutes
#define SCRIPT_VAR_SYSTEM_TIME_HIGH 0xE // Hours
#define SCRIPT_VAR_MAP_CHANGE_COUNT 0x12 // incremented when the scene is left
#define SCRIPT_VAR_DIALOG_CURSOR 0x14 // line chosen in the text box
#define SCRIPT_VAR_PLAYER_POS_X 0x1E
#define SCRIPT_VAR_PLAYER_POS_Z 0x20
#define SCRIPT_VAR_PLAYER_POS_Y 0x22
#define SCRIPT_VAR_SCENE_DIP 0x24
#define SCRIPT_VAR_STRING_ARG_0 0x16 // the values a dialog string can print
#define SCRIPT_VAR_STRING_ARG_1 0x18
#define SCRIPT_VAR_STRING_ARG_2 0x1A
#define SCRIPT_VAR_STRING_ARG_3 0x1C
#define SCRIPT_VAR_MAP_NUM 0x3C
#define SCRIPT_VAR_PARTY_MEMBER_1 0x3E
#define SCRIPT_VAR_PARTY_MEMBER_2 0x40
#define SCRIPT_VAR_PARTY_MEMBER_3 0x42
#define SCRIPT_VAR_BATTLE_CLOCK 0x44
#define SCRIPT_VAR_DISC_CHANGE_REQUEST 0x46
#define SCRIPT_VAR_CD_ROM_MODE 0x50 // set to 1 when the field runs from the disc
#define SCRIPT_VAR_AREA_MAP_PIECE_FLAGS 0xE6 // bits 3-7: see FieldCheckAreaMapPieceFlag

// Script variables that are kept in the save (GameState::fieldScriptMemory)
#define FIELD_SCRIPT_MEMORY_SAVED_COUNT 0x200

// Opcodes (indices into g_FieldScriptVMHandlers) that C code reads or writes
#define FIELD_SCRIPT_OPCODE_END_SCRIPT 0x0
// SetActorModelFromPartySlot: a party member's actor runs it once its model file has
// loaded; its argument is the character id that was just loaded
#define FIELD_SCRIPT_OPCODE_PARTY_MODEL 0x16
#define FIELD_SCRIPT_OPCODE_WALK_TO_POSITION 0x4B
#define FIELD_SCRIPT_OPCODE_JUMP_ACTOR 0x57

// g_FieldScriptFadeMode, the transition FieldRunScriptFadeEffect plays
#define FIELD_SCRIPT_FADE_NONE 0
#define FIELD_SCRIPT_FADE_ZOOM_CAPTURE 1 // captures the screen, then as FIELD_SCRIPT_FADE_ZOOM
#define FIELD_SCRIPT_FADE_ZOOM 2
#define FIELD_SCRIPT_FADE_ZOOM_HOLD 3 // repeats until the mode changes
#define FIELD_SCRIPT_FADE_SCREEN_TILES 4

// The last operand byte of the conditional jump: which of its two values are immediates
// (the others are variable addresses), and in the low bits the FIELD_SCRIPT_VM_COND_*
#define FIELD_SCRIPT_VM_OPERANDS_MASK 0xF0
#define FIELD_SCRIPT_VM_OPERANDS_VAR_VAR 0x00
#define FIELD_SCRIPT_VM_OPERANDS_VAR_IMM 0x40
#define FIELD_SCRIPT_VM_OPERANDS_IMM_VAR 0x80
#define FIELD_SCRIPT_VM_OPERANDS_IMM_IMM 0xC0
#define FIELD_SCRIPT_VM_COND_MASK 0xF

// FieldScriptVMRun's instruction count for a run with no budget
#define FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_NONE 0xFFFF

// g_FieldScriptTimerFlags; the timer opcodes disable it by setting every bit
#define FIELD_SCRIPT_TIMER_COUNT_DOWN 0x4
#define FIELD_SCRIPT_TIMER_STOPPED 0x80
#define FIELD_SCRIPT_TIMER_DISABLED 0xFF

// Set in an instruction argument that is a value; clear, it is a variable's address
#define FIELD_SCRIPT_ARG_IMMEDIATE 0x8000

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

// Actor operand bytes that are not an actor index (FieldScriptVMGetActorIndex): the
// actor in one of the party slots, or the actor running the script.
#define FIELD_SCRIPT_ACTOR_PARTY_0 0xFF
#define FIELD_SCRIPT_ACTOR_PARTY_1 0xFE
#define FIELD_SCRIPT_ACTOR_PARTY_2 0xFD
#define FIELD_SCRIPT_ACTOR_SELF 0xFB

// Character operands that are not a character id (FieldPartySlotToCharacter): the
// character in one of the party slots (the slot order differs from the actor codes
// above), or no character.
#define FIELD_SCRIPT_CHARACTER_PARTY_NONE 0xFC
#define FIELD_SCRIPT_CHARACTER_PARTY_0 0xFD
#define FIELD_SCRIPT_CHARACTER_PARTY_1 0xFE
#define FIELD_SCRIPT_CHARACTER_PARTY_2 0xFF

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

extern void FieldScriptSetActorYPosition(int y);

#endif
