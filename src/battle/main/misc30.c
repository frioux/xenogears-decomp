#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgte.h"
#include "battle/sprite.h"
#include "battle/state.h"

// The row command codes BattleApplyCommandRowSetup dispatches; each arm there is the whole of
// what its command does. BATTLE_COMMAND_ID_SLOT is the byte battle/main/misc15 names for the
// command it queues with a slot mask.
#define BATTLE_COMMAND_ID_SLOT 0xF3 // ORs the row's slot mask into g_BattleActorSlotDoneMask
#define BATTLE_COMMAND_ID_ROW_ANIM 0xF4 // plays the row's animation while its stage file loads
#define BATTLE_COMMAND_ID_ROW_ANIM_QUEUE 0xF5 // the same, and queues the pending command to run after
#define BATTLE_COMMAND_ID_START_ANIM_TASK 0xF6 // hands the row's task id to BattleFocusCameraOnSlots
#define BATTLE_COMMAND_ID_ROW_WAIT_TIMER 0xF7 // arms g_BattleCommandRowWaitTimer from the row
#define BATTLE_COMMAND_ID_CLEAR_SLOT_FLAG 0xF8 // BattleHideTextSlot with the row's argument
#define BATTLE_COMMAND_ID_SET_SLOT_FLAG 0xFA // BattleShowTextSlot with the row's argument

// Battle state pointed to by g_BattleState. Only the fields this unit touches are recovered.
typedef struct {
    /* 0x00 */ u8 pad00[0x4];
    /* 0x04 */ SpriteData* pCurSprite;
    /* 0x08 */ u8 pad08[0x14];
    /* 0x1C */ u8 stateStep; // state step, copied to 0x49 when the step changes
    /* 0x1D */ u8 pad1D[0x3];
    /* 0x20 */ u32 initialActorIndex; // actor index BattleSetCurrentActorSprite is handed at init
    /* 0x24 */ s32 actorIndex; // index of the acting slot's sprite in the 0x8C8C table
    /* 0x28 */ u8 pad28[0xC];
    /* 0x34 */ u32 timer; // counted down once a frame by the state loop
    /* 0x38 */ u8 pad38[0xC];
    /* 0x44 */ s32 targetDistance; // measured by the state loop; a step acts only while it grows
    /* 0x48 */ u8 pendingAction; // 0x905C request: the frame loop runs it once when this is set
    /* 0x49 */ u8 pendingStep; // step the state loop dispatches once, then clears
    /* 0x4A */ u8 commandUnhandled; // set by the command switch's default arm; the next dispatch clears it
    /* 0x4B */ u8 pad4B;
    /* 0x4C */ struct BattleActorSprite* pTargetSprite; // the actor the moving steps drive
} BattleState;

extern BattleState* g_BattleState;
extern u8 g_BattleActorSpritesSuspended;
extern s32 g_BattleCommandRowIndex;
extern u16 g_BattleActorSlotDoneMask;
extern u16 g_BattleCommandRowWaitTimer;
extern u16 g_BattleActorAnimationIndex;
extern u8 g_BattleCommandQueuedAfterStageAnim;

// The camera: the wanted eye and look-at, and the current ones they are copied to.
extern u16 g_BattleCameraWantedEye[];
extern u16 g_BattleCameraEye[];
extern u16 g_BattleCameraLookAt[];
extern s32 g_GfxOTDepthShift;
extern MATRIX g_BattleViewMatrix;
extern u_long* g_GfxCurOT;

// WorkListEntry/AnimTask of include/system/animation.h; overlay units cannot include
// that header (it holds tentative definitions of main-exe globals), so the layout is
// repeated. Its bitfields at 0x10/0x14 are whole words to this unit.
typedef struct {
    /* 0x00 */ void* unk0;
    /* 0x04 */ struct BattleActorSprite* pSpriteData; // the task's own spriteData in every entry this unit builds
    /* 0x08 */ void* onTriggerCallback;
    /* 0x0C */ void* onFreeCallback;
    /* 0x10 */ u32 unk10;
    /* 0x14 */ u32 unk14;
    /* 0x18 */ struct WorkListEntry* pNext;
} WorkListEntry; // Size: 0x1C

typedef struct {
    /* 0x00 */ WorkListEntry task1;
    /* 0x1C */ WorkListEntry task2;
    /* 0x38 */ SpriteData spriteData;
} AnimTask; // Size: 0x19C

// A battle actor's 16.16 position, read as whole words by the code that moves
// the actor and as integer halfwords by the code that projects it.
typedef union {
    /* 0x0 */ IVEC3 value;
    /* 0x0 */ BattleFixed16Vector parts;
} BattleActorPosition; // Size: 0xC

// The 0xAC flag word: its low two bits are the model slot index and its top
// byte is the animation id the callers compare against 0x15/0x16.
typedef union {
    /* 0x0 */ u32 flags;
    struct {
        /* 0x0 */ u8 unk0;
        /* 0x1 */ u8 unk1;
        /* 0x2 */ u8 unk2;
        /* 0x3 */ s8 animId;
    } bytes;
} BattleActorFlagWord; // Size: 0x4

// Battle-side view of a battle actor's SpriteData (include/field/actor.h).
// BattleSpriteState in include/battle/actor.h stops at 0xA8 and leaves +0x78 and
// +0x84 unnamed, which this unit reads, so the whole view lives here.
typedef struct BattleActorSprite {
    /* 0x00 */ BattleActorPosition position;
    /* 0x0C */ IVEC3 step;
    /* 0x18 */ s32 moveSpeed;
    /* 0x1C */ u32 gravity;
    /* 0x20 */ SpriteDataI1* pBase;
    /* 0x24 */ void* pVramData; // the SpriteAnimPackage whose pFrames the animation test reads
    /* 0x28 */ u8 unk28[0x6];
    /* 0x2E */ s16 field_0x2e;
    /* 0x30 */ s16 field_0x30;
    /* 0x32 */ s16 direction;
    /* 0x34 */ u8 unk34[0x8];
    /* 0x3C */ u32 flags; // 0x4: transform matrix dirty
    /* 0x40 */ u8 unk40[0x8];
    /* 0x48 */ s32 unk48; // only tested against 0, to advance to step 7 when a command starts
    /* 0x4C */ u8 unk4C[0x4];
    /* 0x50 */ u32 pSedsFile; // the SEDS bank BattleLoadSoundSeds hands this sprite
    /* 0x54 */ u8 unk54[0x10];
    /* 0x64 */ void* pSpriteBytecode;
    /* 0x68 */ void* pCallback; // the slot SpriteSetCallback stores into
    /* 0x6C */ void* field_0x6C;
    /* 0x70 */ u8 unk70[0x4];
    /* 0x74 */ struct BattleActorSprite* pTargetEntitySprite;
    /* 0x78 */ u32 field_0x78;
    /* 0x7C */ SpriteDataI3* pAnimState; // the sprite's animation state record
    /* 0x80 */ s16 field_0x80;
    /* 0x82 */ s16 field_0x82;
    /* 0x84 */ s16 groundY;
    /* 0x86 */ u8 unk86[0x2];
    /* 0x88 */ u8 unk88[0x16];
    /* 0x9E */ s16 animScriptWaitTimer;
    /* 0xA0 */ SVEC targetPosition;
    /* 0xA6 */ u8 unkA6[0x2];
    /* 0xA8 */ u32 flags_0xA8;
    /* 0xAC */ BattleActorFlagWord flags_0xAC;
    /* 0xB0 */ s8 animId;
    /* 0xB1 */ u8 unkB1[0x3];
} BattleActorSprite; // Size: 0xB4

