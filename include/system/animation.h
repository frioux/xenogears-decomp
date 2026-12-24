#ifndef __SYSTEM_ANIMATION_H
#define __SYSTEM_ANIMATION_H

#include "system/sprite.h"
#include "psyq/libgpu.h"

#define NUM_RENDER_CONTEXTS 2

// Script bytes below ANIM_SCRIPT_TIMED_END show or hold a frame for (byte &
// ANIM_SCRIPT_TICKS_MASK) + 1 ticks, the range picking what the frame does; bytes from
// ANIM_SCRIPT_CMD_END up are commands.
#define ANIM_SCRIPT_TIMED_NEXT_FRAME 0x00      // curSpriteFrame + 1
#define ANIM_SCRIPT_TIMED_NEXT_LIST_FRAME 0x10 // the next entry of the frame list
#define ANIM_SCRIPT_TIMED_PREVIOUS_FRAME 0x20  // curSpriteFrame - 1
#define ANIM_SCRIPT_TIMED_HOLD 0x30            // the frame stays
#define ANIM_SCRIPT_TIMED_END 0x40
#define ANIM_SCRIPT_TICKS_MASK 0xF

// The 8.8 SpriteBitsView.speed that leaves a wait as the script asks it
#define ANIM_SCRIPT_SPEED_SCALE 256

// SpriteBitsView.animScriptState
#define ANIM_SCRIPT_STATE_ENDED 0 // or no script
#define ANIM_SCRIPT_STATE_HELD 1  // at its end
#define ANIM_SCRIPT_STATE_RUNNING 2

// The flow opcodes, which the interpreters run themselves (SpriteAnimScriptRun,
// SpriteAnimScriptRunCommands and battle's BattleRunAnimScript).
#define ANIM_SCRIPT_CMD_END 0x80                  // callback, else the next animation
#define ANIM_SCRIPT_CMD_HOLD_AT_END 0x81          // stays here; the default animation ends instead
#define ANIM_SCRIPT_CMD_RESTART_ANIM 0x82         // plays the current animation again
#define ANIM_SCRIPT_CMD_RETURN 0x85               // returns from ANIM_SCRIPT_CMD_CALL
#define ANIM_SCRIPT_CMD_WAIT_WHILE_RISING 0x86    // while step.y is upwards
#define ANIM_SCRIPT_CMD_WAIT_UNTIL_GROUNDED 0x87  // while above groundY
#define ANIM_SCRIPT_CMD_STOP 0x8E                 // drops the bytecode pointer
#define ANIM_SCRIPT_CMD_LAND_AND_FACE_TARGET 0x97 // run by battle only
#define ANIM_SCRIPT_CMD_WAIT_LINKED_ANIM 0x98     // while the linked sprite plays linkedAnimId
#define ANIM_SCRIPT_CMD_EXEC_COMMAND_VAR 0xC8     // a command whose operands are a variable
#define ANIM_SCRIPT_CMD_JUMP_AND_CALLBACK 0xD4
#define ANIM_SCRIPT_CMD_JUMP 0xE1
#define ANIM_SCRIPT_CMD_LOOP 0xE4                 // jumps while the pushed count lasts
#define ANIM_SCRIPT_CMD_JUMP_IF_VAR 0xFA          // jumps when the variable is non-zero

