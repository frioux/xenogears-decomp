#include "common.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "battle/actor.h"
#include "system/math.h"

// Bits of a model-part transform command's flags byte: bits 0-2 pick the component,
// 0x20/0x40 add the node's current component to the start/target, 0x80 recurses.
#define BATTLE_NODE_COMPONENT_MASK 7
#define BATTLE_NODE_OFFSET_ADD_CURRENT 0x20
#define BATTLE_NODE_OFFSET_ADD_TARGET 0x40
#define BATTLE_NODE_RECURSIVE 0x80
// g_BattleCameraTweens holds the blocks BattleAllocBlock hands out, one per camera value.
#define BATTLE_BLOCK_SLOT_COUNT 9

extern u8 g_BattleCameraTweenTag;
extern u8 g_BattleCameraTweenStatus;
extern u8 g_BattleCameraTweenSnap;
extern s16 g_BattleCameraTweenYaw;
extern s16 g_BattleCameraTweenPitch;
extern s16 g_BattleCameraTweenDistance;
extern u16 g_BattleCameraTweenHeight;
extern s16 g_BattleCameraTweenLookAtYaw;
extern s16 g_BattleCameraTweenLookAtDistance;
extern u16 g_BattleCameraTweenLookAtHeight;
extern SVECTOR g_BattleCameraEye[];
extern SVECTOR g_BattleCameraLookAt;

extern u8 g_BattleCameraScriptSuppressed;
extern u16 g_BattleCommandActorMask;
extern u8 g_BattleCurrentActorSlot;
extern u8 g_BattleActorShadowsEnabled;
extern BattleBlock *g_BattleCameraTweens[];
extern s32 g_BattlePrimCursor;
extern s32 g_BattlePrimCount;
extern s32 g_BattleCommandRowIndex;
extern u8 g_BattleActorCommandIds[];
extern void *g_BattleStageData;

extern u_int HeapFree(void* pMem);
extern BattleBlock *BattleAllocBlock(u8 *pPool);
extern s32 BattleFreeBlock(s32, u8 *);
extern s32 BattleFindTriangleContainingPoint(SVECTOR *pPoint);
extern s32 BattleProjectPointOntoIndexedTriangle(s32 arg0, s32 index, s32 arg2);
extern s32 BattleFindGroundTriangle(s32 arg0, s32 arg1, s32 arg2);
extern void SoundRemoveSedsEntry(s32);
extern void BattleClearCameraTweens(void);
extern u8 g_BattleBlockPool[];
extern BattleActor *g_BattleActors[];
extern void BattleFreeActor(s32);
extern void BattleStartOrQueueActorAction(void *, void *, void *, void *);
extern void BattleRunFrame(void);
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ u16 z;
} BattleQueryPoint; // Size: 0x6

extern s32 BattlePushPointOutOfActors(u16 *, BattleQueryPoint *);
extern s16 BattleGetCameraGroundHeight(s32 quadIndex);

typedef struct BattleModelNode BattleModelNode;

// Node of a 0x7C-stride hierarchy whose element 0 heads the list.
typedef struct {
    /* 0x0 */ u8 pad0[0x4];
    /* 0x4 */ BattleModelNode *pNodes;
    /* 0x8 */ u8 pad8[0x58];
    /* 0x60 */ s16 groundY; // replaces the node offset's y when the part asks for it
} BattleModel;

struct BattleModelNode {
    /* 0x00 */ BattleModelNode *pParent;
    /* 0x04 */ u8 doTransform;
    /* 0x05 */ u8 doRotate;
    /* 0x06 */ u8 pad6;
    /* 0x07 */ u8 isVisible;
    /* 0x08 */ u8 pad8[0x2];
    /* 0x0A */ u16 count;
    /* 0x0C */ MATRIX localTransform;
    /* 0x2C */ MATRIX globalTransform;
    /* 0x4C */ u16 scale[3];
    /* 0x52 */ u16 pad52;
    /* 0x54 */ u16 rot[3];
    /* 0x5A */ u16 pad5A;
    /* 0x5C */ s32 pos[3];
    /* 0x68 */ u8 pad68[0x8];
    /* 0x70 */ BattleBlock *pRotTween;
    /* 0x74 */ BattleBlock *pPosTween;
    /* 0x78 */ BattleBlock *pScaleTween;
}; // Size: 0x7C

// One 0x1C-byte row of the per-slot position table at g_BattleSlotPositions: x at +0, z at
// +2 and the height y at +4 (misc12.c reads the first two of a row as a 2D pair).
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
    /* 0x4 */ u16 y;
    /* 0x6 */ u8 unk6[0x16];
} BattleSlotPosition; // Size: 0x1C

extern BattleSlotPosition g_BattleSlotPositions[];

// Current frame published to the rest of the battle code.
typedef struct {
    /* 0x0 */ mem_addr parts;
    /* 0x4 */ mem_addr partCount;
    /* 0x8 */ mem_addr normals;
    /* 0xC */ mem_addr unkC;
    /* 0x10 */ mem_addr prims;
    /* 0x14 */ s32 primCount;
    /* 0x18 */ s32 flags;
} BattleFrame; // Size: 0x1C

