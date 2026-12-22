#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/animation.h"
#include "system/temp_stack.h"

// The screen radius the slot projection keeps the group inside: under it the frame uses
// the projection's own distance, over it the distance is scaled by radius / this.
#define BATTLE_ANIM_RADIUS_MAX 120

// Where the render/pad state block starts inside g_BattleStateWork.
#define BATTLE_RENDER_STATE_OFFSET 0x8000

// The 0x20-byte timer work-list task BattleQueueActorSlotTask and BattleAnimTaskAllocArchiveEntry
// queue (TimerWorkListAllocateTask payload 4): a work-list entry followed by the
// 4-byte payload they carry - a pointer for one, an archive index for the other.
typedef struct {
    /* 0x00 */ WorkListEntry entry;
    /* 0x1C */ u32 payload;
} BattleAnimWorkTask; // Size: 0x20

// The sprite colour pulse task (g_BattleSpriteColorTask): the work-list entry, the
// sprite it tints, and the angle it steps each frame.
typedef struct {
    /* 0x00 */ WorkListEntry entry;
    /* 0x1C */ SpriteData *pSpriteData;
    /* 0x20 */ s32 angle;
    /* 0x24 */ u8 unk24[0x4];
} BattleSpriteColorTask; // Size: 0x28

extern s32 g_BattlePendingAnimState;
extern s16 D_800C3740;
extern u8 g_BattleAnimCommandsSuppressed;
extern u8 D_800C3688;

extern void BattleSetAnimState(s32);
extern void HeapFree(void *pMem);
extern void WorkListRemoveTask(void *pEntry);
extern void TimerWorkListRemoveTask(void *pEntry);
extern void func_8001F6B0(u8 *pEntry);
extern s32 rcos(s32 a);
extern s32 rsin(s32 a);
extern void SpriteSetIVec3(IVEC3 *pVector, s32 x, s32 y, s32 z);
extern s32 BattleGetActorHeight(s32 arg0);
extern s32 g_GfxOTDepthShift;
extern MATRIX g_BattleViewMatrix;
extern void TimerWorkListSetTaskCallback(void *pEntry, void *pCallback);
extern void func_800A9540(s32 arg0);
extern void func_800BB620(BattleAnimWorkTask *pTask);
extern void func_800BB6E0(BattleAnimWorkTask *pTask);
extern s32 ArchiveDataSync(void);
extern u8 *TimerWorkListAllocateTask(void *pData, s32 dataSize);
extern u8 g_FlagTimerWorkListAdds;
extern u8 g_TaskHeapAllocFlags;
extern s32 g_BattlePendingActorTaskCount;
extern u8 g_BattleAnimTaskAllocCount;
extern u32 g_BattleGteDepthCueValue;
extern s32 g_BattleAnimStateId;
extern u8 g_BattleActiveAnimTaskCount;
extern s32 g_BattleAnimStateFlags;
extern BattleSpriteColorTask *g_BattleSpriteColorTask;
// The anim tasks the two owner groups run; AnimTask (system/animation.h) is the
// record: entry, the entry the owner list links, then the sprite it animates.
extern AnimTask *g_BattleAnimOwnerTaskGroupA;
extern AnimTask *g_BattleAnimOwnerTaskGroupB;
extern u16 g_BattleAnimSavedGroupStates[];
extern u16 g_BattleAnimSavedGroupStatesB[];
extern s16 g_BattleAnimGroupStates[];
extern u16 g_BattleAnimGroupStatesB[];
extern void WorkListsRemoveEntriesForData(void *pTask);
extern void AnimScriptTick(SpriteData *pSprite);
extern void SpriteApplyMovementStep(SpriteData *pSprite);
extern void WorkListTaskSetOnFreeCallback(void *pEntry, void *pCallback);
extern u16 D_800C3CDC;
extern u16 D_80059454;
extern IVEC3 g_BattleAnimPositionGroupA;
extern IVEC3 g_BattleAnimPositionGroupB;
extern void func_800BC460(u32 actorMask);
extern s32 g_BattleAnimState;
extern void func_800BB350(u32 slot);
extern void BattleActorSyncPositionFromModel(AnimTask *pTask);
extern AnimTask *WorkListsAddTasks(u32 allocSize, void *pData, void *pTimerCallback,
                                  void *pWorkCallback, void *pOnFreeCallback);
extern void func_80023804(SpriteData *pSprite);
extern void SpriteInitBaseWithInternalStorage(SpriteData *pSprite);
extern void SpriteSetScale(SpriteData *pSprite, s16 scale);
extern u16 g_GfxWorkListCapacity;
extern SpriteAnimPackage g_SpriteAnimPackageDirs5;
extern void func_800A979C(s32 arg0, s16 arg1, s16 arg2, s16 arg3, s16 arg4);
extern void func_800A4654(MATRIX *pMatrix, SVECTOR *pA, SVECTOR *pB, s32 depth,
                          s32 primIndex, SVECTOR *pC, SVECTOR *pD, s32 scale);
extern SVECTOR g_BattleSlotVectors;
extern SVECTOR g_BattleSlotVectorsB;
extern SVECTOR D_800C3730;
extern SVECTOR g_BattleDrawScaleX;
extern u8 g_BattleSlotDrawSuppressed;
extern u8 g_BattleStateWork[];

extern IVEC3 *g_BattleAnimSweepPos;
extern s32 g_BattleAnimSweepRadius;
extern s16 g_BattleAnimSweepAngle;