// Opcodes of the sprite animation script that SpriteAnimScriptExecCommand runs, each
// named from what its arm does. 0xD3, 0xDD and 0xDE do what VAR_ADD_VAR does and 0xD5 what
// VAR_DIVIDE_VAR does; 0xF7 is a LOAD_MODEL_FILE that writes through an unset pointer.
#define ANIM_SCRIPT_CMD_SET_FRAME 0xBE         // sets curSpriteFrame and the flip bits
#define ANIM_SCRIPT_CMD_CALL 0xE2              // subroutine call through AnimScriptStackPushU24
#define ANIM_SCRIPT_CMD_SET_FRAME_COUNTER 0xB3 // writes frameListIndex
#define ANIM_SCRIPT_CMD_STOP_MOVING 0x8A
#define ANIM_SCRIPT_CMD_FACE_TARGET 0x8C
#define ANIM_SCRIPT_CMD_SET_MODEL_TEX_PAGE 0x8D
#define ANIM_SCRIPT_CMD_TOGGLE_SPECIAL_ANIM_FILE 0x90
#define ANIM_SCRIPT_CMD_CLEAR_RAW_TEXTURE 0x91
#define ANIM_SCRIPT_CMD_SET_RAW_TEXTURE 0x92
#define ANIM_SCRIPT_CMD_COPY_LINKED_POSE 0x93
#define ANIM_SCRIPT_CMD_SET_MODEL_HEADING_FROM_LINKED 0x94
#define ANIM_SCRIPT_CMD_REMOVE_TASKS 0x96
#define ANIM_SCRIPT_CMD_SET_SPEED 0xA0
#define ANIM_SCRIPT_CMD_SET_STEP_Y 0xA1
#define ANIM_SCRIPT_CMD_SET_HIDDEN_PLANES 0xA2
#define ANIM_SCRIPT_CMD_SET_GRAVITY 0xA3
#define ANIM_SCRIPT_CMD_PLAY_ANIM_ON_TARGET 0xA4
#define ANIM_SCRIPT_CMD_ADD_SPEED 0xA5
#define ANIM_SCRIPT_CMD_ADD_STEP_Y 0xA6
#define ANIM_SCRIPT_CMD_WAIT 0xA7
#define ANIM_SCRIPT_CMD_TURN 0xA8
#define ANIM_SCRIPT_CMD_MOVE_X 0xA9
#define ANIM_SCRIPT_CMD_MOVE_Y 0xAA
#define ANIM_SCRIPT_CMD_MOVE_Z 0xAB
#define ANIM_SCRIPT_CMD_TURN_RANDOM 0xAC
#define ANIM_SCRIPT_CMD_SET_BOUNCE_FACTOR 0xAD
#define ANIM_SCRIPT_CMD_ADD_ROTATION_Z_MIRRORED 0xAE
#define ANIM_SCRIPT_CMD_SET_ROTATION_Z_MIRRORED 0xAF
#define ANIM_SCRIPT_CMD_PLAY_BATTLE_SOUND 0xB0
#define ANIM_SCRIPT_CMD_PUSH_BYTE 0xB4
#define ANIM_SCRIPT_CMD_SET_SCALE 0xB5
#define ANIM_SCRIPT_CMD_ADD_ROTATION_X 0xB6
#define ANIM_SCRIPT_CMD_ADD_ROTATION_Y 0xB7
#define ANIM_SCRIPT_CMD_RESERVE_STACK 0xB8
#define ANIM_SCRIPT_CMD_PLAY_SPRITE_SOUND 0xB9
#define ANIM_SCRIPT_CMD_SET_BLEND_MODE 0xBA
#define ANIM_SCRIPT_CMD_ADD_OT_DEPTH_OFFSET 0xBB
#define ANIM_SCRIPT_CMD_SET_POSITION_FROM 0xBC
#define ANIM_SCRIPT_CMD_SPAWN_CHILD_ANIMATION 0xBD
#define ANIM_SCRIPT_CMD_SET_HEIGHT 0xBF
#define ANIM_SCRIPT_CMD_SCATTER_ON_GROUND 0xC0
#define ANIM_SCRIPT_CMD_SCATTER_IN_SPACE 0xC1
#define ANIM_SCRIPT_CMD_ROTATE_STEP_RANDOM 0xC4
#define ANIM_SCRIPT_CMD_APPLY_MOVEMENT_STEPS 0xC5
#define ANIM_SCRIPT_CMD_SET_SIGNAL 0xC6
#define ANIM_SCRIPT_CMD_SET_SIGNAL_WIDE 0xC9
#define ANIM_SCRIPT_CMD_SET_VARIABLE_BASE 0xCC
#define ANIM_SCRIPT_CMD_ROTATE_PART_X 0xCD
#define ANIM_SCRIPT_CMD_ROTATE_PART_Y 0xCE
#define ANIM_SCRIPT_CMD_ROTATE_PART_Z 0xCF
#define ANIM_SCRIPT_CMD_VAR_ADD_VAR 0xD0
#define ANIM_SCRIPT_CMD_VAR_MULTIPLY_VAR 0xD1
#define ANIM_SCRIPT_CMD_VAR_DIVIDE_VAR 0xD2
#define ANIM_SCRIPT_CMD_VAR_ADD 0xD6
#define ANIM_SCRIPT_CMD_VAR_MULTIPLY 0xD7
#define ANIM_SCRIPT_CMD_VAR_DIVIDE 0xD8
#define ANIM_SCRIPT_CMD_VAR_SHIFT_LEFT 0xD9
#define ANIM_SCRIPT_CMD_VAR_SHIFT_RIGHT 0xDA
#define ANIM_SCRIPT_CMD_VAR16_SHIFT_LEFT 0xDB
#define ANIM_SCRIPT_CMD_VAR16_SHIFT_RIGHT 0xDC
#define ANIM_SCRIPT_CMD_VAR_SET 0xDF
#define ANIM_SCRIPT_CMD_SPAWN_CHILD_SCRIPT 0xE0
#define ANIM_SCRIPT_CMD_VAR_SET_RANDOM 0xE5
#define ANIM_SCRIPT_CMD_VAR16_SET 0xE6
#define ANIM_SCRIPT_CMD_ADD_SCALE 0xE7
#define ANIM_SCRIPT_CMD_ADD_MODEL_SCALE_X 0xE9
#define ANIM_SCRIPT_CMD_ADD_MODEL_SCALE_Y 0xEA
#define ANIM_SCRIPT_CMD_ADD_MODEL_SCALE_Z 0xEB
#define ANIM_SCRIPT_CMD_SET_POSITION_X 0xED
#define ANIM_SCRIPT_CMD_SET_HEIGHT_ABOVE_GROUND 0xEE
#define ANIM_SCRIPT_CMD_SET_POSITION_Z 0xEF
#define ANIM_SCRIPT_CMD_SET_COLOR 0xF1
#define ANIM_SCRIPT_CMD_ADD_COLOR 0xF2
#define ANIM_SCRIPT_CMD_LOAD_MODEL_PART 0xF5
#define ANIM_SCRIPT_CMD_LOAD_MODEL_FILE 0xF6
#define ANIM_SCRIPT_CMD_UPLOAD_IMAGES 0xFC

