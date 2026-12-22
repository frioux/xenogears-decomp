#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgte.h"

// The row command codes BattleApplyCommandRowSetup dispatches; each arm there is the whole of
// what its command does. BATTLE_COMMAND_ID_SLOT is the byte battle/main/misc15 names for the
// command it queues with a slot mask.
#define BATTLE_COMMAND_ID_SLOT 0xF3 // ORs the row's slot mask into g_BattleActorSlotDoneMask
#define BATTLE_COMMAND_ID_ROW_ANIM 0xF4 // plays the row's animation and waits out its frame count
#define BATTLE_COMMAND_ID_ROW_ANIM_QUEUE 0xF5 // the same, and queues the pending command to run after
#define BATTLE_COMMAND_ID_START_ANIM_TASK 0xF6 // hands the row's task id to BattleBeginAnimTask
#define BATTLE_COMMAND_ID_ROW_WAIT_TIMER 0xF7 // arms g_BattleCommandRowWaitTimer from the row
#define BATTLE_COMMAND_ID_CLEAR_SLOT_FLAG 0xF8 // BattleClearSlotFlagB4 with the row's argument
#define BATTLE_COMMAND_ID_SET_SLOT_FLAG 0xFA // BattleSetSlotFlagB4 with the row's argument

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
extern u8 D_800C3664;
extern u8 g_BattleStateWork[];
extern s32 g_BattleCommandRowIndex;
extern u16 g_BattleActorSlotDoneMask;
extern u16 g_BattleCommandRowWaitTimer;
extern u16 g_BattleActorAnimationIndex;
extern u8 D_800C3623;

// The per-slot vectors retail copies from 0x800D30A0 to 0x800D3354.
extern u16 g_BattleAnimGroupStates[];
extern u16 g_BattleSlotVectors[];
extern u16 g_BattleSlotVectorsB[];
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

// The 0x1C-byte per-slot records at the head of g_BattleStateWork.
typedef struct {
    /* 0x00 */ u8 unk0[0x6];
    /* 0x06 */ u8 mode; // actor slot mode: indexes the per-mode animation frame tables
    /* 0x07 */ u8 flags; // tested against 0 only; while set, the 0xFF state arm replays no animation
    /* 0x08 */ u8 inUse; // non-zero while the slot is claimed; every reader here tests it against 0
    /* 0x09 */ u8 unk9;
    /* 0x0A */ u8 sideFlag; // non-zero faces the sprite 0x800 (half a turn) instead of 0
    /* 0x0B */ u8 unkB[0x3];
    /* 0x0E */ u16 x; // whole x, compared with the actor's own
    /* 0x10 */ u16 z; // whole z, compared with the actor's own
    /* 0x12 */ u8 unk12[0xA];
} BattleActorSlot; // Size: 0x1C


// The 0x48-byte per-command working rows of g_BattleStateWork: the command code
// decides which state arm the frame loop runs and the parameter word carries the
// slot, animation or flag that arm works with.
typedef struct {
    /* 0x00 */ u16 unk0; // anim task id a command hands BattleBeginAnimTask
    /* 0x02 */ u8 slotAnimIds[BATTLE_ACTOR_SLOT_COUNT]; // one animation id per actor slot, played when a command starts
    /* 0x0D */ u8 actorSlot; // the slot that acts: BattleSetCurrentActorSprite's argument
    /* 0x0E */ u8 unkE[0x16];
    /* 0x24 */ u16 param; // the command's parameter word
    /* 0x26 */ u8 unk26[0xB];
    /* 0x31 */ u8 command; // the command code the frame loop dispatches on
    /* 0x32 */ u8 unk32[0x16];
} BattleCommandRow; // Size: 0x48

// A command row reached from its own base inside g_BattleStateWork. The 0x14E pad
// is what keeps the row's fields in the load displacement (`lhu 0x172(base + i * 0x48)`
// after `addiu base,base,0`): a written-out `g_BattleStateWork + i * 0x48 + 0x14E`
// (or an address-of this member) makes cc1 fold the offset into the symbol's %lo
// (`addiu base,base,334` / `lhu 0`), and only a member lvalue holds the address
// shape every arm has.
typedef struct {
    /* 0x000 */ u8 unk000[0x14E];
    /* 0x14E */ BattleCommandRow row;
} BattleCommandRowBase;

#define BATTLE_COMMAND_ROW_AT(i) (((BattleCommandRowBase*)(g_BattleStateWork + (i) * 0x48))->row)

// The same row reached from a base already held in a local, which is the only spelling that
// materialises the base's address before the row index's (see BattleApplyCommandRowSetup).
#define BATTLE_COMMAND_ROW_FROM(pBase, i) (((BattleCommandRowBase*)((pBase) + (i) * 0x48))->row)

// The texture coordinate pair a sprite animation state carries at +0xE; retail
// copies both halves with one unaligned word move.
typedef struct {
    /* 0x0 */ s16 texX;
    /* 0x2 */ s16 texY;
} SpriteTexCoordPair; // Size: 0x4

// One pointer of the per-slot table at g_BattleStateWork + 0x8CB8: an object
// whose +0xC entry retail calls with the object itself while the slot is being
// released, right before the work lists drop the same pointer.
typedef struct BattleSlotResource {
    /* 0x00 */ u8 unk0[0xC];
    /* 0x0C */ void (*pOnFree)(struct BattleSlotResource* pSelf);
} BattleSlotResource; // Size: 0x10