// The battle animation frame: the two group reference vectors the slot vectors are
// cued towards (g_BattleAnimGroupStates is that pair), the rotation built from their
// difference and the distance between them.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ SVECTOR groupA;
    /* 0x0C */ SVECTOR groupB;
    /* 0x14 */ SVEC rotation;
    /* 0x1A */ u16 unk1A;
    /* 0x1C */ s32 distance;
} BattleAnimFrame; // Size: 0x20

extern BattleAnimFrame g_BattleAnimFrame;

// The battle work block g_BattleStateWork + 0x8000 starts (misc29's BattleRenderState);
// only the two words this function feeds the draw call are carried here.
typedef struct {
    /* 0x000 */ u8 unk0[0xC54];
    /* 0xC54 */ s32 unkC54;
    /* 0xC58 */ u8 unkC58[0x2C];
    /* 0xC84 */ s32 unkC84;
} BattleDrawState; // Size: 0xC88

// The three actor-slot spawn positions the slot allocator hands out, one pair each.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
} BattleActorSlotPos; // Size: 0x4

extern BattleActorSlotPos g_BattleActorSlotSpawnPos[3];
extern u16 g_BattleActorSlotUsedMask;
extern u8 g_BattleAllActorTasksDone;


// Battle-side view of a battle actor's SpriteData (include/field/actor.h); the same
// record src/battle/main/misc30.c views. Its 0x2E/0x30/0x36/0x38 fields are unnamed
// spans in BattleSpriteState, which other battle units' matches depend on.
typedef struct {
    /* 0x00 */ BattleFixed16Vector position;
    /* 0x0C */ u8 unkC[0x22];
    /* 0x2E */ s16 otDepth; // projected depth + field_0x30, 0 when the projection clips
    /* 0x30 */ s16 field_0x30;
    /* 0x32 */ u8 unk32[0x4];
    /* 0x36 */ u16 height;
    /* 0x38 */ u16 halfHeight;
    /* 0x3A */ u8 unk3A[0x6E];
    /* 0xA8 */ u32 flags_0xA8;
    /* 0xAC */ u32 flags_0xAC;
} BattleActorSprite; // Size: 0xB0
// The 0x1C-byte per-slot records at the head of g_BattleStateWork, as this unit
// reads them: the slot's spawn point in whole screen units.
typedef struct {
    /* 0x00 */ u8 unk0[0x7];
    /* 0x07 */ u8 unk7; // nonzero: the slot is skipped by the frame fit
    /* 0x08 */ u8 unk8; // nonzero: the slot's height is projected as well
    /* 0x09 */ u8 unk9[0x5];
    /* 0x0E */ u16 x;
    /* 0x10 */ u16 z;
    /* 0x12 */ u8 unk12[0xA];
} BattleSlotWorkRow; // Size: 0x1C

// The actor slot of a battle sprite is one 4-bit field that straddles the flag words at
// 0xA8 and 0xAC.
typedef struct {
    /* 0x00 */ u32 unk0[0x2A];
    /* 0xA8 */ u32 unkA8_0 : 30;
    /* 0xAB */ u32 slot : 4 __attribute__((packed));
    /* 0xAC */ u32 unkAC_2 : 30;
} SpriteSlotView; // Size: 0xB0

#define SPRITE_SLOT(pSprite) (((SpriteSlotView *)(pSprite))->slot)

// The three position halves go through TWO temporaries: the first load lands in $v1
// because $v0 still holds the height, and a single temp shared by all three costs the
// register split (99.61%).
void BattleUpdateActorSpriteDepth(u8 *pTask) {
    BattleActorSprite *pSprite;
    SVECTOR vec;
    long sxy;
    long flag;
    s32 nOTOffset;
    s32 whole;
    s32 whole2;

    pSprite = *(BattleActorSprite **)(pTask + 4);
    pSprite->height = BattleGetActorHeight(SPRITE_SLOT(pSprite));
    pSprite->halfHeight = pSprite->height / 2;
    whole = pSprite->position.xWhole;
    vec.vx = whole;
    whole2 = pSprite->position.yWhole;
    vec.vy = whole2;
    whole2 = pSprite->position.zWhole;
    vec.vz = whole2;
    SetRotMatrix(&g_BattleViewMatrix);
    SetTransMatrix(&g_BattleViewMatrix);
    nOTOffset = (RotTransPers(&vec, &sxy, &sxy, &flag) >> g_GfxOTDepthShift) +
                pSprite->field_0x30;
    if (flag & 0x8000) {
        nOTOffset = 0;
    }
    pSprite->otDepth = nOTOffset;
}

void BattleFreeActorSpriteTask(u8 *pEntry) {
    u32 unused[2];
    WorkListRemoveTask(pEntry + 0x1C);
    TimerWorkListRemoveTask(pEntry);
    HeapFree(pEntry);
}
// Creates the sprite of an empty actor slot, standing at the slot's spawn point.