// SET_POSITION_FROM's operand. With the SOURCE flag the low six bits pick the point, else
// they index a direction transform of the linked sprite; TO_TARGET stores the point in
// targetX/Y/Z instead of moving the sprite.
#define ANIM_POSITION_FLAG_SOURCE 0x80
#define ANIM_POSITION_FLAG_TO_TARGET 0x40
#define ANIM_POSITION_SOURCE_MASK 0x3F
#define ANIM_POSITION_TARGET 0x00
#define ANIM_POSITION_ACTING 0x01
#define ANIM_POSITION_ACTORS_CENTER 0x02
#define ANIM_POSITION_MIDWAY_TO_ACTING 0x03
#define ANIM_POSITION_ACTORS_AND_SELF_CENTER 0x04
#define ANIM_POSITION_CAMERA_EYE 0x06
#define ANIM_POSITION_CAMERA_LOOK_AT 0x07
#define ANIM_POSITION_TARGET_PART_1 0x09
#define ANIM_POSITION_TARGET_PART_2 0x08
#define ANIM_POSITION_TARGET_PART_3 0x0A
#define ANIM_POSITION_TARGET_TOP 0x12
#define ANIM_POSITION_TARGET_MIDDLE 0x13
#define ANIM_POSITION_TARGET_HALF_HEIGHT 0x14
#define ANIM_POSITION_TARGET_QUARTER_HEIGHT 0x15
#define ANIM_POSITION_LINKED 0x16
#define ANIM_POSITION_SCREEN_CENTER 0x17
#define ANIM_POSITION_SELF 0x18
#define ANIM_POSITION_ACTING_TOP 0x20
#define ANIM_POSITION_ACTING_MIDDLE 0x21
#define ANIM_POSITION_ACTING_HALF_HEIGHT 0x22
#define ANIM_POSITION_ACTING_QUARTER_HEIGHT 0x23
#define ANIM_POSITION_SELF_AND_KEEP_TASK 0x24
#define ANIM_POSITION_SELF_AND_RELEASE_TASK 0x25
#define ANIM_POSITION_BATTLE_SLOT 0x26
// direction transforms 1..7 of the linked sprite and of the acting sprite
#define ANIM_POSITION_LINKED_PART(n) (0x0A + (n))
#define ANIM_POSITION_ACTING_PART(n) (0x18 + (n))