// The model position a per-slot record points at, copied into the actor's own
// position by BattleActorSyncPositionFromModel.
typedef struct {
    /* 0x00 */ u8 unk0[0x5C];
    /* 0x5C */ s32 x;
    /* 0x60 */ s32 y;
    /* 0x64 */ s32 z;
} BattleModelPosition; // Size: 0x68

typedef struct {
    /* 0x0 */ u8 unk0[0x4];
    /* 0x4 */ BattleModelPosition* pModelPosition;
} BattleSlotRecord; // Size: 0x8

// The texture coordinate pair a sprite animation state carries at +0xE; retail
// copies both halves with one unaligned word move.
typedef struct {
    /* 0x0 */ s16 texX;
    /* 0x2 */ s16 texY;
} SpriteTexCoordPair; // Size: 0x4

// What BattleStateWork.slotEffects points at: an object whose +0xC entry retail calls with
// the object itself while the slot is being released, right before the work lists drop it.
typedef struct BattleSlotResource {
    /* 0x00 */ u8 unk0[0xC];
    /* 0x0C */ void (*pOnFree)(struct BattleSlotResource* pSelf);
} BattleSlotResource; // Size: 0x10

extern BattleSlotRecord* g_BattleActors[];

// Retail's call sites hand this the sprite; the callback body ignores it.
void BattleApplyStateStep();
extern s32 BattlePlayNewDeathAnimations(void);
extern void SpriteSetFieldB0(SpriteData* pSprite, u16 arg1);
extern void SpriteSetSpecialAnimFile(SpriteData* pSprite, void* pAnimFile);
extern s32 SpriteAnimPackageTestFlag8000(void* pFrames);
extern s32 BattleLoadSoundSeds(void);
extern void BattleSetActorTargetFromPathPosition(SpriteData* pSprite);
extern u8 g_BattleSedsLoaded;
extern void* g_BattleActorArchiveBuffer;
extern s16 g_BattleSlotSoundPlayedMask;
extern s16 g_BattleActorStageFileFirst[]; // per actor slot mode: the first frame of its animation range
extern s16 g_BattleActorStageFileEnd[]; // and one past its last frame

extern void SpriteSetScale(BattleActorSprite* pSprite, s16 scale);
extern void SpriteInitFromAnimFileWithClut(BattleActorSprite* pSprite, void* pAnimFile, s16 arg2,
                                           s16 arg3, s16 arg4, s16 arg5, s16 arg6, s32 arg7);
extern AnimTask* WorkListsAddTasks(u32 allocSize, void* pData, void* pTimerCallback,
                                  void* pWorkCallback, void* pOnFreeCallback);
extern void AnimScriptTick(BattleActorSprite* pSprite);
extern void SpriteApplyMovementStep(BattleActorSprite* pSprite);
extern void SpritePlayAnimation(BattleActorSprite* pSprite, s32 arg1);
void BattleActorTickAnimScript(AnimTask* pTask);
void BattleActorDrawProjected(AnimTask* pTask);
void BattleFreeActorAnimTask(void* pArg);
extern void SpriteSetDirection(BattleActorSprite* pSprite, s16 arg1);
extern void SpriteApplyVerticalStep(BattleActorSprite* pSprite);
extern s16 BattleAngleToPoint(BattleActorSprite *p0, BattleActorSprite *p1);
extern void func_800223B0(BattleActorSprite* pSprite, s16 arg1);
extern void BattleSetStateStep(s32 arg0);
extern void BattleRemoveOtherPartyActors(s32 arg0);
extern void BattleFaceActorsTowardEachOther(BattleActorSprite* p0, BattleActorSprite* p1);
extern void WorkListsRemoveEntriesForData(void* pTask);
extern void SpriteAnimFrameListRemove(void* pPayload);
extern void WorkListRemoveTask(void* pTask);
extern void TimerWorkListRemoveTask(void* pTask);
extern s32 BattleFindGroundTriangle(s16* pVec, s32 arg1, s32 arg2);
extern s32 BattleFindTriangleContainingPoint(SVECTOR *pPoint);
extern s32 BattleProjectPointOntoIndexedTriangle(s32 arg0, s32 index, s32 arg2);
extern void SpriteDrawFrame(BattleActorSprite* pSprite, u_long* pOT);
extern void* BattleFindAnimationTask(void* pArg0, s32 arg1, s32 arg2);
extern s32 g_NumFlaggedTimerWorkListEntries;
extern u8 g_FlagTimerWorkListAdds;
extern void BattleWaitAndFreeActorBuffers(void);
extern void BattleUnloadActorArchive(void);
extern void BattleLoadSoundWdsFile(void);
extern void BattleSetCameraPitch(s16 value);
extern void BattleLoadActorArchiveFile(BattleActorSprite* pSprite);
extern SpriteData* BattleSetCurrentActorSprite(s32 actorIndex);
extern void BattleCollectRowActorsAndLinkTarget(BattleActorSprite* pSprite);
extern void BattleFrameCameraOnSlots(u32 actorMask);
extern void BattleLoadArchiveEntryFile(void);
extern void BattleRunCommandRow(BattleActorSprite* pSprite);
extern void SpriteSetCallback(BattleActorSprite* pSprite, void* pCallback);
extern void BattleSetSpriteTemplate(void* pArg);
extern void BattleActorLoadStageFileDuringAnim(s32 arg0, BattleActorSprite* pSprite);
extern void BattleRequestStageActorAnim(SpriteData *pSprite);
extern void BattleFocusCameraOnSlots(s32 slotMask);
extern void BattleShowTextSlot(u8 arg0);
extern void BattleHideTextSlot(u8 arg0);
extern void BattleWaitArchiveSync(void);
extern void BattleSetActorPrimaryCommand(s32 arg0, u16 arg1);
extern void BattleSwapActorSlots(s32 arg0, s32 arg1);
extern void BattleQueueActorCommandOnTempStack(s32 arg0, s32 arg1, s32 arg2);
extern void BattleApplyCommandRowSetup(SpriteData* pSprite, s32 code);
extern u16 g_BattleQueuedStageFileIndex;