void func_800BB350(u32 slot) {
    u8 *pBase;
    AnimTask *pTask;
    SpriteData *pSprite;
    u8 saved;
    s32 scale;
    s32 dx;
    s32 dy;
    pBase = g_BattleStateWork;
    if (*(SpriteData **)(pBase + slot * 4 + 0x8C8C) != NULL) {
        return;
    }
    saved = g_FlagTimerWorkListAdds;
    g_FlagTimerWorkListAdds = 0;
    pTask = WorkListsAddTasks(sizeof(AnimTask), NULL, BattleActorSyncPositionFromModel,
                              BattleUpdateActorSpriteDepth, BattleFreeActorSpriteTask);
    pSprite = &pTask->spriteData;
    pSprite->field_0x6C = pTask;
    pTask->task1.unk4 = pSprite;
    pTask->task2.unk4 = pSprite;
    func_80023804(pSprite);
    SpriteInitBaseWithInternalStorage(pSprite);
    ((SpriteBitsView *)pSprite)->animType = 4;
    ((SpriteBitsView *)pSprite)->type = 0;
    pSprite->field_0x6C = pTask;
    ((SpriteBitsView *)pSprite)->unkA8_0 = 0;
    ((SpriteDataI3 *)pSprite->field_0x7C)->field_0x8 = 0;
    ((SpriteDataI3 *)pSprite->field_0x7C)->field_0xC = 0;
    // the original stores the work-list capacity here and overwrites it with the
    // sprite's own scale below; the first store is dead but is in the object
    scale = 0x2000;
    pSprite->field_0x82 = g_GfxWorkListCapacity;
    pSprite->position.x = ((BattleSlotWorkRow *)(pBase + slot * 0x1C))->x << 16;
    pSprite->position.z = ((BattleSlotWorkRow *)(pBase + slot * 0x1C))->z << 16;
    pSprite->position.y = 0;
    pSprite->field_0x36 = BattleGetActorHeight(slot);
    pSprite->field_0x38 = (u16)pSprite->field_0x36 / 2;
    pSprite->field_0x82 = scale;
    SpriteSetScale(pSprite, scale);
    pSprite->pVramData = &g_SpriteAnimPackageDirs5;
    *(SpriteData **)(pBase + slot * 4 + 0x8C8C) = pSprite;
    *(AnimTask **)(pBase + slot * 4 + 0x8CB8) = pTask;
    pSprite->pSpecialAnimFile = NULL;
    pSprite->pDefaultAnimFile = NULL;
    g_FlagTimerWorkListAdds = saved;
    SPRITE_SLOT(pSprite) = slot;
}

void BattleSpawnActorSlot(BattleAnimWorkTask *pTask) {
    s32 i;
    u16 slotBit;
    u32 payload;
    BattleActorSlotPos *pSlotPosTable;
    BattleActorSlotPos *pSlotPos;

    for (i = 0, slotBit = 1; i != 3; i++, slotBit <<= 1) {
        if ((g_BattleActorSlotUsedMask & slotBit) == 0) {
            g_BattleActorSlotUsedMask |= slotBit;
            break;
        }
    }
    // the base and the sum live in two variables: retail forms the table address
    // before it scales the index
    pSlotPosTable = g_BattleActorSlotSpawnPos;
    pSlotPos = pSlotPosTable + i;
    // the payload is a word for the slot's owner and a halfword for its target angle
    func_800A979C(pTask->payload, pSlotPos->x, pSlotPos->y, 0,
                  (s16)(*(u16 *)&pTask->payload + 0x1C0));
    // read before the decrement so the count store fills the call's delay slot
    payload = pTask->payload;
    g_BattleAnimTaskAllocCount--;
    func_800BB350(payload);
    pTask->entry.onFreeCallback(pTask);
    g_BattlePendingActorTaskCount--;
    if (g_BattlePendingActorTaskCount == 0) {
        g_BattleAllActorTasksDone = 1;
    }
}
void func_800BB620(BattleAnimWorkTask *pTask) {
    u8 *pBlock;

    if (ArchiveDataSync() == 0) {
        pBlock = HeapAlloc(0x1000, 1);
        SetTempStack(pBlock + 0xF00);
        BattleSpawnActorSlot(pTask);
        ResetTempStack();
        HeapFree(pBlock);
    }
}

void BattleAnimTaskAllocArchiveEntry(BattleAnimWorkTask *pTask) {
    func_800A9540(pTask->payload);
    g_BattleAnimTaskAllocCount++;
    TimerWorkListSetTaskCallback(pTask, func_800BB620);
}
void func_800BB6E0(BattleAnimWorkTask *pTask) {
    u8 *pBlock;

    if (ArchiveDataSync() == 0 && g_BattleAnimTaskAllocCount == 0) {
        pBlock = HeapAlloc(0x1000, 1);
        SetTempStack(pBlock + 0xF00);
        BattleAnimTaskAllocArchiveEntry(pTask);
        ResetTempStack();
        HeapFree(pBlock);
    }
}