typedef void (*WorkListCallback_t)(void*);

typedef struct {
    RECT rect;
    u_long* addr;
    struct Image* pNext;
} Image;



typedef struct {
    struct WorkListEntry* pOwner; // the entry or block this one was added for
    void* pData; // handed to the callbacks: the task block, or its sprite
    WorkListCallback_t onTriggerCallback;
    WorkListCallback_t onFreeCallback;

    // Flags, shrug
    u32 taskId: 29; // from g_WorkListNextTaskId
    u32 unk10_1: 1;
    u32 unk10_2: 1;
    u32 unk10_3 : 1;

    u32 ownerTaskId: 29; // pOwner's taskId when this entry was added
    u32 clearsParentSprite: 1; // TimerWorkListClearParentSprites
    u32 keptOnOwnerRemoval: 1; // WorkListsRemoveEntriesForData skips the entry
    u32 isCounted : 1; // counted in g_NumFlaggedTimerWorkListEntries

    struct WorkListEntry* pNext;
} WorkListEntry;

typedef struct {
    WorkListEntry task1;
    WorkListEntry task2;
    SpriteData spriteData;
} AnimTask;

extern u8 g_TaskHeapAllocFlags;
extern void AnimTaskTimerTick();
extern void* g_GfxWorkBuffer2;
extern MATRIX g_GfxBaseMatrix;
extern Image* g_GfxImageList[2];
extern u_long* g_GfxCurOT;

// Defined in src/slus_006.64/system/temp2.c.
extern int g_GfxCurContext;
extern int g_GfxWorkBufferSize;
extern void* g_GfxWorkBuffers;
extern void* g_GfxCurWorkBufferEnd;
extern void* g_GfxCurWorkBuffer;
extern s16 g_BattleCatchUpFrames; // set to 0 when g_WorkListCurTimer reaches 0
extern u32 g_GfxWorkListCapacity;

extern void AnimScriptTick(SpriteData* pSpriteData);
extern void AnimTaskFree(AnimTask* pAnimTask);
extern AnimTask* AnimTaskSpawnAt(s32 index, void* pAnimFile, ActorRotation* pOffset, s32 jointTaskSize);
extern void GfxAllocateWorkBuffers(int workBufferSize, unsigned int allocFlag);
extern void SpriteAnimFrameListRemove(SpriteData* pSpriteData);
extern void SpriteApplyFrameDirTransforms(SpriteData* pSpriteData, s32 frameIndex, SpriteAnimPackage* pAnimPackage);
extern void SpriteApplyVerticalStep(SpriteData* pSpriteData);
extern void SpriteBuildFrame(SpriteData* pSpriteData, s32 animFrame, SpriteAnimPackage* pAnimPackage);
extern void SpriteDestroy(SpriteData* pSpriteData);
extern void SpriteDrawFrame(SpriteData* pSpriteData, void* pOt);
extern void SpriteDrawFrameKeepBottom(SpriteData* pSpriteData, void* pOt, s32 clipY);
extern void SpriteDrawFrameKeepTop(SpriteData* pSpriteData, void* pOt, s32 clipY);
extern void SpriteDrawModelPartsInBaseMatrix(WorkListEntry* pTask);
extern void SpriteInitFromAnimFileWithClut(SpriteData* pSpriteData, void* pAnimFile, s16 clutX, s16 clutY, s16 texX, s16 texY, s16 unused, s32 pendingClut);
extern void SpriteSetCoordShift(SpriteData* pSpriteData, u32 shift);
extern void SpriteSetupAnimPackage(SpriteAnimPackage* pAnimPackage, SpriteAnimPackageFileHeader* pAnimPackageFile, SVEC2 tex, SVEC2 clut, u32 paletteIndex);
extern void TimerWorkListAddTask(WorkListEntry* pData, void* pEntry);
extern WorkListEntry* TimerWorkListAllocateTask(void* pData, int dataSize);
extern void TimerWorkListRemoveTask(WorkListEntry* pTargetEntry);
extern void TimerWorkListSetTaskCallback(WorkListEntry* pTask, WorkListCallback_t callback);
extern void WorkListRemoveTask(WorkListEntry* pTargetEntry);
extern void WorkListSetTaskCallback(WorkListEntry* pTask, WorkListCallback_t callback);
extern WorkListCallback_t WorkListTaskGetTaskCallback(WorkListEntry* pTask);
extern void WorkListTaskSetOnFreeCallback(WorkListEntry* pTask, WorkListCallback_t callback);
extern WorkListEntry* WorkListsAddTasks(u_int allocSize, void* pData, WorkListCallback_t pTimerCallback, WorkListCallback_t pWorkCallback, WorkListCallback_t pOnFreeCallback);
extern void SpriteSetSpecialAnimFile(SpriteData* pSpriteData, void* pAnimFile);
extern s32 SpriteAnimPackageTestFlag8000(u8* pFlags);
extern void SpriteSetCallback(SpriteData* pSpriteData, void* pCallback);
extern WorkListEntry* TimerWorkListFindEntryForDataAndCallback(WorkListEntry* pTargetEntry, WorkListCallback_t pCallback);
extern void SpriteSetAnimFile(SpriteData* pSprite, SpriteAnimPackageFileHeader* pAnimPackageFile);
extern void WorkListsRemoveEntriesForData(WorkListEntry* pTargetEntry);
extern WorkListEntry* TimerWorkListFindEntryByCallback(WorkListCallback_t pCallback);
extern void SpriteSetFacing(SpriteData* pSpriteData, s16 angle);
extern void SpriteSetSVec(SVEC* pVector, s16 x, s16 y, s16 z);
extern void SpriteSetAnimEntry(SpriteData* pSpriteData, u16* pAnimEntry);
extern void SpriteAnimScriptExecCommand(SpriteData* pSpriteData, u8 code, u8* pArgs);
extern s32 SpriteScaleValue(SpriteData* pSpriteData, s32 value);
extern void SpriteApplyMovementStep(SpriteData* pSpriteData);
extern void SpriteSetBlendMode(SpriteData* pSpriteData, s32 blendMode);
extern SpriteData* SpriteSpawnChild(SpriteData* pSpriteData, u16* pAnimEntry, void* pAnimPackage);
extern void SpriteRefreshFrameColors(SpriteData* pSpriteData);