void BattlePrepareCommandRow(void) {
    BattleActorSprite* pSprite;
    BattleActorSprite* pTarget;
    s32 slot;
    u16 mask;
    s32 x;
    s32 z;
    u16* pStates;

    BattleSetCurrentActorSprite(g_BattleStateWork.commands[g_BattleCommandRowIndex].actorSlot);
    pSprite = (BattleActorSprite*)g_BattleState->pCurSprite;
    BattleCollectRowActorsAndLinkTarget(pSprite);
    if (g_BattleStateWork.queuedCommandsRunning != 0) {
        pTarget = pSprite->pTargetEntitySprite;
        pTarget->flags_0xAC.flags |= 0x40;
        pSprite->flags_0xAC.flags |= 0x40;
        BattleFaceActorsTowardEachOther(pSprite, pTarget);
        pTarget = pSprite->pTargetEntitySprite;
        mask = (1 << SPRITE_SLOT(pSprite)) | (1 << SPRITE_SLOT(pTarget));
        BattleFrameCameraOnSlots(mask);
        slot = SPRITE_SLOT(pTarget);
        x = pTarget->position.parts.xWhole;
        if ((s16)x != g_BattleStateWork.slots[slot].x || pTarget->position.parts.zWhole != g_BattleStateWork.slots[slot].z) {
            if ((s16)x < g_BattleStateWork.slots[slot].x) {
                pSprite->targetPosition.x = x - 0x50;
            } else {
                pSprite->targetPosition.x = x + 0x50;
            }
        } else if (pSprite->position.parts.xWhole < (s16)x) {
            pSprite->targetPosition.x = x - 0x50;
        } else {
            pSprite->targetPosition.x = x + 0x50;
        }
        z = pTarget->position.parts.zWhole;
        pSprite->targetPosition.y = 0;
        pSprite->targetPosition.z = z;
        BattleFrameCameraOnSlots(mask);
        g_BattleCameraEye[0] = g_BattleCameraWantedEye[0];
        g_BattleCameraEye[1] = g_BattleCameraWantedEye[1];
        g_BattleCameraEye[2] = g_BattleCameraWantedEye[2];
        pStates = g_BattleCameraWantedEye + 4;
        g_BattleCameraLookAt[0] = pStates[0];
        g_BattleCameraLookAt[1] = pStates[1];
        g_BattleCameraLookAt[2] = pStates[2];
        BattleFaceActorsTowardEachOther(pSprite, pTarget);
    }
    BattleLoadArchiveEntryFile();
    BattleRunCommandRow(pSprite);
}

void BattleIncrementStateTimer(void) {
    BattleState* pState = g_BattleState;

    if (pState != NULL) {
        ++pState->timer;
    }
}

// Each arm takes the state block's address into a local of its own; one local shared by the
// arms, or none, moves the base and index registers. `s32 id` makes the 0xF5/0xF4 arms' shift
// `sra`, and the (u8) casts make the 0xFA/0xF8 arms read the parameter with `lbu`.
void BattleApplyCommandRowSetup(SpriteData* pSprite, s32 code) {
    s32 id;

    switch (code) {
        case BATTLE_COMMAND_ID_SET_SLOT_FLAG: {
            BattleStateWork* pWork;

            g_BattleState->pendingAction = 1;
            SpriteSetCallback(pSprite, 0);
            pWork = &g_BattleStateWork;
            BattleShowTextSlot((u8)pWork->commands[g_BattleCommandRowIndex].param);
            break;
        }
        case BATTLE_COMMAND_ID_CLEAR_SLOT_FLAG: {
            BattleStateWork* pWork;

            g_BattleState->pendingAction = 1;
            SpriteSetCallback(pSprite, 0);
            pWork = &g_BattleStateWork;
            BattleHideTextSlot((u8)pWork->commands[g_BattleCommandRowIndex].param);
            break;
        }
        case BATTLE_COMMAND_ID_ROW_WAIT_TIMER: {
            BattleStateWork* pWork;

            g_BattleState->pendingAction = 1;
            SpriteSetCallback(pSprite, 0);
            pWork = &g_BattleStateWork;
            g_BattleCommandRowWaitTimer = pWork->commands[g_BattleCommandRowIndex].param;
            break;
        }
        case BATTLE_COMMAND_ID_ROW_ANIM_QUEUE: {
            BattleStateWork* pWork;

            BattleSetSpriteTemplate(pSprite);
            pWork = &g_BattleStateWork;
            id = pWork->commands[g_BattleCommandRowIndex].param;
            g_BattleActorAnimationIndex = (id >> 9) & 0x3F;
            ((BattleActorSprite *)pSprite)->flags_0xAC.bytes.animId = 0x11;
            BattleActorLoadStageFileDuringAnim(id & 0x1FF, pSprite);
            BattleRequestStageActorAnim((SpriteData *)pSprite);
            SpritePlayAnimation(pSprite, 0x13);
            g_BattleCommandQueuedAfterStageAnim = 1;
            break;
        }
        case BATTLE_COMMAND_ID_ROW_ANIM: {
            BattleStateWork* pWork;

            BattleSetSpriteTemplate(pSprite);
            pWork = &g_BattleStateWork;
            id = pWork->commands[g_BattleCommandRowIndex].param;
            g_BattleActorAnimationIndex = (id >> 9) & 0x3F;
            ((BattleActorSprite *)pSprite)->flags_0xAC.bytes.animId = 0x11;
            BattleActorLoadStageFileDuringAnim(id & 0x1FF, pSprite);
            break;
        }
        case BATTLE_COMMAND_ID_START_ANIM_TASK: {
            BattleStateWork* pWork;

            pWork = &g_BattleStateWork;
            BattleFocusCameraOnSlots(pWork->commands[g_BattleCommandRowIndex].slotMask);
            break;
        }
        case BATTLE_COMMAND_ID_SLOT: {
            BattleStateWork* pWork;

            g_BattleState->pendingAction = 1;
            pWork = &g_BattleStateWork;
            g_BattleActorSlotDoneMask |= pWork->commands[g_BattleCommandRowIndex].param;
            break;
        }
    }
}