// The two per-slot pointer tables at the tail of g_BattleStateWork: the slot
// sprites at 0x8C8C and the slot resources at 0x8CB8, eleven entries each.
typedef struct {
    /* 0x0000 */ u8 unk0[0x8C8C];
    /* 0x8C8C */ SpriteData* slotSprites[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x8CB8 */ BattleSlotResource* slotResources[BATTLE_ACTOR_SLOT_COUNT];
} BattleSlotTables;

// The battle state block that starts at g_BattleStateWork (battle/main/misc13 has its own view of
// it). The rows and the tables are members of the one object: `rows[i].field` keeps the block's
// address in the base register and the field in the load displacement.
typedef struct {
    /* 0x0000 */ BattleActorSlot slots[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x0134 */ u8 unk134[0x1A];
    /* 0x014E */ BattleCommandRow rows[0x1F];
    /* 0x0A06 */ u8 unkA06[0x6D];
    /* 0x0A73 */ u8 unkA73;
    /* 0x0A74 */ u8 unkA74[0x4];
    /* 0x0A78 */ u8 unkA78;
    /* 0x0A79 */ u8 unkA79[0x8213];
    /* 0x8C8C */ SpriteData* slotSprites[BATTLE_ACTOR_SLOT_COUNT];
} BattleStateBlock;

extern BattleStateBlock g_BattleStateBlock __asm__("g_BattleStateWork");

// The actor slot of a battle sprite is one 4-bit field that straddles the flag words at 0xA8 and
// 0xAC. gcc reads it as `(0xA8 >> 30) | ((0xAC & 3) << 2)`, low half first with the high half on
// the left of the `or`, which no expression over the two words gives.
typedef struct {
    /* 0x00 */ u32 unk0[0x2A];
    /* 0xA8 */ u32 unkA8_0 : 28;
    /* 0xAB */ u32 unkA8_28 : 2;
    /* 0xAB */ u32 slot : 4 __attribute__((packed));
    /* 0xAC */ u32 unkAC_2 : 30;
} SpriteSlotView; // Size: 0xB0

#define SPRITE_SLOT(pSprite) (((SpriteSlotView*)(pSprite))->slot)

extern BattleSlotRecord* g_BattleActors[];

// Retail's call sites hand this the sprite; the callback body ignores it.
void BattleApplyStateStep();
extern s32 func_800C0314(void);
extern void SpriteSetFieldB0(SpriteData* pSprite, u16 arg1);
extern void SpriteSetSpecialAnimFile(SpriteData* pSprite, void* pAnimFile);
extern s32 SpriteAnimPackageTestFlag8000(void* pFrames);
extern s32 BattleLoadSoundSeds(void);
extern void BattleSetActorTargetFromPathPosition(SpriteData* pSprite);
extern u8 g_BattleSedsLoaded;
extern void* g_BattleActorArchiveBuffer;
extern s16 D_800C3626;
extern s16 D_800C3630[]; // per actor slot mode: the first frame of its animation range
extern s16 D_800C3648[]; // and one past its last frame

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
void BattleFreeActorAnimTask(AnimTask* pTask);
extern void SpriteSetDirection(BattleActorSprite* pSprite, s16 arg1);
extern void SpriteApplyVerticalStep(BattleActorSprite* pSprite);
extern s32 BattleAngleToPoint(BattleActorSprite* p0, BattleActorSprite* p1);
extern void func_800223B0(BattleActorSprite* pSprite, s16 arg1);
extern void BattleSetStateStep(s32 arg0);
extern void BattleWaitForOtherActorAnimations(s32 arg0);
extern void BattleFaceActorsTowardEachOther(BattleActorSprite* p0, BattleActorSprite* p1);
extern void WorkListsRemoveEntriesForData(void* pTask);
extern void SpriteAnimFrameListRemove(void* pPayload);
extern void WorkListRemoveTask(void* pTask);
extern void TimerWorkListRemoveTask(void* pTask);
extern s32 BattleFindGroundTriangle(s16* pVec, s32 arg1, s32 arg2);
extern s32 BattleFindTriangleContainingPoint(s16* pVec);
extern void BattleProjectPointOntoIndexedTriangle(s16* pVec, s32 arg1, u8* pOut);
extern void SpriteDrawFrame(BattleActorSprite* pSprite, u_long* pOT);
extern void* BattleFindAnimationTask(void* pArg0, s32 arg1, s32 arg2);
extern s32 g_NumFlaggedTimerWorkListEntries;
extern u8 g_FlagTimerWorkListAdds;
extern void BattleWaitAndFreeActorBuffers(void);
extern void BattleUnloadActorArchive(void);
extern void BattleLoadSoundWdsFile(void);
extern void BattleSetAnimTaskShort(s32 arg0);
extern void BattleLoadActorArchiveFile(BattleActorSprite* pSprite);
extern SpriteData* BattleSetCurrentActorSprite(s32 actorIndex);
extern void BattleCollectRowActorsAndLinkTarget(BattleActorSprite* pSprite);
extern void func_800BC460(u32 actorMask);
extern void BattleLoadArchiveEntryFile(void);
extern void func_800B9508(BattleActorSprite* pSprite);
extern void SpriteSetCallback(BattleActorSprite* pSprite, void* pCallback);
extern void BattleSetSpriteTemplate(void* pArg);
extern void BattleActorWaitFramesWithCallback(s32 arg0, BattleActorSprite* pSprite);
extern void BattleSetPendingCommand(BattleActorSprite* pSprite);
extern void BattleBeginAnimTask(s32 arg0);
extern void BattleSetSlotFlagB4(u8 arg0);
extern void BattleClearSlotFlagB4(u8 arg0);
extern void BattleWaitArchiveSync(void);
extern void BattleSetActorPrimaryCommand(s32 arg0, u16 arg1);
extern void BattleSwapActorSlots(s32 arg0, s32 arg1);
extern void func_800BEE2C(s32 arg0, s32 arg1, s32 arg2);
extern void BattleApplyCommandRowSetup(SpriteData* pSprite, s32 code);
extern u16 D_800D39E4;

void func_800B905C(void) {
    BattleActorSprite* pSprite;
    BattleActorSprite* pTarget;
    BattleActorSlot* pSlot;
    u16 mask;
    s32 x;
    s32 z;
    u16* pStates;

    BattleSetCurrentActorSprite(g_BattleStateBlock.rows[g_BattleCommandRowIndex].actorSlot);
    pSprite = (BattleActorSprite*)g_BattleState->pCurSprite;
    BattleCollectRowActorsAndLinkTarget(pSprite);
    if (g_BattleStateBlock.unkA78 != 0) {
        pTarget = pSprite->pTargetEntitySprite;
        pTarget->flags_0xAC.flags |= 0x40;
        pSprite->flags_0xAC.flags |= 0x40;
        BattleFaceActorsTowardEachOther(pSprite, pTarget);
        pTarget = pSprite->pTargetEntitySprite;
        mask = (1 << SPRITE_SLOT(pSprite)) | (1 << SPRITE_SLOT(pTarget));
        func_800BC460(mask);
        pSlot = &g_BattleStateBlock.slots[SPRITE_SLOT(pTarget)];
        x = pTarget->position.parts.xWhole;
        if ((s16)x != pSlot->x || pTarget->position.parts.zWhole != pSlot->z) {
            if ((s16)x < pSlot->x) {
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
        func_800BC460(mask);
        g_BattleSlotVectors[0] = g_BattleAnimGroupStates[0];
        g_BattleSlotVectors[1] = g_BattleAnimGroupStates[1];
        g_BattleSlotVectors[2] = g_BattleAnimGroupStates[2];
        pStates = g_BattleAnimGroupStates + 4;
        g_BattleSlotVectorsB[0] = pStates[0];
        g_BattleSlotVectorsB[1] = pStates[1];
        g_BattleSlotVectorsB[2] = pStates[2];
        BattleFaceActorsTowardEachOther(pSprite, pTarget);
    }
    BattleLoadArchiveEntryFile();
    func_800B9508(pSprite);
}

void BattleIncrementStateTimer(void) {
    BattleState* pState = g_BattleState;

    if (pState != NULL) {
        ++pState->timer;
    }
}

// objdiff reads 99.94% and the only difference is the switch table's operand (this unit owns
// its .rodata, so `jtbl_80070A28` against `.rodata` is expected); check_bin.sh battle prints OK,
// i.e. the body, the frame and the size (644 bytes / 161 instructions) are retail's.
// What the earlier parks read as two allocator trades is one lever: the row base has to be a
// BLOCK-SCOPED local of its own inside each arm. Retail forms g_BattleStateWork's address
// before the row index's and holds the base in $v1 with the index in $a0 in all seven arms; a
// base local shared by the arms is one allocno and lands in $a0 (98.51%), and the inline
// `g_BattleStateWork + i * 0x48` expands the index side first, so the two `lui`s come out
// swapped (99.07%). `s32 id` (not `u16`) is what makes the 0xF5/0xF4 arms' shift `sra`, and the
// (u8) cast on the 0xFA/0xF8 arms is what makes them read the row word with `lbu`.
void BattleApplyCommandRowSetup(SpriteData* pSprite, s32 code) {
    s32 id;

    switch (code) {
        case BATTLE_COMMAND_ID_SET_SLOT_FLAG: {
            u8* pBase;

            g_BattleState->pendingAction = 1;
            SpriteSetCallback(pSprite, 0);
            pBase = g_BattleStateWork;
            BattleSetSlotFlagB4((u8)BATTLE_COMMAND_ROW_FROM(pBase, g_BattleCommandRowIndex).param);
            break;
        }
        case BATTLE_COMMAND_ID_CLEAR_SLOT_FLAG: {
            u8* pBase;

            g_BattleState->pendingAction = 1;
            SpriteSetCallback(pSprite, 0);
            pBase = g_BattleStateWork;
            BattleClearSlotFlagB4((u8)BATTLE_COMMAND_ROW_FROM(pBase, g_BattleCommandRowIndex).param);
            break;
        }
        case BATTLE_COMMAND_ID_ROW_WAIT_TIMER: {
            u8* pBase;

            g_BattleState->pendingAction = 1;
            SpriteSetCallback(pSprite, 0);
            pBase = g_BattleStateWork;
            g_BattleCommandRowWaitTimer = BATTLE_COMMAND_ROW_FROM(pBase, g_BattleCommandRowIndex).param;
            break;
        }
        case BATTLE_COMMAND_ID_ROW_ANIM_QUEUE: {
            u8* pBase;

            BattleSetSpriteTemplate(pSprite);
            pBase = g_BattleStateWork;
            id = BATTLE_COMMAND_ROW_FROM(pBase, g_BattleCommandRowIndex).param;
            g_BattleActorAnimationIndex = (id >> 9) & 0x3F;
            ((BattleActorSprite *)pSprite)->flags_0xAC.bytes.animId = 0x11;
            BattleActorWaitFramesWithCallback(id & 0x1FF, pSprite);
            BattleSetPendingCommand(pSprite);
            SpritePlayAnimation(pSprite, 0x13);
            D_800C3623 = 1;
            break;
        }
        case BATTLE_COMMAND_ID_ROW_ANIM: {
            u8* pBase;

            BattleSetSpriteTemplate(pSprite);
            pBase = g_BattleStateWork;
            id = BATTLE_COMMAND_ROW_FROM(pBase, g_BattleCommandRowIndex).param;
            g_BattleActorAnimationIndex = (id >> 9) & 0x3F;
            ((BattleActorSprite *)pSprite)->flags_0xAC.bytes.animId = 0x11;
            BattleActorWaitFramesWithCallback(id & 0x1FF, pSprite);
            break;
        }
        case BATTLE_COMMAND_ID_START_ANIM_TASK: {
            u8* pBase;

            pBase = g_BattleStateWork;
            BattleBeginAnimTask(BATTLE_COMMAND_ROW_FROM(pBase, g_BattleCommandRowIndex).unk0);
            break;
        }
        case BATTLE_COMMAND_ID_SLOT: {
            u8* pBase;

            g_BattleState->pendingAction = 1;
            pBase = g_BattleStateWork;
            g_BattleActorSlotDoneMask |= BATTLE_COMMAND_ROW_FROM(pBase, g_BattleCommandRowIndex).param;
            break;
        }
    }
}





void func_800B9508(BattleActorSprite* pSprite) {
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
    code = g_BattleStateBlock.rows[g_BattleCommandRowIndex].command;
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
            BattleBeginAnimTask(0);
            return;
        case 0xFF:
            SpriteSetCallback(pSprite, NULL);
            g_BattleState->pendingAction = 1;
            if (func_800C0314() == 0) {
                if (((SpriteSlotView*)pSprite)->unkA8_28 != 0) {
                    return;
                }
                if (g_BattleStateBlock.slots[SPRITE_SLOT(pSprite)].flags != 0) {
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
                    g_BattleStateBlock.slots[g_BattleState->actorIndex].x &&
                pSprite->position.parts.zWhole ==
                    g_BattleStateBlock.slots[g_BattleState->actorIndex].z) {
                BattleApplyStateStep(pSprite);
                return;
            }
            pSprite->targetPosition.x = g_BattleStateBlock.slots[g_BattleState->actorIndex].x;
            pSprite->targetPosition.z = g_BattleStateBlock.slots[g_BattleState->actorIndex].z;
            pSprite->targetPosition.y = 0;
            SpritePlayAnimation(pSprite, 4);
            return;
        case 0xFD:
            g_BattleState->pendingAction = 1;
            if (g_BattleStateBlock.rows[g_BattleCommandRowIndex].param == 0) {
                g_BattleState->pendingAction = 0;
                BattleSetActorTargetFromPathPosition((SpriteData*)pSprite);
                SpriteSetCallback(pSprite, BattleApplyStateStep);
            }
            g_BattleCommandRowIndex += 1;
            return;
        case 0xFC:
            g_BattleState->pendingAction = 1;
            SpriteSetCallback(pSprite, NULL);
            SpriteSetFieldB0((SpriteData*)pSprite, g_BattleStateBlock.rows[g_BattleCommandRowIndex].param);
            g_BattleCommandRowIndex += 1;
            return;
        case 0xFB:
            g_BattleState->pendingAction = 1;
            SpriteSetCallback(pSprite, NULL);
            index = g_BattleStateBlock.rows[g_BattleCommandRowIndex].param;
            pSlotSprite = g_BattleStateBlock.slotSprites[index];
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
            D_800C3626 = 0;
            BattleSetSpriteTemplate(pSprite);
            SpriteSetCallback(pSprite, BattleApplyStateStep);
            pSprite->pAnimState->field_0x8 =
                g_BattleStateBlock.rows[g_BattleCommandRowIndex].slotAnimIds[SPRITE_SLOT(pTarget)];
            if (SpriteAnimPackageTestFlag8000(((SpriteAnimPackage*)pSprite->pVramData)->pFrames) == 0) {
                if (code >= 0x10) {
                    frames = code - 0x10;
                    mode = g_BattleStateBlock.slots[SPRITE_SLOT(pSprite)].mode;
                    frames += D_800C3630[mode];
                    if (frames < D_800C3648[mode]) {
                        pSprite->flags_0xAC.bytes.animId = 0x1C;
                    } else {
                        pSprite->flags_0xAC.bytes.animId = 0x11;
                    }
                    BattleActorWaitFramesWithCallback(frames, pSprite);
                    BattleSetPendingCommand(pSprite);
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
                func_800BC460((1 << SPRITE_SLOT(pSprite)) |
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
void BattleFaceActorsTowardEachOther(BattleActorSprite* p0, BattleActorSprite* p1) {
    if (p0 == p1) {
        return;
    }
    func_800223B0(p0, BattleAngleToPoint(p0, p1));
    SpriteSetDirection(p0, BattleAngleToPoint(p0, p1));
    if (p1->flags_0xAC.bytes.animId != 0x15) {
        func_800223B0(p1, BattleAngleToPoint(p1, p0));
        SpriteSetDirection(p1, BattleAngleToPoint(p1, p0));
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
void func_800B9C78(void) {
    BattleActorSprite* pSprite;
    SpriteData* pCurSprite;
    s32 index;
    u8 code;
    s32 id;

    if (*(s16*)&g_BattleCommandRowWaitTimer != 0) {
        g_BattleCommandRowWaitTimer = g_BattleCommandRowWaitTimer - 1;
        return;
    }
    BattleLoadArchiveEntryFile();
    index = g_BattleStateBlock.rows[g_BattleCommandRowIndex].actorSlot;
    BattleSetCurrentActorSprite(index);
    pCurSprite = g_BattleState->pCurSprite;
    BattleCollectRowActorsAndLinkTarget((BattleActorSprite*)pCurSprite);
    index = g_BattleState->actorIndex;
    pSprite = (BattleActorSprite*)g_BattleStateBlock.slotSprites[index];
    code = g_BattleStateBlock.rows[g_BattleCommandRowIndex].command;
    BattleSetStateStep(8);
    if (g_BattleState->commandUnhandled != 0) {
        g_BattleStateBlock.unkA73 = 0;
    }
    g_BattleState->commandUnhandled = 0;
    switch (code) {
        case 0xFF:
            BattleSetStateStep(9);
            break;
        case 0xFE:
            BattleWaitArchiveSync();
            func_800BEE2C(g_BattleState->initialActorIndex,
                          g_BattleStateBlock.rows[g_BattleCommandRowIndex].unk0, 4);
            BattleSetStateStep(0xA);
            break;
        case 0xFC:
            BattleSetActorPrimaryCommand(index,
                                        g_BattleStateBlock.rows[g_BattleCommandRowIndex].param);
            BattleSetStateStep(9);
            g_BattleCommandRowIndex++;
            break;
        case 0xFD:
            g_BattleCommandRowIndex++;
            func_800BEE2C(index, g_BattleStateBlock.rows[g_BattleCommandRowIndex - 1].unk0, 2);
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
                                 g_BattleStateBlock.rows[g_BattleCommandRowIndex].param);
            g_BattleCommandRowIndex++;
            break;
        case BATTLE_COMMAND_ID_ROW_ANIM:
            BattleSetStateStep(9);
            g_BattleCommandRowIndex++;
            id = g_BattleStateBlock.rows[g_BattleCommandRowIndex - 1].param;
            g_BattleActorAnimationIndex = (id >> 9) & 0x3F;
            D_800D39E4 = id & 0x1FF;
            break;
        default:
            g_BattleState->commandUnhandled = 1;
            BattleSetSpriteTemplate(pSprite);
            g_BattleCommandRowIndex++;
            func_800BEE2C(index, g_BattleStateBlock.rows[g_BattleCommandRowIndex - 1].unk0, code);
            break;
    }
}

extern s32 D_800C3660;
extern s32 g_BattlePendingCommand;
extern BattleActorSprite* g_BattleActorList;
extern u8 g_BattleActorSlotMode;
extern u8 g_BattleAnimScriptHalted;
extern s32 BattleStartStageActorAnimation(void);
extern s32 BattleComputeVectorDistance2D(DVECTOR vec0, DVECTOR vec1);
extern void BattleStepActorAlongPath(BattleActorSprite* pActor, BattleActorSprite* pTarget);
extern s32 BattleIsTimerTaskActive(void);
extern void BattleTearDownState(void);
extern void BattleReleaseAllActorSlots(void);
extern void BattleActorSetFacingFromSideFlag(s32 index);
extern void func_800BE790(void);

void BattleUpdateStateStep(BattleState* pState) {
    BattleActorSprite* pSprite;
    BattleActorSprite* pTarget;
    BattleActorSprite* pActor;
    DVECTOR vec0;
    DVECTOR vec1;
    DVECTOR vec2;
    s32 distance;
    s32 rowIndex;

    if (D_800C3660 != 0) {
        return;
    }
    D_800C3660 = 1;
    pSprite = (BattleActorSprite*)pState->pCurSprite;
    g_BattleState = pState;
    pTarget = pState->pTargetSprite;
    if (g_BattlePendingCommand != 0) {
        g_BattlePendingCommand = 0;
        if ((BattleStartStageActorAnimation() & 0xFF) != 0) {
            SpriteSetCallback(pSprite, BattleApplyStateStep);
        } else {
            s32 index;
            s32 partHigh;

            partHigh = pSprite->flags_0xA8 >> 30;
            index = ((pSprite->flags_0xAC.flags & 3) << 2) | partHigh;
            if (index < MAX_PARTY_MEMBERS) {
                if (D_800C3623 != 0) {
                    SpritePlayAnimation(pSprite, 0x13);
                } else {
                    SpritePlayAnimation(pSprite, 0x12);
                }
                D_800C3623 = 0;
            }
            if (pSprite->unk48 != 0) {
                BattleSetStateStep(7);
            }
        }
    }
    if (g_BattleState->timer != 0) {
        func_800B9C78();
        --g_BattleState->timer;
    }
    if (g_BattleState->pendingStep != 0) {
        switch (g_BattleState->pendingStep) {
            case 4: {
                s32 index;
                s32 partHigh;

                pActor = g_BattleActorList;
                partHigh = pActor->flags_0xA8 >> 30;
                index = ((pActor->flags_0xAC.flags & 3) << 2) | partHigh;
                if (index < MAX_PARTY_MEMBERS && ((BattleActorSlot*)g_BattleStateWork)[index].inUse == 0 &&
                    BATTLE_COMMAND_ROW_AT(rowIndex = g_BattleCommandRowIndex - 1).slotAnimIds[index] == 7) {
                    BattleSetSpriteTemplate(pActor);
                    SpritePlayAnimation(pActor, 0x1B);
                    while (pActor->flags_0xAC.bytes.animId == 0x1B) {
                        func_800BE790();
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
                s32 partHigh;

                partHigh = pSprite->flags_0xA8 >> 30;
                index = ((pSprite->flags_0xAC.flags & 3) << 2) | partHigh;
                if (((BattleActorSlot*)g_BattleStateWork)[index].flags == 0) {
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
            if (g_NumFlaggedTimerWorkListEntries == BattleIsTimerTaskActive()) {
                BattleSetStateStep(4);
                g_BattleState->pendingAction = 1;
                BattleLoadArchiveEntryFile();
            }
            break;
        case 10:
            if (g_NumFlaggedTimerWorkListEntries == BattleIsTimerTaskActive()) {
                BattleTearDownState();
            }
            break;
        case 9:
            func_800B9C78();
            break;
        case 8:
            if (g_BattleActorSlotMode != 0 &&
                g_NumFlaggedTimerWorkListEntries == BattleIsTimerTaskActive()) {
                if (g_BattleAnimScriptHalted == 0) {
                    break;
                }
                if (g_BattleActorSlotMode == 1) {
                    ++g_BattleState->timer;
                }
                BattleReleaseAllActorSlots();
            }
            break;
        case 2: {
            s32 x;
            s32 z;

            x = pSprite->position.parts.xWhole;
            vec0.vx = x;
            z = pSprite->position.parts.zWhole;
            vec0.vy = z;
            vec1.vx = pSprite->targetPosition.x;
            vec1.vy = pSprite->targetPosition.z;
            distance = BattleComputeVectorDistance2D(vec0, vec1);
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
            vec0.vx = x;
            z = pSprite->position.parts.zWhole;
            vec0.vy = z;
            vec2.vx = pSprite->targetPosition.x;
            vec2.vy = pSprite->targetPosition.z;
            distance = BattleComputeVectorDistance2D(vec0, vec2);
            if (g_BattleState->targetDistance < distance) {
                BattleStepActorAlongPath(pSprite, pTarget);
            } else {
                g_BattleState->targetDistance = distance;
            }
            break;
        }
        case 4:
            if (g_BattleState->pendingAction != 0) {
                func_800B905C();
            }
            break;
    }
    D_800C3660 = 0;
}


void BattleLoadActorSlotAnimation(s32 index) {
    SpriteData* pSprite;
    u8* pBase;
    s32 slotOffset;

    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 0;
    BattleWaitAndFreeActorBuffers();
    pBase = g_BattleStateWork;
    slotOffset = 0x8C8C;
    if (((BattleActorSlot*)pBase)[index].inUse != 0) {
        BattleUnloadActorArchive();
        BattleLoadSoundWdsFile();
    } else if (index < MAX_PARTY_MEMBERS) {
        pSprite = *(SpriteData**)(pBase + index * 4 + slotOffset);
        if (pSprite != NULL) {
            BattleLoadActorArchiveFile(pSprite);
        }
    } else {
        BattleUnloadActorArchive();
    }
    BattleSetAnimTaskShort(0xC0);
}
void BattleActorSetStepFromAngle(BattleActorSprite* pSprite, s16 angle) {
    s32 scale = pSprite->moveSpeed >> 3;

    pSprite->direction = angle;
    pSprite->step.x = ((rsin(angle) >> 1) * scale) >> 8;
    pSprite->step.z = -(((rcos(pSprite->direction) >> 1) * scale)) >> 8;
}
void BattleActorComputeFallDirection(BattleActorSprite* pSprite) {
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
        index = BattleFindTriangleContainingPoint((s16*)&vec);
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
        index = BattleFindTriangleContainingPoint((s16*)&vec);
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
                        s16 posY, s16 posZ, s16 animId, u16 direction, s32 unk84, s32 unk88, s32 clut) {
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

    if (D_800C3664 != 0) {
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

void BattleFreeActorAnimTask(AnimTask* pTask) {
    AnimTask* pSelf;
    SpriteData* pSprite;
    SpriteData* pSpriteCopy;
    SpriteData* pLoadSprite;
    WorkListEntry* pTaskEntry2;
    void* pBlock;

    pSelf = pTask;
    pSprite = &pSelf->spriteData;
    pSpriteCopy = pSprite;
    pLoadSprite = pSpriteCopy;
    pBlock = pLoadSprite->pBase->pFramesData;
    if (pBlock != NULL) {
        HeapFree(pBlock);
    }
    pTaskEntry2 = &pSelf->task2;
    WorkListsRemoveEntriesForData(pSelf);
    SpriteAnimFrameListRemove(pLoadSprite);
    WorkListRemoveTask(pTaskEntry2);
    TimerWorkListRemoveTask(pSelf);
    HeapFree(pSelf);
}

void BattleActorTickAnimScript(AnimTask* pTask) {
    BattleActorSprite* pSprite = pTask->task1.pSpriteData;

    if (D_800C3664 == 0) {
        AnimScriptTick(pSprite);
        SpriteApplyMovementStep(pSprite);
        if ((pSprite->flags_0xAC.flags >> 6) & 1) {
            AnimScriptTick(pSprite);
            SpriteApplyMovementStep(pSprite);
        }
    }
}
void BattleSpriteProjectToScreen(s32 index, s16* p0, s16* p1, s16* p2, s16* p3, s16* p4, s16* p5) {
    u8* pBase = g_BattleStateWork;
    s32 vx;
    s32 vy;
    s32 vz;
    BattleActorSprite* pSprite;
    SVECTOR vec;
    u16 sxy[2];
    s32 flag;

    pSprite = *(BattleActorSprite**)(pBase + index * 4 + 0x8C8C);
    vx = pSprite->position.parts.xWhole;
    vec.vx = vx;
    vy = pSprite->position.parts.yWhole;
    vec.vy = vy;
    vz = pSprite->position.parts.zWhole;
    vec.vz = vz;
    PushMatrix();
    SetRotMatrix(&g_BattleViewMatrix);
    SetTransMatrix(&g_BattleViewMatrix);
    *p2 = RotTransPers(&vec, (long*)sxy, &flag, &flag) >> 4;
    *p0 = sxy[0];
    *p1 = sxy[1];
    *p3 = sxy[0] - 0x30;
    *p4 = 0x30;
    *p5 = sxy[0] - 0x18;
    PopMatrix();
}
void BattleReleaseActorSlot(s32 index) {
    u8* pBase = g_BattleStateWork;
    u8* pBlock;
    u8* pTail;
    BattleSlotResource* pResource;
    void** ppBuffer;
    void* pBuffer;
    u32* pSlot;
    u32* pSlot2;

    pSlot = (u32*)(pBase + index * 4 + 0x8CB8);
    pResource = *(BattleSlotResource**)pSlot;
    if (pResource == NULL) {
        return;
    }
    BattleFindAnimationTask(pResource, 0, 2);
    if (index < MAX_PARTY_MEMBERS) {
        pBlock = pBase + index * 0xC + 0x8000;
        ppBuffer = (void**)(pBlock + 0xD24);
        pBuffer = *ppBuffer;
        if (pBuffer != NULL) {
            HeapFree(pBuffer);
        }
        *ppBuffer = NULL;
    }
    pResource->pOnFree(pResource);
    WorkListsRemoveEntriesForData(pResource);
    pTail = g_BattleStateWork;
    pSlot = (u32*)(pTail + index * 4 + 0x8C8C);
    *pSlot = 0;
    pSlot2 = (u32*)(pTail + index * 4 + 0x8CB8);
    *pSlot2 = 0;
}
/* 92.04%: the 0x8C8C constant-fold wall, second shape.  With pBase a local the
   tail's instruction stream is retail's exactly (`li v0,0x8C8C; addu; sw 0` and
   the same for 0x8CB8), but gcc then keeps pBase live in $s3 across the calls
   and saves it, where retail re-forms lui/addiu for g_BattleStateWork and reuses $s1
   for the if-block pointer.  Spelling the tail address with the global
   (`g_BattleStateWork + index*4 + 0x8C8C`) instead makes gcc fold the constant into
   the symbol (lui 0x1; addiu -29556; sw 0x2C) and reach 94.02%, and routing it
   through a cast `(mem_addr)` pointer gets the frame right but splits the add
   into li 0x8000 + displacement (92.75%).  Everything else, frame and the
   0x8000/D24 if-block included, is exact.
/*
void BattleReleaseActorSlot(s32 index) {
    u8* pBase = g_BattleStateWork;
    SpriteData* pSprite;
    u8* pSlot;
    void* pPayload;

    pSprite = *(SpriteData**)(pBase + index * 4 + 0x8CB8);
    if (pSprite == NULL) {
        return;
    }
    BattleFindAnimationTask(pSprite, 0, 2);
    if (index < 3) {
        pSlot = pBase + index * 0xC + 0x8000;
        pPayload = *(void**)(pSlot + 0xD24);
        if (pPayload != NULL) {
            HeapFree(pPayload);
        }
        *(u32*)(pSlot + 0xD24) = 0;
    }
    (*(void (**)(SpriteData*))((u8*)pSprite + 0xC))(pSprite);
    WorkListsRemoveEntriesForData(pSprite);
    *(u32*)(pBase + index * 4 + 0x8C8C) = 0;
    *(u32*)(pBase + index * 4 + 0x8CB8) = 0;
}
*/
void BattleActorSetFacingFromSideFlag(s32 index) {
    u8* pBase = g_BattleStateWork;
    u8* pEntry = pBase + index * 4;
    u8* pCounter;
    SpriteData** ppSlot;
    SpriteData* pSprite;
    s32 sfx;

    ppSlot = (SpriteData**)(pEntry + 0x8C8C);
    pSprite = *ppSlot;
    if (((s8*)pSprite)[0xAF] == 0x15) {
        return;
    }
    pCounter = pBase + index * 0x1C;
    sfx = (((BattleActorSlot*)pCounter)->sideFlag != 0) << 11;
    func_800223B0(pSprite, sfx);
    SpriteSetDirection(pSprite, sfx);
}
/* 75.68%: the known 0x8C8C wall (same as misc28's BattleScriptPlaySpriteAnimation).  Retail keeps
   &g_BattleStateWork in $a1 and adds 0x8C8C with a separate li+addu; gcc always folds
   the constant into the symbolic address as lui at,0x1 / lw -29556(at).
   Tried: raw (u8*)g_BattleStateWork, base pointer local, base + separate offset local,
   gcc 2.6.0, 2.7.2-cdk (cc1 rejects), -O3.  The second half (index*0x1C + 0xA
   access, the lb 0xAF compare and both calls) matches exactly under the base
   pointer form, so only this one address is wrong.
void BattleActorSetFacingFromSideFlag(s32 index) {
    SpriteData* pSprite;
    s32 sfx;

    pSprite = *(SpriteData**)((u8*)g_BattleStateWork + index * 4 + 0x8C8C);
    if (((s8*)pSprite)[0xAF] == 0x15) {
        return;
    }
    sfx = (g_BattleStateWork[index * 0x1C + 0xA] != 0) << 11;
    func_800223B0(pSprite, sfx);
    SpriteSetDirection(pSprite, sfx);
}
*/
void BattleNoOpCallback(void) {
}
extern s32 g_NumTimerWorkListEntries;
extern s32 g_BattlePendingActorTaskCount;
extern void func_800BE790(void);
extern void BattleQueueActorSlotTask(s32 index);

void BattleFinishActorAnimationAndReleaseSlot(s32 index) {
    s32 count;
    s32 off;
    mem_addr base;
    BattleActorSprite* pSprite;
    u8* pEntry;

    BattleBeginAnimTask(1 << index);
    BattleBeginAnimTask(0);
    count = g_NumTimerWorkListEntries;
    base = (mem_addr)g_BattleStateWork;
    pEntry = (u8*)(base + (index << 2));
    off = 0x8C8C;
    pSprite = *(BattleActorSprite**)(pEntry + off);
    BattleUnloadActorArchive();
    SpritePlayAnimation(pSprite, 0x16);
    while (pSprite->animScriptWaitTimer != 0) {
        if (pSprite->flags_0xAC.bytes.animId != 0x16) {
            break;
        }
        func_800BE790();
    }
    while (g_NumTimerWorkListEntries != count) {
        func_800BE790();
    }
    BattleReleaseActorSlot(index);
    func_800BE790();
    func_800BE790();
    BattleQueueActorSlotTask(index);
    while (g_BattlePendingActorTaskCount != 0) {
        func_800BE790();
    }
}
/* 75.98%, 188 bytes = retail's exact size, 47 instructions both sides, and every
   branch target matches.  The C is a do-while whose two store addresses are
   recomputed from pEntry (no pSlot local): that is what makes gcc emit ONE base
   for both stores instead of the park's separate li 0x8CB8 + addu.
   Left over, three loop.c hoist/split decisions, none of them a shape error:
     1. retail hoists only 0x8C8C (li s4 in the preheader) and adds it in the
        body (addu s2,s0,s4); ours splits 0x8CB8 as 0x8000 + 0xCB8 so both
        stores address off a hoisted 0x8000 (sw zero,3212(s0) / 3256(s0)) --
        fewer body insns, one more saved register, frame 0x30 against 0x28.
     2. retail re-materialises the trip count (li v0,3 before the bne); ours
        hoists it (li s4,3).
     3. registers shifted accordingly (retail pEntry s0, ours s2).
   Tried this session, all under the unit's cdk -G0 preset: pSlot local + inline
   0x8CB8 store (63.36%, 51 insns), mem_addr( ) cast on the store address (no
   change), do-while with both addresses recomputed (75.98%, kept), pSlot local
   at top of body + mem_addr store (72.74%, 51 insns), a for loop with an off
   local (63.36%).  Preset is not the answer: gcc-2.7.2-psx -G0 scores this body
   76.91 but breaks the unit's matched functions (BattleIncrementStateTimer
   99.09, BattleApplyStateStep 87.22, BattleActorSnapToTargetAndFace 85.40), and
   gcc-2.6.0-psx -G0 does not compile the unit. */
void BattleClearFinishedSlotSprites(s32 arg0) {
    BattleSlotTables* pWork;
    s32 i;
    SpriteData* pSprite;
    BattleSlotResource* pResource;

    i = 0;
    do {
        pWork = (BattleSlotTables*)g_BattleStateWork;
        if (i != arg0) {
            pSprite = pWork->slotSprites[i];
            if (pSprite != NULL && pSprite->pDefaultAnimFile == NULL) {
                pResource = pSprite->field_0x6C;
                pResource->pOnFree(pResource);
                pWork->slotSprites[i] = NULL;
                pWork->slotResources[i] = NULL;
            }
        }
        i++;
    } while (i != MAX_PARTY_MEMBERS);
    BattleWaitForOtherActorAnimations(arg0);
}

void BattleActorSyncPositionFromModel(AnimTask* pTask) {
    BattleActorSprite* pSprite;
    BattleSlotRecord* pRecord;
    s32 mode;
    s32 index;
    u32 unused[2]; // unused: reproduces retail's 0x28 frame

    pSprite = pTask->task1.pSpriteData;
    mode = pSprite->flags_0xA8 >> 30;
    index = ((pSprite->flags_0xAC.flags & 3) << 2) | mode;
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