// Streamed battle data; only the fields this unit reads are named.
typedef struct {
    /* 0x0 */ u8 pad0[0x34C];
    /* 0x34C */ s16 maxX;
    /* 0x34E */ s16 minX;
    /* 0x350 */ s16 minZ;
    /* 0x352 */ s16 maxZ;
} BattleStreamData;

extern BattleFrame g_BattleCurrentModelFrame[];

s16 BattleComputeLocalAxisCoordinate(s32 *pAxis, VECTOR *pV0, VECTOR *pV1, s32 divisor) {
    s32 normal[3];
    s32 dot;
    s32 length;

    OuterProduct12(pV0, pV1, (VECTOR *)normal);
    dot = normal[0] * pAxis[0] + normal[1] * pAxis[1] + normal[2] * pAxis[2];
    length = SquareRoot0(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]) + 1;
    dot = (dot << 4) / length;
    dot = (dot << 8) / divisor;
    return dot;
}

s32 BattleFindFirstActorInMask(void) {
    s32 i;

    for (i = 0; i < 13; i++) {
        if ((g_BattleCommandActorMask >> i) & 1) {
            break;
        }
    }
    return i;
}
s32 BattleResolveTargetSlot(BattleActor *pActor, u32 id, u16 *pOut) {
    if ((id & 0xFF) == 0xFF) {
        id = BattleFindFirstActorInMask();
    } else if ((id & 0xFF) == 0xFE) {
        id = g_BattleCurrentActorSlot;
    } else if ((id & 0xFF) == 0xFD || (id & 0xFF) == 0xF9) {
        id = pActor->actorSlot;
    } else if ((id & 0xFF) == 0xFC) {
        id = pActor->linkedActorSlot;
    } else if ((id & 0xFF) == 0xFA) {
        id = 0x1F;
    } else if ((id & 0xFF) == 0xF8) {
        id = pActor->actorSlot * 2 + 0xD;
    } else if ((id & 0xFF) == 0xF7) {
        id = pActor->actorSlot * 2 + 0xE;
    }
    *pOut = 1 << (id & 0xFF);
    return id & 0xFF;
}
extern BattleTableEntry g_BattleSlotAffinityFlags[];
extern u8 BattleGetActorActionConditionMask(u8);