void BattleRunCommandRow(BattleActorSprite* pSprite) {
    BattleActorSprite* pTarget;
    SpriteData* pSlotSprite;
    SpriteDataI1* pSpriteBase;
    void* pBlock;
    s32 code;
    s32 index;
    s32 frames;
    s32 mode;
    s32 animId;

    if (*(s16*)&g_BattleCommandRowWaitTimer != 0) {
        g_BattleCommandRowWaitTimer = g_BattleCommandRowWaitTimer - 1;
        return;
    }
    code = g_BattleStateWork.commands[g_BattleCommandRowIndex].command;
    switch (code) {
        case BATTLE_COMMAND_ID_SLOT:
        case BATTLE_COMMAND_ID_ROW_ANIM:
        case BATTLE_COMMAND_ID_ROW_ANIM_QUEUE:
        case BATTLE_COMMAND_ID_START_ANIM_TASK:
        case BATTLE_COMMAND_ID_ROW_WAIT_TIMER:
        case BATTLE_COMMAND_ID_CLEAR_SLOT_FLAG:
        case BATTLE_COMMAND_ID_SET_SLOT_FLAG:
            BattleApplyCommandRowSetup((SpriteData*)pSprite, code);
            g_BattleCommandRowIndex += 1;
            return;
        case 0xF9:
            SpritePlayAnimation(pSprite, 5);
            BattleFocusCameraOnSlots(0);
            return;
        case 0xFF:
            SpriteSetCallback(pSprite, NULL);
            g_BattleState->pendingAction = 1;
            if (BattlePlayNewDeathAnimations() == 0) {
                if (((SpriteSlotView*)pSprite)->unkA8_28 != 0) {
                    return;
                }
                if (g_BattleStateWork.slots[SPRITE_SLOT(pSprite)].flags != 0) {
                    return;
                }
                SpritePlayAnimation(pSprite, pSprite->animId);
                return;
            }
            // falls through to the 0xFE arm
        case 0xFE:
            g_BattleState->pendingAction = 0;
            pSprite = (BattleActorSprite*)BattleSetCurrentActorSprite(g_BattleState->initialActorIndex);
            BattleCollectRowActorsAndLinkTarget(pSprite);
            SpriteSetCallback(pSprite, BattleApplyStateStep);
            BattleSetStateStep(5);
            if (pSprite->position.parts.xWhole ==
                    g_BattleStateWork.slots[g_BattleState->actorIndex].x &&
                pSprite->position.parts.zWhole ==
                    g_BattleStateWork.slots[g_BattleState->actorIndex].z) {
                BattleApplyStateStep(pSprite);
                return;
            }
            pSprite->targetPosition.x = g_BattleStateWork.slots[g_BattleState->actorIndex].x;
            pSprite->targetPosition.z = g_BattleStateWork.slots[g_BattleState->actorIndex].z;
            pSprite->targetPosition.y = 0;
            SpritePlayAnimation(pSprite, 4);
            return;
        case 0xFD:
            g_BattleState->pendingAction = 1;
            if (g_BattleStateWork.commands[g_BattleCommandRowIndex].param == 0) {
                g_BattleState->pendingAction = 0;
                BattleSetActorTargetFromPathPosition((SpriteData*)pSprite);
                SpriteSetCallback(pSprite, BattleApplyStateStep);
            }
            g_BattleCommandRowIndex += 1;
            return;
        case 0xFC:
            g_BattleState->pendingAction = 1;
            SpriteSetCallback(pSprite, NULL);
            SpriteSetFieldB0((SpriteData*)pSprite, g_BattleStateWork.commands[g_BattleCommandRowIndex].param);
            g_BattleCommandRowIndex += 1;
            return;
        case 0xFB:
            g_BattleState->pendingAction = 1;
            SpriteSetCallback(pSprite, NULL);
            index = g_BattleStateWork.commands[g_BattleCommandRowIndex].param;
            pSlotSprite = g_BattleStateWork.slotSprites[index];
            pSprite->pVramData = pSlotSprite->pVramData;
            *(SpriteTexCoordPair*)&pSprite->pAnimState->texX =
                *(SpriteTexCoordPair*)&((SpriteDataI3*)pSlotSprite->field_0x7C)->texX;
            pSprite->flags |= 0x40000000;
            HeapFree(pSprite->pBase->pFramesData);
            pBlock = HeapAlloc(HeapGetNextBlockHeader(pSlotSprite->pBase->pFramesData), 0);
            pSpriteBase = pSprite->pBase;
            pSpriteBase->pFramesData = pBlock;
            pSpriteBase->pCurRenderFramesData = pBlock;
            g_BattleCommandRowIndex += 1;
            return;
        default:
            pTarget = pSprite->pTargetEntitySprite;
            g_BattleSlotSoundPlayedMask = 0;
            BattleSetSpriteTemplate(pSprite);
            SpriteSetCallback(pSprite, BattleApplyStateStep);
            pSprite->pAnimState->field_0x8 =
                g_BattleStateWork.commands[g_BattleCommandRowIndex].kinds[SPRITE_SLOT(pTarget)];
            if (SpriteAnimPackageTestFlag8000(((SpriteAnimPackage*)pSprite->pVramData)->pFrames) == 0) {
                if (code >= 0x10) {
                    frames = code - 0x10;
                    mode = g_BattleStateWork.slots[SPRITE_SLOT(pSprite)].actorId;
                    frames += g_BattleActorStageFileFirst[mode];
                    if (frames < g_BattleActorStageFileEnd[mode]) {
                        pSprite->flags_0xAC.bytes.animId = 0x1C;
                    } else {
                        pSprite->flags_0xAC.bytes.animId = 0x11;
                    }
                    BattleActorLoadStageFileDuringAnim(frames, pSprite);
                    BattleRequestStageActorAnim((SpriteData *)pSprite);
                } else {
                    animId = code;
                    if (g_BattleSedsLoaded == 0) {
                        if (g_BattleActorArchiveBuffer != NULL) {
                            BattleWaitArchiveSync();
                            pSprite->pSedsFile = BattleLoadSoundSeds();
                            SpriteSetSpecialAnimFile((SpriteData*)pSprite, g_BattleActorArchiveBuffer);
                        }
                    }
                    if (g_BattleState->initialActorIndex == SPRITE_SLOT(pSprite)) {
                        animId = ~animId;
                        SpritePlayAnimation(pSprite, animId);
                    } else {
                        SpritePlayAnimation(pSprite, animId);
                    }
                }
            } else {
                SpritePlayAnimation(pSprite, code);
                BattleFrameCameraOnSlots((1 << SPRITE_SLOT(pSprite)) |
                              (1 << SPRITE_SLOT(pSprite->pTargetEntitySprite)));
            }
            g_BattleState->pendingAction = 0;
            g_BattleCommandRowIndex += 1;
            return;
    }
}