void BattleQueueActorSlotTask(u8 *pEntry) {
    u8 saved;
    BattleAnimWorkTask *pTask;
    s32 pendingCount;

    saved = g_FlagTimerWorkListAdds;
    g_FlagTimerWorkListAdds = 0;
    g_TaskHeapAllocFlags = 1;
    pTask = (BattleAnimWorkTask *)TimerWorkListAllocateTask(NULL, 4);
    TimerWorkListSetTaskCallback(pTask, func_800BB6E0);
    // the counter is read into a local first: retail puts the payload store in the
    // load-delay slot of that read, which a plain ++ cannot
    pendingCount = g_BattlePendingActorTaskCount;
    pTask->payload = (u32)pEntry;
    g_TaskHeapAllocFlags = 0;
    g_BattlePendingActorTaskCount = pendingCount + 1;
    g_FlagTimerWorkListAdds = saved;
}
void BattleResetAnimState(void) {
    g_BattleGteDepthCueValue = 0x200;
    g_BattleAnimStateId = -1;
    g_BattleActiveAnimTaskCount = 0;
    g_BattleAnimStateFlags = 1;
    BattleSetAnimState(0);
}
void BattleBuildMatrixFromThreeVectors(MATRIX *pMatrix, SVECTOR *pA, SVECTOR *pB, SVECTOR *pC) {
    VECTOR vTmp;
    VECTOR vB;
    VECTOR vC;
    VECTOR vD;

    SpriteSetIVec3((IVEC3 *)&vTmp, pB->vx - pA->vx, pB->vy - pA->vy, pB->vz - pA->vz);
    vD.vx = pC->vx;
    vD.vy = pC->vy;
    vD.vz = pC->vz;
    VectorNormal(&vTmp, &vB);
    OuterProduct12(&vD, &vB, &vTmp);
    VectorNormal(&vTmp, &vC);
    OuterProduct12(&vB, &vC, &vTmp);
    VectorNormal(&vTmp, &vD);
    pMatrix->m[0][0] = vC.vx;
    pMatrix->m[0][1] = vC.vy;
    pMatrix->m[0][2] = vC.vz;
    pMatrix->m[1][0] = vD.vx;
    pMatrix->m[1][1] = vD.vy;
    pMatrix->m[1][2] = vD.vz;
    pMatrix->m[2][0] = vB.vx;
    pMatrix->m[2][1] = vB.vy;
    pMatrix->m[2][2] = vB.vz;
    PushMatrix();
    ApplyMatrix(pMatrix, pA, &vTmp);
    pMatrix->t[0] = -vTmp.vx;
    pMatrix->t[1] = -vTmp.vy;
    pMatrix->t[2] = -vTmp.vz;
    PopMatrix();
}
// Rebuilds the battle view matrix from the three slot vectors, nudges its translation by the
// draw scale, then hands it to the slot draw with the render state's depth and prim index.
//
// Two spellings here are load-bearing. The render state is reached in two steps
// (u8 base, then base + BATTLE_RENDER_STATE_OFFSET) because one expression folds 0x8000 into
// the symbol's la addend (220 bytes, 55 insns), and the two state words are read inline in the
// call rather than through locals: with locals, the work base and the 0x8000 constant swap
// registers against retail (89.98), while the call's own argument expansion gives retail's
// base->$v1 / constant->$v0 and its load placement.
void BattleDrawSlotVectors(void) {
    s32 *pViewTrans;
    u8 *pStateBase;
    BattleDrawState *pState;

    BattleBuildMatrixFromThreeVectors(&g_BattleViewMatrix, &g_BattleSlotVectors, &g_BattleSlotVectorsB,
                                      &D_800C3730);
    // retail reaches the matrix translation from a base 0x20 below the matrix (that addend is
    // retail's own; the plain g_BattleViewMatrix.t[i] spelling is 224 bytes, one insn short)
    pViewTrans = (s32 *)((u8 *)&g_BattleViewMatrix - 0x20);
    pViewTrans[0xD] += g_BattleDrawScaleX.vx;
    pViewTrans[0xE] += g_BattleDrawScaleX.vy;
    pViewTrans[0xF] += g_BattleDrawScaleX.vz;
    if (g_BattleSlotDrawSuppressed == 0) {
        pStateBase = g_BattleStateWork;
        pState = (BattleDrawState *)(pStateBase + BATTLE_RENDER_STATE_OFFSET);
        func_800A4654(&g_BattleViewMatrix, NULL, NULL, pState->unkC54, pState->unkC84,
                      &g_BattleSlotVectors, &g_BattleSlotVectorsB, 0x1000);
    }
}