s32 BattleGetActorActionEntry(BattleActor *pActor, u32 id, s32 *pOut) {
    u32 code = id;
    u8 conditions;

    *pOut = 0;
    if ((code & 0xFF) >= 0xFE) {
        if ((code & 0xFF) == 0xFF) {
            conditions = BattleGetActorActionConditionMask(pActor->actorSlot);
            if ((conditions & 4) && (pActor->flags4A & 0x100)) {
                pActor->commands[0] = 0x1B;
            } else if ((conditions & BATTLE_ACTION_CONDITION_LOW_HP) && (pActor->flags4A & 0x80)) {
                if (!(g_BattleSlotAffinityFlags[pActor->actorSlot].flags & 1)) {
                    pActor->commands[0] = 6;
                }
            } else if (!(pActor->flags4A & 0x400)) {
                pActor->commands[0] = 1;
            }
            if (conditions & 1) {
                pActor->commands[0] |= 0x80;
            }
        }
        code = pActor->commands[0] & 0x7F;
        *pOut = pActor->commands[0] & 0x80;
    }
    if ((code & 0xFF) < 0x40) {
        return ((s32 *)(u32)pActor->pActionTableLow)[(code & 0xFF) + 1];
    }
    return ((s32 *)(u32)pActor->pActionTableHigh)[(code & 0xFF) - 0x3F];
}
// Queues a transform command on pNode (and, with flag 0x80, on every child) and
// applies the command's target transform to the node when it is issued directly
// (command < 2). flags & 7 selects which component the command drives: 0 rotation,
// 1 position, otherwise scale; flags & 0x20 / & 0x40 add the node's current
// component to the target / reference vector.
void BattleModelQueueTransformCommand(BattleModel *pModel, u8 *pPool, BattleModelNode *pNode, u8 flags, u8 command, u8 tag,
                   u8 blockFlags, s16 x, s16 y, s16 z, s16 dx, s16 dy, s16 dz, s16 duration) {
    u8 component;
    BattleBlock *pBlock;
    BattleModelNode *pChild;
    u16 addX;
    u16 addY;
    u16 addZ;
    u16 dstX;
    u16 dstY;
    u16 dstZ;
    s32 i;

    component = flags & BATTLE_NODE_COMPONENT_MASK;
    if (component == 0) {
        pBlock = pNode->pRotTween;
    } else if (component == 1) {
        pBlock = pNode->pPosTween;
    } else {
        pBlock = pNode->pScaleTween;
    }
    if (pBlock == NULL) {
        pBlock = BattleAllocBlock(pPool);
    }
    if (pBlock != NULL) {
        pBlock->inUse = 1;
        pBlock->flags = blockFlags;
        pBlock->opcode = command + 3;
        pBlock->tag = tag;
        if (flags & BATTLE_NODE_OFFSET_ADD_CURRENT) {
            if (component == 0) {
                addX = pNode->rot[0];
                addY = pNode->rot[1];
                addZ = pNode->rot[2];
            } else if (component == 1) {
                addX = pNode->pos[0];
                addY = pNode->pos[1];
                addZ = pNode->pos[2];
            } else {
                addX = pNode->scale[0];
                addY = pNode->scale[1];
                addZ = pNode->scale[2];
            }
        } else {
            addX = 0;
            addY = 0;
            addZ = 0;
        }
        if (flags & BATTLE_NODE_OFFSET_ADD_TARGET) {
            if (component == 0) {
                dstX = pNode->rot[0];
                dstY = pNode->rot[1];
                dstZ = pNode->rot[2];
            } else if (component == 1) {
                dstX = pNode->pos[0];
                dstY = pNode->pos[1];
                dstZ = pNode->pos[2];
            } else {
                dstX = pNode->scale[0];
                dstY = pNode->scale[1];
                dstZ = pNode->scale[2];
            }
        } else {
            dstX = 0;
            dstY = 0;
            dstZ = 0;
        }
        pBlock->startX = x + addX;
        pBlock->startY = y + addY;
        pBlock->startZ = z + addZ;
        if (command == 0) {
            pBlock->targetX = dx + dstX - pBlock->startX;
            pBlock->targetY = dy + dstY - pBlock->startY;
            pBlock->targetZ = dz + dstZ - pBlock->startZ;
        } else {
            pBlock->targetX = dx + dstX;
            pBlock->targetY = dy + dstY;
            pBlock->targetZ = dz + dstZ;
        }
        pBlock->curFrame = 0;
        pBlock->endFrame = duration;
        if (component == 0) {
            if (command < 2) {
                pNode->rot[0] = pBlock->startX;
                pNode->rot[1] = pBlock->startY;
                pNode->rot[2] = pBlock->startZ;
            }
            pNode->pRotTween = pBlock;
        } else if (component == 1) {
            if (command < 2) {
                pNode->pos[0] = pBlock->startX;
                pNode->pos[1] = pBlock->startY;
                pNode->pos[2] = pBlock->startZ;
            }
            pNode->pPosTween = pBlock;
        } else {
            if (command < 2) {
                pNode->scale[0] = pBlock->startX;
                pNode->scale[1] = pBlock->startY;
                pNode->scale[2] = pBlock->startZ;
            }
            pNode->pScaleTween = pBlock;
        }
    }
    if (flags & BATTLE_NODE_RECURSIVE) {
        pChild = pModel->pNodes;
        for (i = 1; i < pModel->pNodes->count; i++) {
            pChild++;
            if (pChild->pParent == pNode) {
                BattleModelQueueTransformCommand(pModel, pPool, pChild, flags & 0xFF, command, tag, blockFlags, x, y, z, dx, dy, dz,
                              duration);
            }
        }
    }
}
void BattleSetPartVisibility(BattleModel *pModel, BattleModelNode *pNode, s32 flags) {
    BattleModelNode *pChild;
    s32 i;

    pNode->isVisible = flags & 1;
    if (flags & BATTLE_NODE_RECURSIVE) {
        pChild = pModel->pNodes;
        for (i = 1; i < pModel->pNodes->count; i++) {
            pChild++;
            if (pChild->pParent == pNode) {
                BattleSetPartVisibility(pModel, pChild, flags);
            }
        }
    }
}

// Callback the work list runs every frame (TimerWorkListSetTaskCallback).
typedef void (*BattleWorkCallback)(void *pTask);

// Appended block of the per-part task func_80023FD8 allocates (same layout as
// lib_gear's LibGearJointTask). Its byte offset is the s16 at +0xBE of the task,
// which is the sprite's allocatedDataSize.
typedef struct {
    /* 0x0  */ u8 unk0[0x4];
    /* 0x4  */ BattleWorkCallback pChainCallback; // the callback BattleSpriteFollowPartTask chains to
    /* 0x8  */ BattleModel *pModel;
    /* 0xC  */ s16 partIndex;
    /* 0xE  */ s16 useGroundY; // non-zero: the model's ground replaces the offset's y
    /* 0x10 */ SVECTOR offset;
} BattlePartNode; // Size: 0x18

// Per-part data BattleCreateModelPartTask copies into the node it creates.
typedef struct {
    /* 0x0  */ u8 unk0[0x5];
    /* 0x5  */ u8 partIndex;
    /* 0x6  */ u16 offsetX;
    /* 0x8  */ u16 offsetY;
    /* 0xA  */ u16 offsetZ;
    /* 0xC  */ u8 useGroundY;
    /* 0xD  */ u8 padD[0x6];
    /* 0x13 */ u8 followPart; // non-zero: installs BattleSpriteFollowPartTask as the task callback
} BattlePartInfo; // Size: 0x14