void BattleApplyStateStep(void) {
    g_BattleState->pendingAction = 1;
    g_BattleState->pendingStep = g_BattleState->stateStep;
}
void BattleFaceActorsTowardEachOther(BattleActorSprite* pFirst, BattleActorSprite* pSecond) {
    if (pFirst == pSecond) {
        return;
    }
    func_800223B0(pFirst, BattleAngleToPoint(pFirst, pSecond));
    SpriteSetDirection(pFirst, BattleAngleToPoint(pFirst, pSecond));
    if (pSecond->flags_0xAC.bytes.animId != 0x15) {
        func_800223B0(pSecond, BattleAngleToPoint(pSecond, pFirst));
        SpriteSetDirection(pSecond, BattleAngleToPoint(pSecond, pFirst));
    }
}
void BattleActorSnapToTargetAndFace(BattleActorSprite* pSprite, BattleActorSprite* pTarget) {
    pSprite->position.value.x = pSprite->targetPosition.x << 16;
    pSprite->position.value.z = pSprite->targetPosition.z << 16;
    g_BattleState->pendingAction = 1;
    BattleSetStateStep(4);
    SpritePlayAnimation(pSprite, pSprite->animId);
    BattleFaceActorsTowardEachOther(pSprite, pTarget);
}

void BattleRunGearCommandRow(void) {
    BattleActorSprite* pSprite;
    SpriteData* pCurSprite;
    s32 index;
    u8 code;
    s32 param;

    if (*(s16*)&g_BattleCommandRowWaitTimer != 0) {
        g_BattleCommandRowWaitTimer = g_BattleCommandRowWaitTimer - 1;
        return;
    }
    BattleLoadArchiveEntryFile();
    index = g_BattleStateWork.commands[g_BattleCommandRowIndex].actorSlot;
    BattleSetCurrentActorSprite(index);
    pCurSprite = g_BattleState->pCurSprite;
    BattleCollectRowActorsAndLinkTarget((BattleActorSprite*)pCurSprite);
    index = g_BattleState->actorIndex;
    pSprite = (BattleActorSprite*)g_BattleStateWork.slotSprites[index];
    code = g_BattleStateWork.commands[g_BattleCommandRowIndex].command;
    BattleSetStateStep(8);
    if (g_BattleState->commandUnhandled != 0) {
        g_BattleStateWork.unkA73 = 0;
    }
    g_BattleState->commandUnhandled = 0;
    switch (code) {
        case 0xFF:
            BattleSetStateStep(9);
            break;
        case 0xFE:
            BattleWaitArchiveSync();
            BattleQueueActorCommandOnTempStack(g_BattleState->initialActorIndex,
                          g_BattleStateWork.commands[g_BattleCommandRowIndex].slotMask, 4);
            BattleSetStateStep(0xA);
            break;
        case 0xFC:
            BattleSetActorPrimaryCommand(index,
                                        g_BattleStateWork.commands[g_BattleCommandRowIndex].param);
            BattleSetStateStep(9);
            g_BattleCommandRowIndex++;
            break;
        case 0xFD:
            g_BattleCommandRowIndex++;
            BattleQueueActorCommandOnTempStack(index, g_BattleStateWork.commands[g_BattleCommandRowIndex - 1].slotMask, 2);
            break;
        case BATTLE_COMMAND_ID_SLOT:
        case BATTLE_COMMAND_ID_ROW_ANIM_QUEUE:
        case BATTLE_COMMAND_ID_START_ANIM_TASK:
        case BATTLE_COMMAND_ID_ROW_WAIT_TIMER:
        case BATTLE_COMMAND_ID_CLEAR_SLOT_FLAG:
        case BATTLE_COMMAND_ID_SET_SLOT_FLAG:
            BattleApplyCommandRowSetup((SpriteData*)pSprite, code);
            BattleSetStateStep(9);
            g_BattleCommandRowIndex++;
            break;
        case 0xFB:
            BattleSetStateStep(9);
            BattleSwapActorSlots(SPRITE_SLOT(pSprite),
                                 g_BattleStateWork.commands[g_BattleCommandRowIndex].param);
            g_BattleCommandRowIndex++;
            break;
        case BATTLE_COMMAND_ID_ROW_ANIM:
            BattleSetStateStep(9);
            g_BattleCommandRowIndex++;
            param = g_BattleStateWork.commands[g_BattleCommandRowIndex - 1].param;
            g_BattleActorAnimationIndex = (param >> 9) & 0x3F;
            g_BattleQueuedStageFileIndex = param & 0x1FF;
            break;
        default:
            g_BattleState->commandUnhandled = 1;
            BattleSetSpriteTemplate(pSprite);
            g_BattleCommandRowIndex++;
            BattleQueueActorCommandOnTempStack(index, g_BattleStateWork.commands[g_BattleCommandRowIndex - 1].slotMask, code);
            break;
    }
}

extern s32 g_BattleStateStepRunning;
extern s32 g_BattleStageActorAnimPending;
extern BattleActorSprite* g_BattleActorList;
extern u8 g_BattleActorSlotMode;
extern u8 g_BattleAnimScriptHalted;
extern s32 BattleStartStageActorAnimation(void);
extern s32 BattleComputeVectorDistance2D(DVECTOR vec0, DVECTOR vec1);
extern void BattleStepActorAlongPath(BattleActorSprite* pActor, BattleActorSprite* pTarget);
extern s32 BattleIsNumberSpriteTaskActive(void);
extern void BattleTearDownState(void);
extern void BattleReloadGearActorSlots(void);
extern void BattleActorSetFacingFromSideFlag(s32 index);
extern void BattleRunFrame(void);