extern void* AnimScriptResolveVariablePointer(SpriteData* pSpriteData, u8* pIndex);
extern s32 AnimScriptStackPopU24(SpriteData* pSpriteData);
extern s32 AnimScriptStackPopU8(SpriteData* pSpriteData);
extern void AnimScriptStackPushU24(SpriteData* pSpriteData, s32 value);
extern void AnimScriptStackPushU8(SpriteData* pSpriteData, u8 value);
extern SpriteData* SpriteAllocFromAnimFile(void* pAnimFile, s16 clutX, s16 clutY, s16 texX, s16 texY, s16 unused);
extern SpriteData* SpriteAllocFromAnimFileWithClut(void* pAnimFile, s16 clutX, s16 clutY, s16 texX, s16 texY, s16 unused, s32 pendingClut);
extern void SpriteAllocTexPositions(SpriteData* pSpriteData, s32 count, u_int allocFlags);
extern void SpriteAnimFrameListClear(void);
extern void SpriteAnimFrameListFlush(void);
extern void SpriteAnimFrameListReset(void);
extern void SpriteAnimFrameListSetFrame(SpriteData* pSpriteData, s32 animFrame);
extern s32 SpriteAnimPackageGetFrameCount(u16* pFlags);
extern void SpriteAnimScriptRun(SpriteData* pSpriteData);
extern void SpriteClearDirTransforms(SpriteData* pSpriteData);
extern s16 SpriteComputeAngleFromPoints(DVECTOR from, DVECTOR to);
extern void SpriteComputeTransformMatrix(SpriteData* pSpriteData);
extern void SpriteDataInit(SpriteData* pSpriteData);
extern void SpriteDrawFrameQuads(SpriteData* pSpriteData, void* pOrderingEntry);
extern void SpriteEnsureDirTransforms(SpriteData* pSpriteData);
extern void SpriteGetFirstFrameExtents(SpriteData* pSpriteData, s32 unusedIndex, s32* pOutX, s32* pOutY, s32* pOutZ);
extern void SpriteInitBaseWithInternalStorage(SpriteData* pSpriteData);
extern void SpriteLoadGteTransform(SpriteData* pSpriteData);
extern void SpritePlayAnimation(SpriteData* pSpriteData, s32 animId);
extern void SpriteReallocFramesData(SpriteData* pSpriteData, s32 count);
extern void SpriteRestoreAnimState(SpriteData* pSpriteData, SpriteAnimState* pState);
extern void SpriteSaveAnimState(SpriteData* pSpriteData, SpriteAnimState* pState);
extern void SpriteSetColor(SpriteData *pSpriteData, u8 red, u8 green, u8 blue);
extern void SpriteSetFrameFromAnimIndex(SpriteData* pSpriteData);
extern void SpriteSetIVec3(IVEC3* pVector, s32 x, s32 y, s32 z);
extern void SpriteSetMoveSpeed(SpriteData* pSpriteData, s32 moveSpeed);
extern void SpriteSetNextAnimId(SpriteData* pSpriteData, u16 animId);
extern void SpriteSetScale(SpriteData* pSpriteData, s32 scale);
extern void SpriteSetSpeedScale(SpriteData* pSpriteData, u32 speedScale);
extern void SpriteSetTaskHandler(WorkListEntry* pTask, int handlerIndex);
extern void SpriteUpdateTransformMatrix(SpriteData* pSpriteData);
extern void TimerWorkListClearParentSprites(WorkListEntry* pTargetEntry);
extern void TimerWorkListUpdate(void);
extern void WorkListAddTask(WorkListEntry* pData, WorkListEntry* pEntry);
extern void WorkListUpdate(void);
extern void WorkListsDeleteTasks(WorkListEntry* pTasks);
extern void WorkListsFreeAllEntries(void);
extern void WorkListsReset(void);