// Task func_80023FD8 allocates for one part: a SpriteData at +0x38 and, at the
// byte offset the sprite records in its allocatedDataSize (+0xBE), the appended
// BattlePartNode above.
typedef struct {
    /* 0x00 */ u8 unk0[0x38];
    /* 0x38 */ SpriteData sprite;
} BattlePartTask;

extern BattlePartTask *func_80023FD8(s32 animIndex, void *pAnimFile, void *pOffset, s32 nodeSize);
extern void SpriteSetDirection(SpriteData *pSprite, s16 direction);
extern void func_800223B0(SpriteData* pSpriteData, s32 animId);
extern void SpriteSetScale(SpriteData *pSprite, s16 scale);
extern BattleWorkCallback WorkListTaskGetTaskCallback(void *pTask);
extern void TimerWorkListSetTaskCallback(void *pTask, BattleWorkCallback pCallback);
extern void BattleSpriteFollowPartTask(void *pTask);

void BattleCreateModelPartTask(void *pAnimFile, s32 animIndex, void *pOffset, s16 direction, s16 scale,
                               BattlePartInfo *pInfo, BattleModel *pModel) {
    BattlePartTask *pTask;
    SpriteData *pSprite;
    BattlePartNode *pNode;

    pTask = func_80023FD8(animIndex, pAnimFile, pOffset, sizeof(BattlePartNode));
    pSprite = &pTask->sprite;
    SpriteSetDirection(pSprite, direction);
    func_800223B0(pSprite, direction);
    SpriteSetScale(pSprite, scale);
    pNode = (BattlePartNode *)((u8 *)pTask + pSprite->allocatedDataSize);
    pNode->pModel = pModel;
    pNode->partIndex = pInfo->partIndex;
    if (pInfo->followPart != 0) {
        pNode->pChainCallback = WorkListTaskGetTaskCallback(pTask);
        TimerWorkListSetTaskCallback(pTask, BattleSpriteFollowPartTask);
        pNode->offset.vx = pInfo->offsetX;
        pNode->offset.vy = pInfo->offsetY;
        pNode->offset.vz = pInfo->offsetZ;
        pNode->useGroundY = pInfo->useGroundY;
    }
}

void BattleSpriteFollowPartTask(void *pTaskRaw) {
    BattlePartTask *pTask;
    BattlePartNode *pNode;
    MATRIX *pMatrix;
    LVEC3 vec;

    pTask = pTaskRaw;
    pNode = (BattlePartNode *)((u8 *)pTask + pTask->sprite.allocatedDataSize);
    pMatrix = PSX_SCRATCH;
    if (pNode->partIndex != 0) {
        CompMatrix(&pNode->pModel->pNodes[0].localTransform,
                   &pNode->pModel->pNodes[pNode->partIndex].globalTransform, pMatrix);
    } else {
        pMatrix = &pNode->pModel->pNodes[0].localTransform;
    }
    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    gte_ldv0(&pNode->offset);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(&vec);
    if (pNode->useGroundY != 0) {
        vec.y = pNode->pModel->groundY;
    }
    pTask->sprite.position.x = CONV_FROM_GTE(vec.x);
    pTask->sprite.position.y = CONV_FROM_GTE(vec.y);
    pTask->sprite.position.z = CONV_FROM_GTE(vec.z);
    pNode->pChainCallback(pTask);
}


void BattleSetPartTransform(BattleModel *pModel, BattleModelNode *pNode, char flags, s16 x, s16 y, s16 z) {
    BattleModelNode *pChild;
    s32 component;
    s32 i;

    component = flags & BATTLE_NODE_COMPONENT_MASK;
    if (component == 0) {
        if (flags & BATTLE_NODE_OFFSET_ADD_CURRENT) {
            pNode->rot[0] += x;
            pNode->rot[1] += y;
            pNode->rot[2] += z;
        } else {
            pNode->rot[0] = x;
            pNode->rot[1] = y;
            pNode->rot[2] = z;
        }
    } else if (component == 1) {
        if (flags & BATTLE_NODE_OFFSET_ADD_CURRENT) {
            pNode->pos[0] += x;
            pNode->pos[1] += y;
            pNode->pos[2] += z;
        } else {
            pNode->pos[0] = x;
            pNode->pos[1] = y;
            pNode->pos[2] = z;
        }
    } else if (flags & BATTLE_NODE_OFFSET_ADD_CURRENT) {
        pNode->scale[0] += x;
        pNode->scale[1] += y;
        pNode->scale[2] += z;
    } else {
        pNode->scale[0] = x;
        pNode->scale[1] = y;
        pNode->scale[2] = z;
    }
    pNode->doTransform = 1;
    pNode->doRotate = 1;
    if (flags & BATTLE_NODE_RECURSIVE) {
        pChild = pModel->pNodes;
        for (i = 1; i < pModel->pNodes->count; i++) {
            pChild++;
            if (pChild->pParent == pNode) {
                BattleSetPartTransform(pModel, pChild, flags, x, y, z);
            }
        }
    }
}