void BattleUpdateStateStep(BattleState* pState) {
    BattleActorSprite* pSprite;
    BattleActorSprite* pTarget;
    BattleActorSprite* pActor;
    DVECTOR position;
    DVECTOR target;
    DVECTOR pathTarget;
    s32 distance;
    s32 rowIndex;

    if (g_BattleStateStepRunning != 0) {
        return;
    }
    g_BattleStateStepRunning = 1;
    pSprite = (BattleActorSprite*)pState->pCurSprite;
    g_BattleState = pState;
    pTarget = pState->pTargetSprite;
    if (g_BattleStageActorAnimPending != 0) {
        g_BattleStageActorAnimPending = 0;
        if ((BattleStartStageActorAnimation() & 0xFF) != 0) {
            SpriteSetCallback(pSprite, BattleApplyStateStep);
        } else {
            s32 index;

            index = SPRITE_SLOT(pSprite);
            if (index < MAX_PARTY_MEMBERS) {
                if (g_BattleCommandQueuedAfterStageAnim != 0) {
                    SpritePlayAnimation(pSprite, 0x13);
                } else {
                    SpritePlayAnimation(pSprite, 0x12);
                }
                g_BattleCommandQueuedAfterStageAnim = 0;
            }
            if (pSprite->unk48 != 0) {
                BattleSetStateStep(7);
            }
        }
    }
    if (g_BattleState->timer != 0) {
        BattleRunGearCommandRow();
        --g_BattleState->timer;
    }
    if (g_BattleState->pendingStep != 0) {
        switch (g_BattleState->pendingStep) {
            case 4: {
                s32 index;

                pActor = g_BattleActorList;
                index = SPRITE_SLOT(pActor);
                if (index < MAX_PARTY_MEMBERS && g_BattleStateWork.slots[index].isGear == 0 &&
                    g_BattleStateWork.commands[rowIndex = g_BattleCommandRowIndex - 1].kinds[index] == 7) {
                    BattleSetSpriteTemplate(pActor);
                    SpritePlayAnimation(pActor, 0x1B);
                    while (pActor->flags_0xAC.bytes.animId == 0x1B) {
                        BattleRunFrame();
                    }
                }
                break;
            }
            case 6:
                BattleStepActorAlongPath(pSprite, pSprite->pTargetEntitySprite);
                break;
            case 2:
                BattleActorSnapToTargetAndFace(pSprite, pSprite->pTargetEntitySprite);
                break;
            case 5: {
                s32 index;

                index = SPRITE_SLOT(pSprite);
                if (g_BattleStateWork.slots[index].flags == 0) {
                    SpritePlayAnimation(pSprite, pSprite->animId);
                }
                BattleActorSetFacingFromSideFlag(g_BattleState->actorIndex);
                BattleSetStateStep(0xA);
                break;
            }
        }
        g_BattleState->pendingStep = 0;
    }
    switch (*(s32*)&g_BattleState->stateStep) {
        case 7:
            if (g_NumFlaggedTimerWorkListEntries == BattleIsNumberSpriteTaskActive()) {
                BattleSetStateStep(4);
                g_BattleState->pendingAction = 1;
                BattleLoadArchiveEntryFile();
            }
            break;
        case 10:
            if (g_NumFlaggedTimerWorkListEntries == BattleIsNumberSpriteTaskActive()) {
                BattleTearDownState();
            }
            break;
        case 9:
            BattleRunGearCommandRow();
            break;
        case 8:
            if (g_BattleActorSlotMode != 0 &&
                g_NumFlaggedTimerWorkListEntries == BattleIsNumberSpriteTaskActive()) {
                if (g_BattleAnimScriptHalted == 0) {
                    break;
                }
                if (g_BattleActorSlotMode == 1) {
                    ++g_BattleState->timer;
                }
                BattleReloadGearActorSlots();
            }
            break;
        case 2: {
            s32 x;
            s32 z;

            x = pSprite->position.parts.xWhole;
            position.vx = x;
            z = pSprite->position.parts.zWhole;
            position.vy = z;
            target.vx = pSprite->targetPosition.x;
            target.vy = pSprite->targetPosition.z;
            distance = BattleComputeVectorDistance2D(position, target);
            if (g_BattleState->targetDistance < distance) {
                BattleActorSnapToTargetAndFace(pSprite, pTarget);
            } else {
                g_BattleState->targetDistance = distance;
            }
            break;
        }
        case 6: {
            s32 x;
            s32 z;

            x = pSprite->position.parts.xWhole;
            position.vx = x;
            z = pSprite->position.parts.zWhole;
            position.vy = z;
            pathTarget.vx = pSprite->targetPosition.x;
            pathTarget.vy = pSprite->targetPosition.z;
            distance = BattleComputeVectorDistance2D(position, pathTarget);
            if (g_BattleState->targetDistance < distance) {
                BattleStepActorAlongPath(pSprite, pTarget);
            } else {
                g_BattleState->targetDistance = distance;
            }
            break;
        }
        case 4:
            if (g_BattleState->pendingAction != 0) {
                BattlePrepareCommandRow();
            }
            break;
    }
    g_BattleStateStepRunning = 0;
}