// The animation-task tick's state half: the switch fills the two group positions for
// the current state, the depth-cued block nudges the slot vectors along the gap, and the
// tail derives the frame's rotation and distance from that gap. Three things here are
// load-bearing rather than stylistic: `case 0: break;` because that case count is what
// makes cc1 emit retail's beq/slti chain instead of a pivot-2 tree, the IVEC3 word reads
// because gcc's store-high-part peephole turns `sh (sra (lw p) 16)` into retail's
// `lh 2/6/A`, and `gap[0] | gap[2] | gap[1]` because retail's OR tree tests
// the horizontal pair before y.
//
// Stack layout: retail's frame puts the case-3 SVECTOR pair AND the depth-cue vector in
// the same slot at 0x10, which is what block scoping both of them here does - this cc1
// shares a slot only between sibling blocks, and function-scope locals take the low
// slots first. The tail's VECTORs therefore sit in their own block behind two dead ones:
// retail's frame has 16-byte holes at 0x20, 0x30 and 0x50, and a declared-but-unused
// local of that size is the only thing that reproduces them.
void BattleUpdateAnimFrame(void) {
    IVEC3 *pSource;
    s16 *pStates;
    s32 horizLen;

    switch (g_BattleAnimState) {
    case 0:
        break;
    case 1:
        func_800BC460(g_BattleAnimStateId);
        break;
    case 2:
        g_BattleAnimGroupStates[0] = g_BattleAnimPositionGroupA.x >> 16;
        g_BattleAnimGroupStates[1] = g_BattleAnimPositionGroupA.y >> 16;
        g_BattleAnimGroupStates[2] = g_BattleAnimPositionGroupA.z >> 16;
        g_BattleAnimGroupStates[4] = g_BattleAnimPositionGroupB.x >> 16;
        pStates = g_BattleAnimGroupStates + 4;
        pStates[1] = g_BattleAnimPositionGroupB.y >> 16;
        pStates[2] = g_BattleAnimPositionGroupB.z >> 16;
        break;
    case 3:
        {
            SVECTOR vecA;
            SVECTOR vecB;

            pSource = g_BattleAnimSweepPos;
            vecA.vx = pSource->x >> 16;
            vecB.vx = vecA.vx;
            vecA.vy = pSource->y >> 16;
            vecA.vz = pSource->z >> 16;
            // the angle sweeps the second vector off the first along the y/z plane
            vecB.vz = vecA.vz - rsin(g_BattleAnimSweepAngle) * g_BattleAnimSweepRadius / 4096;
            vecB.vy = vecA.vy - rcos(g_BattleAnimSweepAngle) * g_BattleAnimSweepRadius / 4096;
            g_BattleAnimFrame.groupA = vecB;
            g_BattleAnimFrame.groupB = vecA;
        }
        break;
    }

    if (g_BattleAnimStateFlags == 1) {
        s32 gap[3];

        // the depth cue value scales the gap, so a small gap does not move the slot
        gte_lddp(g_BattleGteDepthCueValue);
        gap[0] = g_BattleAnimFrame.groupA.vx - g_BattleSlotVectors.vx;
        gap[1] = g_BattleAnimFrame.groupA.vy - g_BattleSlotVectors.vy;
        gap[2] = g_BattleAnimFrame.groupA.vz - g_BattleSlotVectors.vz;
        gte_ldlvl(gap);
        gte_gpf12();
        gte_stlvl(gap);
        if ((gap[0] | gap[2] | gap[1]) != 0) {
            g_BattleSlotVectors.vx += gap[0];
            g_BattleSlotVectors.vy += gap[1];
            g_BattleSlotVectors.vz += gap[2];
        } else {
            // the group pointer is what keeps retail's second and third field reads on
            // the subobject address rather than on the frame's base register
            SVECTOR *pGroupA;

            pGroupA = &g_BattleAnimFrame.groupA;
            g_BattleSlotVectors.vx = pGroupA->vx;
            g_BattleSlotVectors.vy = pGroupA->vy;
            g_BattleSlotVectors.vz = pGroupA->vz;
        }
        gap[0] = g_BattleAnimFrame.groupB.vx - g_BattleSlotVectorsB.vx;
        gap[1] = g_BattleAnimFrame.groupB.vy - g_BattleSlotVectorsB.vy;
        gap[2] = g_BattleAnimFrame.groupB.vz - g_BattleSlotVectorsB.vz;
        gte_ldlvl(gap);
        gte_gpf12();
        gte_stlvl(gap);
        if ((gap[0] | gap[2] | gap[1]) != 0) {
            g_BattleSlotVectorsB.vx += gap[0];
            g_BattleSlotVectorsB.vy += gap[1];
            g_BattleSlotVectorsB.vz += gap[2];
        } else {
            SVECTOR *pGroupB;

            pGroupB = &g_BattleAnimFrame.groupB;
            g_BattleSlotVectorsB.vx = pGroupB->vx;
            g_BattleSlotVectorsB.vy = pGroupB->vy;
            g_BattleSlotVectorsB.vz = pGroupB->vz;
        }
    }

    {
        // the three dead VECTORs are retail's frame holes (see above)
        VECTOR spareA;
        VECTOR spareB;
        VECTOR delta;
        VECTOR spareC;
        VECTOR square;

        // the frame's rotation and distance are built from the slot vectors' gap
        delta.vx = g_BattleSlotVectorsB.vx - g_BattleSlotVectors.vx;
        delta.vy = g_BattleSlotVectorsB.vy - g_BattleSlotVectors.vy;
        delta.vz = g_BattleSlotVectorsB.vz - g_BattleSlotVectors.vz;
        Square0(&delta, &square);
        horizLen = SquareRoot0(square.vx + square.vz);
        g_BattleAnimFrame.distance = SquareRoot0(square.vx + square.vy + square.vz);
        g_BattleAnimFrame.rotation.y = -ratan2(delta.vz, delta.vx);
        g_BattleAnimFrame.rotation.x = -ratan2(delta.vy, horizLen);
        g_BattleAnimFrame.rotation.z = 0;
    }
}