void BattleSnapActorToGround(BattleActor *pActor) {
    u8 groundPoint[0x10];
    s16 position[3];
    s16 index;

    position[0] = ((u16 *)pActor->pSprites->pos)[0];
    position[1] = ((u16 *)pActor->pSprites->pos)[2];
    position[2] = ((u16 *)pActor->pSprites->pos)[4];
    index = BattleFindGroundTriangle(position, pActor->groundTriangleIndex, 4);
    pActor->groundTriangleIndex = index;
    if (index < 0) {
        index = BattleFindTriangleContainingPoint(position);
        pActor->groundTriangleIndex = index;
    }
    BattleProjectPointOntoIndexedTriangle(position, pActor->groundTriangleIndex, groundPoint);
    pActor->groundY = position[1];
    if (pActor->skipGroundSnap == 0) {
        pActor->pSprites->pos[1] = position[1];
    }
}

void BattleFreeActorBuffer(BattleActor *pActor) {
    if (pActor->pBuffer != 0) {
        if (pActor->hasSedsEntry2 != 0) {
            SoundRemoveSedsEntry(((s32 *)pActor->pSoundBank2)[2]);
            pActor->hasSedsEntry2 = 0;
        }
        HeapFree((void *)pActor->pBuffer);
        pActor->pBuffer = 0;
        pActor->pActionTableHigh = 0;
    }
}

void BattleClearCameraTweens(void) {
    s32 i = BATTLE_BLOCK_SLOT_COUNT - 1;
    s32 *pSlot = (s32 *)&g_BattleCameraTweens[8];

    for (; i >= 0; i--) {
        *pSlot-- = 0;
    }
}

void BattleReleaseCameraTweens(s32 pPool) {
    s32 i;

    for (i = 0; i < BATTLE_BLOCK_SLOT_COUNT; i++) {
        if (g_BattleCameraTweens[i] != NULL) {
            BattleFreeBlock(pPool, g_BattleCameraTweens[i]);
        }
    }
    BattleClearCameraTweens();
}