void BattleLoadActorSlotAnimation(s32 index) {
    SpriteData* pSprite;
    BattleStateWork* pWork;

    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 0;
    BattleWaitAndFreeActorBuffers();
    pWork = &g_BattleStateWork;
    if (pWork->slots[index].isGear != 0) {
        BattleUnloadActorArchive();
        BattleLoadSoundWdsFile();
    } else if (index < MAX_PARTY_MEMBERS) {
        pSprite = pWork->slotSprites[index];
        if (pSprite != NULL) {
            BattleLoadActorArchiveFile(pSprite);
        }
    } else {
        BattleUnloadActorArchive();
    }
    BattleSetCameraPitch(0xC0);
}
void BattleActorSetStepFromAngle(BattleActorSprite* pSprite, s16 angle) {
    s32 scale = pSprite->moveSpeed >> 3;

    pSprite->direction = angle;
    pSprite->step.x = ((rsin(angle) >> 1) * scale) >> 8;
    pSprite->step.z = -(((rcos(pSprite->direction) >> 1) * scale)) >> 8;
}
void BattleActorStartJumpToTarget(BattleActorSprite* pSprite) {
    VECTOR diff;
    SVECTOR vec;
    u8 out[0x10];
    s32 index;
    s32 len;
    s32 dy;
    s32 angle;

    SpriteSetSVec(&vec, pSprite->targetPosition.x, pSprite->targetPosition.y, pSprite->targetPosition.z);
    index = BattleFindGroundTriangle((s16*)&vec, pSprite->field_0x78, 4);
    if (index < 0) {
        index = BattleFindTriangleContainingPoint(&vec);
    }
    BattleProjectPointOntoIndexedTriangle((s16*)&vec, index, out);
    if (vec.vy > pSprite->targetPosition.y) {
        vec.vy = pSprite->targetPosition.y;
    }
    dy = ((vec.vy << 16) - pSprite->position.value.y) >> 16;
    diff.vx = pSprite->targetPosition.x - pSprite->position.parts.xWhole;
    diff.vz = pSprite->targetPosition.z - pSprite->position.parts.zWhole;
    angle = -ratan2(diff.vz, diff.vx);
    Square0(&diff, &diff);
    len = SquareRoot0(diff.vx + diff.vz);
    pSprite->step.y = ((-(s32)pSprite->gravity * len) << 4) / (pSprite->moveSpeed >> 11) +
                      (pSprite->moveSpeed * dy) / len;
    BattleActorSetStepFromAngle(pSprite, angle);
}
void BattleActorUpdateFallMotion(BattleActorSprite* pSprite) {
    VECTOR diff;
    SVECTOR vec;
    u8 out[0x10];
    s32 index;
    s32 divisor;
    s32 angle;
    s32 len;
    s32 num;

    divisor = -((pSprite->step.y << 1) / (s32)pSprite->gravity);
    pSprite->position.value.x &= 0xFFFF0000;
    pSprite->position.value.y &= 0xFFFF0000;
    pSprite->position.value.z &= 0xFFFF0000;
    diff.vx = pSprite->targetPosition.x - pSprite->position.parts.xWhole;
    diff.vz = pSprite->targetPosition.z - pSprite->position.parts.zWhole;
    diff.vy = 0;
    angle = -ratan2(diff.vz, diff.vx);
    Square0(&diff, &diff);
    len = SquareRoot0(diff.vx + diff.vz);
    if (divisor != 0) {
        pSprite->moveSpeed = (len << 16) / divisor;
    } else {
        pSprite->moveSpeed = 0;
    }
    SpriteSetSVec(&vec, pSprite->targetPosition.x, pSprite->targetPosition.y, pSprite->targetPosition.z);
    index = BattleFindGroundTriangle((s16*)&vec, pSprite->field_0x78, 4);
    if (index < 0) {
        index = BattleFindTriangleContainingPoint(&vec);
    }
    BattleProjectPointOntoIndexedTriangle((s16*)&vec, index, out);
    if (vec.vy > pSprite->targetPosition.y) {
        vec.vy = pSprite->targetPosition.y;
    }
    num = (vec.vy << 16) - pSprite->position.value.y;
    if (divisor != 0) {
        pSprite->step.y += num / divisor;
    }
    BattleActorSetStepFromAngle(pSprite, angle);
    SpriteApplyVerticalStep(pSprite);
}
void BattleActorUpdateGroundHeightAndTriangle(BattleActorSprite* pSprite) {
    s16 vec[3];
    u8 out[0x10];
    s32 coord;
    s32 index;

    coord = pSprite->position.parts.xWhole;
    vec[0] = coord;
    coord = pSprite->position.parts.yWhole;
    vec[1] = coord;
    coord = pSprite->position.parts.zWhole;
    vec[2] = coord;
    index = BattleFindGroundTriangle(vec, pSprite->field_0x78, 4);
    if (index < 0) {
        index = BattleFindTriangleContainingPoint(vec);
    }
    BattleProjectPointOntoIndexedTriangle(vec, index, out);
    pSprite->groundY = vec[1];
    pSprite->field_0x78 = index;
}
// The two unused slots keep the caller's argument area at retail's offsets.
AnimTask* BattleCreateAnimTask(void* pAnimFile, s16 clutX, s16 clutY, s16 texX, s16 texY, s16 unk5, s16 posX,
                        s16 posY, s16 posZ, s16 animId, u16 direction, s32 unused1, s32 unused2, s32 clut) {
    AnimTask* pTask;
    BattleActorSprite* pSprite;

    pTask = WorkListsAddTasks(sizeof(AnimTask), NULL, BattleActorTickAnimScript,
                              BattleActorDrawProjected, BattleFreeActorAnimTask);
    pSprite = (BattleActorSprite*)&pTask->spriteData;
    pTask->task1.pSpriteData = pSprite;
    pTask->task2.pSpriteData = pSprite;
    pTask->task2.unk0 = NULL;
    SpriteInitFromAnimFileWithClut(pSprite, pAnimFile, clutX, clutY, texX, texY, unk5, clut);
    pSprite->field_0x6C = pTask;
    pSprite->position.value.x = posX << 16;
    pSprite->position.value.y = posY << 16;
    pSprite->position.value.z = posZ << 16;
    pSprite->animId = animId;
    pSprite->flags |= 4;
    pSprite->direction = direction;
    SpriteSetScale(pSprite, 0x2000);
    pSprite->field_0x82 = 0x2000;
    pSprite->field_0x78 = 0;
    SpritePlayAnimation(pSprite, animId);
    return pTask;
}
// RotTransPers output block; the tail is unused but reproduces retail's 0x40 frame.
typedef struct {
    s32 sxy;
    s32 flag;
    s32 pad[4];
} RotTransPersOut;

void BattleActorDrawProjected(AnimTask* pTask) {
    BattleActorSprite* pSprite;
    SVECTOR vec;
    s32 coord;
    s32 otz;
    RotTransPersOut out;

    if (g_BattleActorSpritesSuspended != 0) {
        return;
    }
    pSprite = pTask->task1.pSpriteData;
    coord = pSprite->position.parts.xWhole;
    vec.vx = coord;
    coord = pSprite->position.parts.yWhole;
    vec.vy = coord;
    coord = pSprite->position.parts.zWhole;
    vec.vz = coord;
    SetRotMatrix(&g_BattleViewMatrix);
    SetTransMatrix(&g_BattleViewMatrix);
    otz = (RotTransPers(&vec, &out.sxy, (u_long*)&out.sxy, &out.flag) >> g_GfxOTDepthShift) +
          pSprite->field_0x30;
    if (out.flag & 0x8000) {
        otz = 0;
    }
    pSprite->field_0x2e = otz;
    if ((u32)(otz - 1) < 0xFFF) {
        SpriteDrawFrame(pSprite, g_GfxCurOT + otz);
    }
}