void BattleFreeAnimTask(AnimTask *pTask) {
    SpriteData *pSprite;

    pSprite = pTask->task1.unk4;
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        if (g_BattleAnimOwnerTaskGroupA == pTask) {
            g_BattleAnimOwnerTaskGroupA = NULL;
            if (g_BattleAnimCommandsSuppressed == 0) {
                g_BattleAnimGroupStates[0] = g_BattleAnimSavedGroupStates[0];
                g_BattleAnimGroupStates[1] = g_BattleAnimSavedGroupStates[1];
                g_BattleAnimGroupStates[2] = g_BattleAnimSavedGroupStates[2];
            }
        }
    } else if (g_BattleAnimOwnerTaskGroupB == pTask) {
        g_BattleAnimOwnerTaskGroupB = NULL;
        if (g_BattleAnimCommandsSuppressed == 0) {
            g_BattleAnimGroupStatesB[0] = g_BattleAnimSavedGroupStatesB[0];
            g_BattleAnimGroupStatesB[1] = g_BattleAnimSavedGroupStatesB[1];
            g_BattleAnimGroupStatesB[2] = g_BattleAnimSavedGroupStatesB[2];
        }
    }
    if (((u32)pSprite->flags_0xAC.flags >> 5) & 1) {
        WorkListsRemoveEntriesForData(pTask);
    }
    TimerWorkListRemoveTask(pTask);
    WorkListRemoveTask(&pTask->task2);
    HeapFree(pTask);
    g_BattleActiveAnimTaskCount--;
    if (g_BattleActiveAnimTaskCount == 0) {
        BattleSetAnimState(g_BattlePendingAnimState);
    }
}
void BattleAnimTaskTick(AnimTask *pTask) {
    SpriteData *pSprite;

    pSprite = pTask->task1.unk4;
    AnimScriptTick(pSprite);
    SpriteApplyMovementStep(pSprite);
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        g_BattleAnimPositionGroupA.x = pSprite->position.x;
        g_BattleAnimPositionGroupA.y = pSprite->position.y;
        g_BattleAnimPositionGroupA.z = pSprite->position.z;
    } else {
        g_BattleAnimPositionGroupB.x = pSprite->position.x;
        g_BattleAnimPositionGroupB.y = pSprite->position.y;
        g_BattleAnimPositionGroupB.z = pSprite->position.z;
    }
    if (pSprite->pSpriteBytecode == NULL) {
        pTask->task1.onFreeCallback(pTask);
        return;
    }
    if ((((u32)pSprite->flags_0xAC.flags >> 6) & 1) == 0) {
        return;
    }
    AnimScriptTick(pSprite);
    SpriteApplyMovementStep(pSprite);
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        g_BattleAnimPositionGroupA.x = pSprite->position.x;
        g_BattleAnimPositionGroupA.y = pSprite->position.y;
        g_BattleAnimPositionGroupA.z = pSprite->position.z;
    } else {
        g_BattleAnimPositionGroupB.x = pSprite->position.x;
        g_BattleAnimPositionGroupB.y = pSprite->position.y;
        g_BattleAnimPositionGroupB.z = pSprite->position.z;
    }
    if (pSprite->pSpriteBytecode == NULL) {
        pTask->task1.onFreeCallback(pTask);
    }
}
void BattleInitAnimTask(AnimTask *pTask) {
    SpriteData *pSprite;
    AnimTask *pOwner;

    pSprite = &pTask->spriteData;
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        pOwner = g_BattleAnimOwnerTaskGroupA;
        if (pOwner != NULL) {
            if ((u16)pOwner->spriteData.curSpriteFrame != 1 && (u16)pSprite->curSpriteFrame == 1) {
                pOwner->task1.onFreeCallback(pOwner);
                g_BattleAnimOwnerTaskGroupA = pTask;
            } else {
                pSprite->animScriptWaitTimer = 0;
                pSprite->pSpriteBytecode = NULL;
            }
        } else {
            g_BattleAnimOwnerTaskGroupA = pTask;
            g_BattleAnimSavedGroupStates[0] = g_BattleAnimGroupStates[0];
            g_BattleAnimSavedGroupStates[1] = g_BattleAnimGroupStates[1];
            g_BattleAnimSavedGroupStates[2] = g_BattleAnimGroupStates[2];
        }
    } else {
        pOwner = g_BattleAnimOwnerTaskGroupB;
        if (pOwner != NULL) {
            if ((u16)pOwner->spriteData.curSpriteFrame != 1 && (u16)pSprite->curSpriteFrame == 1) {
                pOwner->task1.onFreeCallback(pOwner);
                g_BattleAnimOwnerTaskGroupB = pTask;
            } else {
                pSprite->animScriptWaitTimer = 0;
                pSprite->pSpriteBytecode = NULL;
            }
        } else {
            g_BattleAnimOwnerTaskGroupB = pTask;
            g_BattleAnimSavedGroupStatesB[0] = g_BattleAnimGroupStatesB[0];
            g_BattleAnimSavedGroupStatesB[1] = g_BattleAnimGroupStatesB[1];
            g_BattleAnimSavedGroupStatesB[2] = g_BattleAnimGroupStatesB[2];
        }
    }
    g_BattleActiveAnimTaskCount++;
    if (((u32)pSprite->flags_0xAC.flags >> 2) & 1) {
        pSprite->direction = 0x800;
    } else {
        pSprite->direction = 0;
    }
    WorkListTaskSetOnFreeCallback(pTask, BattleFreeAnimTask);
    TimerWorkListSetTaskCallback(pTask, BattleAnimTaskTick);
    BattleSetAnimState(2);
}
// case 4 before case 2: this gcc emits switch bodies in source order.

void BattleSetAnimState(s32 state) {
    s16 *pGroupBStates;

    g_BattleAnimState = state;
    g_BattleAnimStateFlags = 1;
    switch (state) {
    case 4:
        g_BattleAnimStateFlags = 5;
        break;
    case 2:
        g_BattleAnimPositionGroupA.x = g_BattleAnimGroupStates[0] << 16;
        g_BattleAnimPositionGroupA.y = g_BattleAnimGroupStates[1] << 16;
        g_BattleAnimPositionGroupA.z = g_BattleAnimGroupStates[2] << 16;
        // the original walks a pointer for the second group: retail adds 8 to the
        // table base and reads the following angles off the new address
        pGroupBStates = g_BattleAnimGroupStates + 4;
        g_BattleAnimPositionGroupB.x = pGroupBStates[0] << 16;
        g_BattleAnimPositionGroupB.y = pGroupBStates[1] << 16;
        g_BattleAnimPositionGroupB.z = pGroupBStates[2] << 16;
        break;
    default:
        if (g_BattleAnimOwnerTaskGroupA != NULL) {
            g_BattleAnimOwnerTaskGroupA->task1.onFreeCallback(g_BattleAnimOwnerTaskGroupA);
            g_BattleAnimOwnerTaskGroupA = NULL;
        }
        if (g_BattleAnimOwnerTaskGroupB != NULL) {
            g_BattleAnimOwnerTaskGroupB->task1.onFreeCallback(g_BattleAnimOwnerTaskGroupB);
            g_BattleAnimOwnerTaskGroupB = NULL;
        }
        break;
    }
}