void BattleSetCameraTween(u8 *pPool, s32 index, s32 opcode, s32 tag, s16 x, s16 y, s16 z, s16 dx,
                   s16 dy, s16 dz, s16 duration) {
    BattleBlock *pBlock;

    if (g_BattleCameraScriptSuppressed == 0) {
        if (g_BattleCameraTweens[index] == NULL) {
            g_BattleCameraTweens[index] = BattleAllocBlock(pPool);
        }
        pBlock = g_BattleCameraTweens[index];
        if (pBlock != NULL) {
            pBlock->inUse = 1;
            pBlock->flags = 0;
            pBlock->opcode = opcode;
            pBlock->tag = tag;
            pBlock->startX = x;
            pBlock->startY = y;
            pBlock->startZ = z;
            pBlock->targetX = dx;
            pBlock->targetY = dy;
            pBlock->targetZ = dz;
            pBlock->curFrame = 0;
            pBlock->endFrame = duration;
        }
    }
}
// Runs every queued movement command for `frames` frames. A block interpolates its sprite
// position from its start to its target and publishes the result: slots 0..6 into their
// own word, 7 and 8 into the camera eye and look-at vectors. A block whose tag is g_BattleCameraTweenTag reports
// to g_BattleCameraTweenStatus - bit 1 while it still runs, bit 2 once it has finished and been freed.
void BattleStepCameraTweens(s32 pPool, s32 frames, s32 unused, s32 quadIndex) {
    u16 eye[3];
    s32 i;
    u16 x;
    u16 y;
    u16 z;
    u16 outX;
    u16 outY;
    u16 outZ;
    u8 kind;
    s32 slot;
    s16 frame;
    s32 stepX;
    s32 stepY;
    s32 stepZ;
    s16 rateX;
    s16 rateY;
    s16 rateZ;
    s16 height;
    s32 orbitY;
    s32 orbitR;
    BattleBlock *pBlock;
    BattleBlock *pTween;
    BattleBlock *pSlotBlock;
    BattleActor *pActor;
    BattleSprite *pSprite;
    BattleActor *pTarget;
    BattleSprite *pTargetSprite;

    g_BattleCameraTweenStatus = 0;
    for (i = 0; i < frames; i++) {
        for (slot = 0; slot < 9; slot++) {
            pSlotBlock = g_BattleCameraTweens[slot];
            if (pSlotBlock == NULL) {
                continue;
            }
            pBlock = pSlotBlock;
            kind = pBlock->opcode;
            pTween = pBlock;
            if ((kind & 0xF) < 2) {
                // These two commands aim between two actors: targetX and targetZ
                // name them, targetY is a height taken off the result.
                pActor = g_BattleActors[pBlock->targetX];
                if (pActor != NULL) {
                    pSprite = pActor->pSprites;
                    x = (u16)pSprite->pos[0];
                    y = (u16)pSprite->pos[1] - (u16)pBlock->targetY;
                    z = (u16)pSprite->pos[2];
                } else {
                    x = g_BattleSlotPositions[pBlock->targetX].x;
                    y = g_BattleSlotPositions[pBlock->targetX].y - (u16)pBlock->targetY;
                    z = g_BattleSlotPositions[pBlock->targetX].z;
                }
                if (pTween->targetZ >= 0) {
                    pTarget = g_BattleActors[pTween->targetZ];
                    if (pTarget != NULL) {
                        pTargetSprite = pTarget->pSprites;
                        x = ((s16)x + pTargetSprite->pos[0]) / 2;
                        y = ((s16)y + pTargetSprite->pos[1] - pTween->targetY) / 2;
                        z = ((s16)z + pTargetSprite->pos[2]) / 2;
                    } else {
                        x = ((s16)x + g_BattleSlotPositions[pTween->targetZ].x) / 2;
                        y = ((s16)y + g_BattleSlotPositions[pTween->targetZ].y - pTween->targetY) / 2;
                        z = ((s16)z + g_BattleSlotPositions[pTween->targetZ].z) / 2;
                    }
                }
            } else {
                x = pBlock->targetX;
                y = pBlock->targetY;
                z = pBlock->targetZ;
            }
            if (slot == 7) {
                y -= g_BattleCameraTweenLookAtHeight;
                x += (-g_BattleCameraTweenLookAtDistance * rcos(g_BattleCameraTweenLookAtYaw)) / 4096;
                z += (-g_BattleCameraTweenLookAtDistance * rsin(g_BattleCameraTweenLookAtYaw)) / 4096;
            }
            if (slot == 8) {
                orbitY = (g_BattleCameraTweenDistance * rcos(g_BattleCameraTweenPitch)) / 4096;
                orbitR = (g_BattleCameraTweenDistance * rsin(g_BattleCameraTweenPitch)) / 4096;
                x += (-orbitR * rcos(g_BattleCameraTweenYaw)) / 4096;
                y += -orbitY - g_BattleCameraTweenHeight;
                z += (-orbitR * rsin(g_BattleCameraTweenYaw)) / 4096;
                eye[0] = x;
                eye[1] = y;
                eye[2] = z;
                if (BattlePushCameraOutOfActors((u16 *)&g_BattleCameraLookAt, eye) != 0) {
                    x = eye[0];
                    z = eye[2];
                }
                height = BattleGetCameraGroundHeight(quadIndex);
                if ((s16)y > (s16)height) {
                    y = height;
                }
            }
            if (g_BattleCameraTweenSnap != 0 && slot >= 7) {
                pTween->startX = x;
                pTween->startY = y;
                pTween->startZ = z;
            }
            switch (kind & 1) {
            case 0:
                frame = (s16)((u16)pBlock->curFrame + 1);
                stepX = ((s16)x - pTween->startX) * frame / pBlock->endFrame;
                stepY = ((s16)y - pTween->startY) * frame / pBlock->endFrame;
                stepZ = ((s16)z - pTween->startZ) * frame / pBlock->endFrame;
                outX = pTween->startX + stepX;
                outY = pTween->startY + stepY;
                outZ = pTween->startZ + stepZ;
                break;
            case 1:
                rateX = ((s16)x - pTween->startX) / pBlock->endFrame;
                rateY = ((s16)y - pTween->startY) / pBlock->endFrame;
                rateZ = ((s16)z - pTween->startZ) / pBlock->endFrame;
                outX = pTween->startX;
                outY = pTween->startY;
                outZ = pTween->startZ;
                if (!(rateX != 0 || rateY != 0 || rateZ != 0)) {
                    pBlock->curFrame = pBlock->endFrame;
                } else {
                    outX += rateX;
                    outY += rateY;
                    outZ += rateZ;
                    pBlock->curFrame = 0;
                }
                pTween->startX = outX;
                pTween->startY = outY;
                pTween->startZ = outZ;
                break;
            }
            pBlock->curFrame = (u16)pBlock->curFrame + 1;
            if ((s16)pBlock->curFrame >= pBlock->endFrame) {
                if (!(slot < 7)) {
                    pBlock->curFrame = pBlock->endFrame - 1;
                } else {
                    if (pBlock->tag == g_BattleCameraTweenTag) {
                        g_BattleCameraTweenStatus |= 2;
                    }
                    BattleFreeBlock(pPool, (u8 *)pBlock);
                    g_BattleCameraTweens[slot] = NULL;
                }
            } else {
                if (pBlock->tag == g_BattleCameraTweenTag) {
                    g_BattleCameraTweenStatus |= 1;
                }
            }
            switch (slot) {
            case 0:
                g_BattleCameraTweenYaw = outX;
                break;
            case 1:
                g_BattleCameraTweenLookAtYaw = outX;
                break;
            case 2:
                g_BattleCameraTweenPitch = outX;
                break;
            case 3:
                g_BattleCameraTweenDistance = outX;
                break;
            case 4:
                g_BattleCameraTweenLookAtDistance = outX;
                break;
            case 5:
                g_BattleCameraTweenLookAtHeight = outX;
                break;
            case 6:
                g_BattleCameraTweenHeight = outX;
                break;
            case 7:
                g_BattleCameraLookAt.vx = outX;
                g_BattleCameraLookAt.vy = outY;
                g_BattleCameraLookAt.vz = outZ;
                break;
            case 8:
                g_BattleCameraEye[0].vx = outX;
                g_BattleCameraEye[0].vy = outY;
                g_BattleCameraEye[0].vz = outZ;
                break;
            }
        }
    }
    g_BattleCameraTweenSnap = 0;
}