void BattleFreeActorAnimTask(void* pArg) {
    AnimTask* pTask = pArg;
    SpriteData* pSprite;
    void* pBlock;

    pSprite = &pTask->spriteData;
    pBlock = pSprite->pBase->pFramesData;
    if (pBlock != NULL) {
        HeapFree(pBlock);
    }
    WorkListsRemoveEntriesForData(pTask);
    SpriteAnimFrameListRemove(pSprite);
    WorkListRemoveTask(&pTask->task2);
    TimerWorkListRemoveTask(pTask);
    HeapFree(pTask);
}

void BattleActorTickAnimScript(AnimTask* pTask) {
    BattleActorSprite* pSprite = pTask->task1.pSpriteData;

    if (g_BattleActorSpritesSuspended == 0) {
        AnimScriptTick(pSprite);
        SpriteApplyMovementStep(pSprite);
        if ((pSprite->flags_0xAC.flags >> 6) & 1) {
            AnimScriptTick(pSprite);
            SpriteApplyMovementStep(pSprite);
        }
    }
}
void BattleSpriteProjectToScreen(s32 index, s16* pScreenX, s16* pScreenY, s16* pDepth, s16* pBoxLeft, s16* pBoxWidth, s16* pHalfBoxLeft) {
    BattleStateWork* pWork = &g_BattleStateWork;
    s32 vx;
    s32 vy;
    s32 vz;
    BattleActorSprite* pSprite;
    SVECTOR vec;
    u16 sxy[2];
    s32 flag;

    pSprite = (BattleActorSprite*)pWork->slotSprites[index];
    vx = pSprite->position.parts.xWhole;
    vec.vx = vx;
    vy = pSprite->position.parts.yWhole;
    vec.vy = vy;
    vz = pSprite->position.parts.zWhole;
    vec.vz = vz;
    PushMatrix();
    SetRotMatrix(&g_BattleViewMatrix);
    SetTransMatrix(&g_BattleViewMatrix);
    *pDepth = RotTransPers(&vec, (long*)sxy, &flag, &flag) >> 4;
    *pScreenX = sxy[0];
    *pScreenY = sxy[1];
    *pBoxLeft = sxy[0] - 0x30;
    *pBoxWidth = 0x30;
    *pHalfBoxLeft = sxy[0] - 0x18;
    PopMatrix();
}
void BattleReleaseActorSlot(s32 index) {
    BattleStateWork* pWork = &g_BattleStateWork;
    BattleSlotResource* pResource;
    void* pBuffer;

    pResource = pWork->slotEffects[index];
    if (pResource == NULL) {
        return;
    }
    BattleFindAnimationTask(pResource, 0, 2);
    if (index < MAX_PARTY_MEMBERS) {
        pBuffer = pWork->partyBuffers[index].pBuffer;
        if (pBuffer != NULL) {
            HeapFree(pBuffer);
        }
        pWork->partyBuffers[index].pBuffer = NULL;
    }
    pResource->pOnFree(pResource);
    WorkListsRemoveEntriesForData(pResource);
    g_BattleStateWork.slotSprites[index] = NULL;
    g_BattleStateWork.slotEffects[index] = NULL;
}
void BattleActorSetFacingFromSideFlag(s32 index) {
    BattleStateWork* pWork = &g_BattleStateWork;
    SpriteData* pSprite;
    s32 direction;

    pSprite = pWork->slotSprites[index];
    if (((s8*)pSprite)[0xAF] == 0x15) {
        return;
    }
    direction = (pWork->slots[index].sideFlag != 0) << 11;
    func_800223B0(pSprite, direction);
    SpriteSetDirection(pSprite, direction);
}
void BattleNoOpCallback(void) {
}
extern s32 g_NumTimerWorkListEntries;
extern s32 g_BattlePendingActorTaskCount;
extern void BattleRunFrame(void);
extern void BattleQueueActorSlotTask(s32 index);

void BattleFinishActorAnimationAndReleaseSlot(s32 index) {
    s32 count;
    BattleStateWork* pWork;
    BattleActorSprite* pSprite;

    BattleFocusCameraOnSlots(1 << index);
    BattleFocusCameraOnSlots(0);
    count = g_NumTimerWorkListEntries;
    pWork = &g_BattleStateWork;
    pSprite = (BattleActorSprite*)pWork->slotSprites[index];
    BattleUnloadActorArchive();
    SpritePlayAnimation(pSprite, 0x16);
    while (pSprite->animScriptWaitTimer != 0) {
        if (pSprite->flags_0xAC.bytes.animId != 0x16) {
            break;
        }
        BattleRunFrame();
    }
    while (g_NumTimerWorkListEntries != count) {
        BattleRunFrame();
    }
    BattleReleaseActorSlot(index);
    BattleRunFrame();
    BattleRunFrame();
    BattleQueueActorSlotTask(index);
    while (g_BattlePendingActorTaskCount != 0) {
        BattleRunFrame();
    }
}
void BattleFreeModelActorSprites(s32 keepSlot) {
    BattleStateWork* pWork;
    s32 i;
    SpriteData* pSprite;
    BattleSlotResource* pResource;

    i = 0;
    do {
        pWork = &g_BattleStateWork;
        if (i != keepSlot) {
            pSprite = pWork->slotSprites[i];
            if (pSprite != NULL && pSprite->pDefaultAnimFile == NULL) {
                pResource = pSprite->field_0x6C;
                pResource->pOnFree(pResource);
                pWork->slotSprites[i] = NULL;
                pWork->slotEffects[i] = NULL;
            }
        }
        i++;
    } while (i != MAX_PARTY_MEMBERS);
    BattleRemoveOtherPartyActors(keepSlot);
}

void BattleActorSyncPositionFromModel(AnimTask* pTask) {
    BattleActorSprite* pSprite;
    BattleSlotRecord* pRecord;
    s32 index;
    u32 unused[2]; // unused: reproduces retail's 0x28 frame

    pSprite = pTask->task1.pSpriteData;
    index = SPRITE_SLOT(pSprite);
    pRecord = g_BattleActors[index];
    if (pRecord == NULL) {
        return;
    }
    if (pSprite->animScriptWaitTimer == 0) {
        pSprite->pSpriteBytecode = NULL;
    }
    if (pSprite->pSpriteBytecode != NULL) {
        AnimScriptTick(pSprite);
        SpriteApplyMovementStep(pSprite);
        if ((pSprite->flags_0xAC.flags >> 6) & 1) {
            AnimScriptTick(pSprite);
            SpriteApplyMovementStep(pSprite);
        }
    }
    pSprite->position.value.x = pRecord->pModelPosition->x << 16;
    pSprite->position.value.y = pRecord->pModelPosition->y << 16;
    pSprite->position.value.z = pRecord->pModelPosition->z << 16;
}