void BattleSetAnimTaskDoneState(s32 value) {
    g_BattlePendingAnimState = value;
}
void BattleBeginAnimTask(u8 *pEntry) {
    if (g_BattleAnimCommandsSuppressed == 0) {
        BattleSetAnimState(1);
        func_800BC460((s32)pEntry);
    }
    D_80059454 = D_800C3CDC;
}
void BattleSetAnimTaskShort(s16 value) {
    D_800C3740 = value;
}

// The battle sprite of each actor slot, at the tail of g_BattleStateWork.
typedef struct {
    /* 0x0000 */ u8 unk0[0x8C8C];
    /* 0x8C8C */ SpriteData *sprites[BATTLE_ACTOR_SLOT_COUNT];
} BattleSpriteSlots; // Size: 0x8CB8

static inline void BattleCopyVector(SVECTOR *pDst, SVECTOR *pSrc) {
    pDst->vx = pSrc->vx;
    pDst->vy = pSrc->vy;
    pDst->vz = pSrc->vz;
}

// Frames the battle view on the sprites of the slots in actorMask: aims at the middle of
// their bounding box, projects each one from there and backs off far enough to fit the
// widest of them on screen.
void func_800BC460(u32 actorMask) {
    VECTOR total;
    SVECTOR groupA;
    SVECTOR groupB;
    MATRIX frameMatrix;
    VECTOR projected;
    SVECTOR vertex;
    SVECTOR sxy;
    SVECTOR zeroVec;
    long gteOut[2];
    MATRIX nearMatrix;
    VECTOR nearScreen;
    SVECTOR nearVec;
    MATRIX farMatrix;
    VECTOR farScreen;
    SVECTOR farVec;
    SpriteData *pSprite;
    s32 i;
    u16 bit;
    s32 spriteCount;
    s32 maxX;
    s32 minX;
    s32 maxY;
    s32 minY;
    s32 maxZ;
    s32 minZ;
    s32 distance;
    s32 radius;
    s32 scale;

    memset(&total, 0, sizeof(total));
    distance = 0;
    g_BattleAnimStateId = actorMask;
    for (i = 0, spriteCount = 0, bit = actorMask; i != BATTLE_ACTOR_SLOT_COUNT; i++, bit >>= 1) {
        if ((bit & 1) != 0 && ((BattleSlotWorkRow *)g_BattleStateWork)[i].unk7 == 0) {
            pSprite = ((BattleSpriteSlots *)g_BattleStateWork)->sprites[i];
            if (pSprite != NULL) {
                spriteCount++;
                total.vx += pSprite->position.x >> 1;
                total.vy += pSprite->position.y >> 1;
                total.vz += pSprite->position.z >> 1;
            }
        }
    }
    if (spriteCount == 0) {
        return;
    }
    total.vx = total.vx / spriteCount * 2;
    total.vy = total.vy / spriteCount * 2;
    total.vz = total.vz / spriteCount * 2;
    maxX = minX = total.vx;
    maxZ = minZ = total.vz;
    maxY = minY = total.vy;

    for (i = 0, bit = actorMask; i != BATTLE_ACTOR_SLOT_COUNT; i++, bit >>= 1) {
        if ((bit & 1) != 0 && ((BattleSlotWorkRow *)g_BattleStateWork)[i].unk7 == 0) {
            pSprite = ((BattleSpriteSlots *)g_BattleStateWork)->sprites[i];
            if (pSprite != NULL) {
                if (maxX < pSprite->position.x) {
                    maxX = pSprite->position.x;
                }
                if (pSprite->position.x < minX) {
                    minX = pSprite->position.x;
                }
                if (maxZ < pSprite->position.z) {
                    maxZ = pSprite->position.z;
                }
                if (pSprite->position.z < minZ) {
                    minZ = pSprite->position.z;
                }
                if (maxY < pSprite->position.y) {
                    maxY = pSprite->position.y;
                }
                if (pSprite->position.y < minY) {
                    minY = pSprite->position.y;
                }
            }
        }
    }
    total.vx = (minX + maxX) / 2;
    total.vy = (maxY + minY) / 2;
    total.vz = (minZ + maxZ) / 2;
    total.vx >>= 16;
    total.vy >>= 16;
    total.vz >>= 16;
    RotMatrixZYX((SVECTOR *)&D_800C3740, &frameMatrix);
    zeroVec.vx = 0;
    zeroVec.vy = 0;
    zeroVec.vz = ReadGeomScreen() * 8;
    ApplyMatrix(&frameMatrix, &zeroVec, &projected);
    groupA.vx = total.vx;
    groupA.vy = total.vy;
    groupA.vz = total.vz;
    groupB.vx = total.vx;
    groupB.vy = total.vy;
    groupB.vz = total.vz;
    groupA.vx -= projected.vx;
    groupA.vy += projected.vy;
    groupA.vz -= projected.vz;
    BattleBuildMatrixFromThreeVectors(&frameMatrix, &groupA, &groupB, &D_800C3730);
    SetRotMatrix(&frameMatrix);
    SetTransMatrix(&frameMatrix);
    for (i = 0, bit = actorMask; i != BATTLE_ACTOR_SLOT_COUNT; i++, bit >>= 1) {
        if ((bit & 1) != 0 && ((BattleSlotWorkRow *)g_BattleStateWork)[i].unk7 == 0) {
            pSprite = ((BattleSpriteSlots *)g_BattleStateWork)->sprites[i];
            if (pSprite != NULL) {
                vertex.vx = pSprite->position.x >> 16;
                vertex.vy = pSprite->position.y >> 16;
                vertex.vz = pSprite->position.z >> 16;
                RotTransPers(&vertex, (long *)&sxy, &gteOut[0], &gteOut[1]);
                sxy.vx -= 160;
                sxy.vy -= 164;
                sxy.vx <<= 2;
                sxy.vy <<= 2;
                radius = sxy.vx * sxy.vx;
                radius += sxy.vy * sxy.vy;
                if (distance < radius) {
                    distance = radius;
                }

                if (((BattleSlotWorkRow *)g_BattleStateWork)[i].unk8 != 0 && D_800C3688 == 0) {
                    vertex.vy -= pSprite->field_0x36;
                    RotTransPers(&vertex, (long *)&sxy, &gteOut[0], &gteOut[1]);
                    sxy.vx -= 160;
                    sxy.vy -= 164;
                    sxy.vx <<= 2;
                    sxy.vy <<= 2;
                    radius = sxy.vx * sxy.vx;
                    radius += sxy.vy * sxy.vy;
                    if (distance < radius) {
                        distance = radius;
                    }
                }
            }
        }
    }
    distance = SquareRoot0(distance);
    if (distance < BATTLE_ANIM_RADIUS_MAX) {
        RotMatrixZYX((SVECTOR *)&D_800C3740, &nearMatrix);
        nearVec.vx = 0;
        nearVec.vy = 0;
        nearVec.vz = ReadGeomScreen() * 2;
        *(s32 *)&D_800C3CDC = ReadGeomScreen() * 2;
        // the projected vertex and its screen point are done with, and hold the result
        ApplyMatrix(&nearMatrix, &nearVec, (VECTOR *)&vertex);
        groupA.vx = total.vx;
        groupA.vy = total.vy;
        groupA.vz = total.vz;
        groupB.vx = total.vx;
        groupB.vy = total.vy;
        groupB.vz = total.vz;
        groupA.vx -= ((VECTOR *)&vertex)->vx;
        groupA.vy += ((VECTOR *)&vertex)->vy;
        groupA.vz -= ((VECTOR *)&vertex)->vz;
        BattleCopyVector(&g_BattleAnimFrame.groupA, &groupA);
        BattleCopyVector(&g_BattleAnimFrame.groupB, &groupB);
    } else {
        scale = distance * 0x4000 / BATTLE_ANIM_RADIUS_MAX;
        scale *= 2;
        scale *= ReadGeomScreen();
        scale >>= 14;
        *(s32 *)&D_800C3CDC = scale;
        RotMatrixZYX((SVECTOR *)&D_800C3740, &farMatrix);
        farVec.vx = 0;
        farVec.vy = 0;
        farVec.vz = scale;
        ApplyMatrix(&farMatrix, &farVec, &nearScreen);
        groupA.vx = total.vx;
        groupA.vy = total.vy;
        groupA.vz = total.vz;
        groupB.vx = total.vx;
        groupB.vy = total.vy;
        groupB.vz = total.vz;
        groupA.vx -= nearScreen.vx;
        groupA.vy += nearScreen.vy;
        groupA.vz -= nearScreen.vz;
        BattleCopyVector(&g_BattleAnimFrame.groupA, &groupA);
        BattleCopyVector(&g_BattleAnimFrame.groupB, &groupB);
    }
}