s16 BattleIsPointWithinBounds(s16 *pPos) {
    BattleStreamData *pData = g_BattleStageData;

    if (pPos[0] > pData->minX && pPos[0] < pData->maxX && pPos[2] > pData->minZ &&
        pPos[2] < pData->maxZ) {
        return 1;
    }
    return 0;
}
extern s16 g_BattleCameraGroundTriangle;
extern u16 g_BattleCameraGroundHeight;
extern s16 g_BattleCameraGroundQuadIndex;

// The ground height 0x200 units ahead of the camera position, on the line to its target; the
// last triangle found is kept as the next search's start.
s16 BattleGetCameraGroundHeight(s32 quadIndex) {
    u8 groundPoint[0x10];
    s16 vec[3];
    s16 result;
    s16 dx;
    s32 dy;
    s16 dz;
    s32 sx;
    s32 sy;
    s32 sz;
    s32 len;

    dx = g_BattleCameraLookAt.vx - g_BattleCameraEye[0].vx;
    dy = (g_BattleCameraLookAt.vy - g_BattleCameraEye[0].vy) / 4;
    dz = g_BattleCameraLookAt.vz - g_BattleCameraEye[0].vz;
    len = SquareRoot0(dx * dx + dy * dy + dz * dz) + 1;
    sx = (dx << 9) / len;
    sy = (dy << 9) / len;
    sz = (dz << 9) / len;
    vec[0] = g_BattleCameraEye[0].vx + sx;
    vec[1] = g_BattleCameraEye[0].vy + sy;
    vec[2] = g_BattleCameraEye[0].vz + sz;
    result = -1;
    if (BattleIsPointWithinBounds(vec) != 0 && quadIndex != g_BattleCameraGroundQuadIndex) {
        g_BattleCameraGroundQuadIndex = quadIndex;
        result = BattleFindGroundTriangle(vec, g_BattleCameraGroundTriangle, 5);
        if (result < 0) {
            result = BattleFindTriangleContainingPoint(vec);
        }
        if (result >= 0) {
            g_BattleCameraGroundTriangle = result;
        }
    }
    if (result >= 0) {
        BattleProjectPointOntoIndexedTriangle(vec, g_BattleCameraGroundTriangle, groundPoint);
        g_BattleCameraGroundHeight = vec[1];
    } else {
        vec[1] = g_BattleCameraGroundHeight;
    }
    return vec[1];
}

extern s32 BattleGetActorHeight(s32 index);
extern s32 BattleGetActorRadius(s32 index);