extern u8 g_AnimScriptCommandLengths[];
extern int g_AnimScriptExtraTicks; // Animation scripts run this many ticks more than one
extern SpriteData* g_BattleActingSprite; // the sprite the battle script is animating
extern u8 g_FlagTimerWorkListAdds; // Read by TimerWorkListAddTask
extern u8 g_IsBattle;
extern s32 g_NumFlaggedTimerWorkListEntries; // Number of entries with isCounted set
extern s32 g_NumTimerWorkListEntries;
extern SpriteAnimPackage g_SpriteAnimPackageDirs5[];
extern SpriteAnimPackage g_SpriteAnimPackageDirs6[];
extern SVECTOR g_SpriteQuadCorners[4];
extern WorkListEntry* g_TimerWorkList;
extern s32 g_WorkListCurTimer;

// flags_0xA8 packs the frame counter (bits 11..16) and the script index (bits 22..27);
// both are read and written whole, so they live in masks rather than bitfields.
#define ANIM_SCRIPT_FRAME_COUNTER_MASK 0xFFFE07FF
#define ANIM_SCRIPT_FRAME_COUNTER_SHIFT 11
#define ANIM_SCRIPT_SCRIPT_INDEX_MASK 0xF03FFFFF
#define ANIM_SCRIPT_SCRIPT_INDEX_SHIFT 22
#define ANIM_SCRIPT_COUNTER_MASK 0x3F
#define ANIM_SCRIPT_COUNTER(word, shift) (((u32)(word) >> (shift)) & ANIM_SCRIPT_COUNTER_MASK)
// The transform's flip bit mirrors the two animation flip bits: set when they differ.
#define ANIM_SCRIPT_FLIP_BIT 8

extern void SpriteAnimScriptRunCommands(SpriteData* pSpriteData, u8* pEnd, s32 scriptIndex);
extern void SpriteCopySVec(SVEC* pDest, SVEC* pSrc);
extern SVEC2* SpriteNextVramSlot(SVEC2* pDest, s32 amount);
extern void SpriteUpdateMoveStep(SpriteData* pSpriteData);
extern void TimerWorkListDeleteTask(WorkListEntry* pTask);

extern void SpriteSetDirection(SpriteData* pSpriteData, s16 direction);

extern void SpriteSetPositionXZ(SpriteData* pSpriteData, s32 x, s32 z);

// The handlers of g_SpriteTaskHandlers.
void SpriteDrawProjected(WorkListEntry* pTask);
void SpriteTaskNoOp(void);
void SpriteDrawModelParts(WorkListEntry* pTask);
void SpriteDrawTile(WorkListEntry* pTask);
void SpriteDrawScaledTile(WorkListEntry* pTask);
void SpriteDrawLitModelParts(WorkListEntry* pTask);

#endif