void BattleSetAnimState4(void) {
    if (g_BattleAnimCommandsSuppressed == 0) {
        BattleSetAnimState(4);
    }
}

void BattleSetAnimState1(void) {
    if (g_BattleAnimCommandsSuppressed == 0) {
        BattleSetAnimState(1);
    }
}

void BattleSetSpriteColorFromAngle(u8 *pEntry, s32 angle) {
    s32 color;

    color = rcos(angle << 6);
    color += 0x1000;
    color >>= 6;
    color += 0x80;
    if (color >= 0x100) {
        color = 0xFF;
    }
    pEntry[0x28] = color;
    pEntry[0x29] = color;
    pEntry[0x2A] = color;
    func_8001F6B0(pEntry);
}
void BattleFreeSpriteColorTask(void) {
    BattleSpriteColorTask *pTask;

    pTask = g_BattleSpriteColorTask;
    if (pTask != NULL) {
        pTask->pSpriteData->prim |= 1;
        TimerWorkListRemoveTask(pTask);
        HeapFree(pTask);
        g_BattleSpriteColorTask = NULL;
    }
}

void BattleSpriteColorTaskTick(BattleSpriteColorTask *pTask) {
    s32 color;
    s32 angle;
    SpriteData *pSpriteData;
    /* the incoming $a0 only survives the angle load; the rest reads a saved copy */
    BattleSpriteColorTask *pSaved = pTask;

    angle = pTask->angle << 6;
    pSpriteData = pSaved->pSpriteData;
    color = rcos(angle);
    color += 0x1000;
    color >>= 6;
    color += 0x80;
    if (color >= 0x100) {
        color = 0xFF;
    }
    pSpriteData->red = color;
    color = rsin(angle);
    color += 0x1000;
    color >>= 6;
    color += 0x80;
    if (color >= 0x100) {
        color = 0xFF;
    }
    pSpriteData->green = color;
    pSpriteData->blue = color;
    func_8001F6B0(pSpriteData);
    pSaved->angle += 1;
}