s32 BattlePushPointOutOfActors(u16 *pPos, BattleQueryPoint *pOut) {
    s32 i;
    u16 radius;
    s16 bestSlot;
    u16 bestRadius;
    u16 bestX;
    u16 bestZ;
    s32 x;
    s32 px;
    s32 pz;
    s32 z;
    s16 dx;
    s16 dz;
    s32 refY;
    s32 len;
    BattleActor **ppActor;
    BattleActor **pBase;

    bestSlot = -1;
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        radius = BattleGetActorRadius(i) + 0x80;
        pBase = g_BattleActors;
        ppActor = &pBase[i];
        if (*ppActor == NULL) {
            continue;
        }
        if ((*ppActor)->doUpdate == 0) {
            continue;
        }
        refY = pOut->y;
        if ((*ppActor)->pSprites->pos[1] - BattleGetActorHeight(i) >= refY) {
            continue;
        }
        if (bestSlot >= 0 && (s16)radius <= (s16)bestRadius) {
            continue;
        }
        px = (s16)pPos[0];
        pz = (s16)pPos[2];
        x = ((u16 *)(*ppActor)->pSprites->pos)[0] - px / 6;
        z = ((u16 *)(*ppActor)->pSprites->pos)[4] - pz / 6;
        dx = pOut->x - x;
        dz = pOut->z - z;
        len = SquareRoot0(dx * dx + dz * dz) + 1;
        if (len >= (s16)radius) {
            continue;
        }
        bestSlot = i;
        bestRadius = radius;
        bestX = x + dx * (s16)radius / len;
        bestZ = z + dz * (s16)radius / len;
    }
    if (bestSlot >= 0) {
        pOut->x = bestX;
        pOut->z = bestZ;
        return bestSlot + 1;
    } else {
        return 0;
    }
}
s32 BattlePushCameraOutOfActors(u16 *pTarget, u16 *pPoint) {
    s16 offset[3];
    s32 len;

    offset[0] = pTarget[0] - pPoint[0];
    offset[2] = pTarget[2] - pPoint[2];
    len = SquareRoot0(offset[0] * offset[0] + offset[2] * offset[2]) + 1;
    offset[0] = (offset[0] << 9) / len;
    offset[2] = (offset[2] << 9) / len;
    return BattlePushPointOutOfActors(offset, pPoint);
}
void BattlePushActorOutOfCircle(s32 index, s32 x, s32 z, s32 dist) {
    BattleActor **pBase = g_BattleActors;
    BattleActor **pp = &pBase[index];
    BattleSprite *pSprite;
    s32 dx;
    s32 dz;
    s32 len;
    s32 rem;
    s32 angle;
    u32 diff;

    pSprite = (*pp)->pSprites;
    dx = x - pSprite->pos[0];
    dz = z - pSprite->pos[2];
    len = SquareRoot0(dx * dx + dz * dz) + 1;
    if (len >= dist) {
        return;
    }
    angle = ratan2(dz, -dx);
    diff = (u32)(((*pp)->pSprites->rot[1] - angle) & 0xFFF) - 0x401;
    if (diff < 0x7FF) {
        angle += 0x800;
    }
    rem = dist - len;
    (*pp)->pSprites->pos[0] = x - dx * dist / len - rcos(angle) * rem / 4096;
    (*pp)->pSprites->pos[2] = z - dz * dist / len - rsin(angle) * rem / 4096;
}
s32 BattleIsActorResultAllowed(s32 slot, s32 mask) {
    s32 result = 0;
    s32 matched;
    u8 *pKinds = &g_BattleActorCommandIds[(g_BattleCommandRowIndex - 1) * 0x48];
    u8 kind = pKinds[slot];

    if (kind < 6) {
        switch (kind) {
        case 0:
        case 1:
            matched = mask & 1;
            break;
        case 5:
            matched = mask & 2;
            break;
        case 4:
            matched = mask & 4;
            break;
        case 2:
        case 3:
            matched = mask & 8;
            break;
        }
        if (matched == 0) {
            result = 1;
        }
    }
    if ((mask & 0xFF) == 0) {
        result = 1;
    }
    return result;
}
extern s32 BattleGetPendingTaskCount(void);
extern s32 ArchiveDataSync(void);
extern void ArchiveStopTransfer(s32);

void BattleWaitAndFreeActorBuffers(void) {
    s32 hasBuffer = 0;
    BattleActor **pBase = g_BattleActors;
    s32 isWaiting = 0;
    BattleActor *pActor;
    s32 i;
    BattleActor **ppActor;
    BattleActor **ppBase;

    for (;;) {
        isWaiting = 0;
        for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
            if (pBase[i] != NULL) {
                if (pBase[i]->isBusy != 0) {
                    isWaiting = 1;
                }
                if (pBase[i]->pBuffer != 0) {
                    hasBuffer = 1;
                }
            }
        }
        if (BattleGetPendingTaskCount() != 0) {
            isWaiting = 1;
        }
        if (isWaiting != 0) {
            BattleRunFrame();
            continue;
        }
        break;
    }
    if (hasBuffer == 0) {
        return;
    }
    ArchiveStopTransfer(0);
    isWaiting = 1;
    ppBase = g_BattleActors;
    while (isWaiting != 0) {
        if (ArchiveDataSync() == 0) {
            for (i = 0, ppActor = ppBase; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
                pActor = *ppActor++;
                if (pActor != NULL && pActor->pBuffer != 0) {
                    BattleFreeActorBuffer(pActor);
                }
            }
            isWaiting = 0;
        }
        if (isWaiting == 0) {
            break;
        }
        BattleRunFrame();
    }
}
void BattleEnableActorShadows(void) {
    g_BattleActorShadowsEnabled = 1;
}
void BattleRemoveOtherPartyActors(s32 slot) {
    s32 i;
    s32 isAnimating;
    BattleActor *pActor;

    for (i = 0; i < 3; i++) {
        if (i != slot) {
            BattleStartOrQueueActorAction(g_BattleActors[i], g_BattleActors[i], g_BattleBlockPool, 5);
        }
    }
    do {
        isAnimating = 0;
        for (i = 0; i < 3; i++) {
            if (i != slot) {
                pActor = g_BattleActors[i];
                if (pActor != NULL && (pActor->doUpdate != 0 || pActor->isBusy != 0)) {
                    isAnimating = 1;
                }
            }
        }
        BattleRunFrame();
    } while (isAnimating != 0);
    BattleRunFrame();
    for (i = 0; i < 3; i++) {
        if (i != slot) {
            BattleFreeActor(i);
        }
    }
}
