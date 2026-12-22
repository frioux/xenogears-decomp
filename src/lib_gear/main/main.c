#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"
#include "psyq/rand.h"
#include "system/memory.h"
#include "libgear/main.h"
#include "system/animation.h"

// Animation ids below LIBGEAR_ANIM_ID_HIGH_BASE are in Model::pEntryTableLow
// (indexed id + 1), and from it up in pEntryTableHigh (indexed id - 0x3F)
#define LIBGEAR_ANIM_ID_HIGH_BASE 0x40
#define LIBGEAR_ANIM_ID_HIGH_INDEX_OFFSET (LIBGEAR_ANIM_ID_HIGH_BASE - 1)

// From this id up the model's queued command names the animation
#define LIBGEAR_ANIM_ID_QUEUED_BASE 0xFE

// Animation ids below this one index Model::pAnimTable directly; from it up they come from
// the secondary wad, at index id - LIBGEAR_ANIM_WAD_INDEX_OFFSET
#define LIBGEAR_ANIM_ID_WAD_BASE 0x50
#define LIBGEAR_ANIM_WAD_INDEX_OFFSET 0x4E

// Psy-Q angles wrap at LIBGEAR_ANGLE_FULL_TURN, so this offset into rsin/rcos is a quarter turn
#define LIBGEAR_QUARTER_TURN 0x400
// A turn and its half: a difference of two angles is masked to a turn and folded into -half..+half
#define LIBGEAR_ANGLE_MASK 0xFFF
#define LIBGEAR_ANGLE_HALF_TURN 0x800
#define LIBGEAR_ANGLE_FULL_TURN 0x1000

// A byte of Model::commands: low 7 bits index the entry tables, bit 7 is a flag
#define LIBGEAR_MODEL_COMMAND_ID_MASK 0x7F
#define LIBGEAR_MODEL_COMMAND_FLAG 0x80

// Appended model/animation changes the queue holds
#define LIBGEAR_MODEL_COMMAND_QUEUE_MAX 5

// Model::flags bits
#define LIBGEAR_MODEL_FLAG_USE_WIDTH 0x8 // the width runs along the joint's x, else the depth along z
#define LIBGEAR_MODEL_FLAG_OWN_UPDATE 0x10 // keep doUpdate instead of inheriting the parent's

// ModelJointEntry index sentinels
#define LIBGEAR_JOINT_INDEX_NONE 0xFFFF // the joint has no model part
#define LIBGEAR_PARENT_INDEX_NONE 0xFFFF // the joint is the root

// Model::parentModelSlot value meaning the model inherits no parent transform
#define LIBGEAR_MODEL_SLOT_NONE 0xFF

// LibGearReleaseJointObjects flags: which queued object to release
#define LIBGEAR_JOINT_RELEASE_ROTATION 0x1
#define LIBGEAR_JOINT_RELEASE_TRANSLATION 0x2
#define LIBGEAR_JOINT_RELEASE_SCALE 0x4

// KeyframeBlock::flags: the channel this block carries no keyframes for
#define LIBGEAR_KEYFRAME_NO_ROTATION 0x1
#define LIBGEAR_KEYFRAME_NO_TRANSLATION 0x2

// LibGearSetJointTransform / LibGearSetJointFlag flags

// Which of the joint's vectors LibGearSetJointTransform drives; anything else is the scale
#define LIBGEAR_JOINT_CHANNEL_MASK 0x7
#define LIBGEAR_JOINT_CHANNEL_ROTATION 0
#define LIBGEAR_JOINT_CHANNEL_TRANSLATION 1

// Temp3::opcode values LibGearSetJointRotation and LibGearMoveJointToPoint queue

// Temp3::opcode & this mask is the command the joint update dispatches on
#define LIBGEAR_JOINT_OPCODE_MASK 0xF
// Temp3::opcode below the interpolation walks a byte script through the value at 0x4
#define LIBGEAR_JOINT_OBJECT_SET 0
#define LIBGEAR_JOINT_OBJECT_RELATIVE 1
#define LIBGEAR_JOINT_OBJECT_ADD 2
// ...and from the interpolation up interpolates that value
#define LIBGEAR_JOINT_OBJECT_STEP 4
#define LIBGEAR_JOINT_OBJECT_ACCUMULATE 5

// Temp3::opcode bits that say the command leaves that channel alone
#define LIBGEAR_JOINT_OBJECT_NO_X 0x10
#define LIBGEAR_JOINT_OBJECT_NO_Y 0x20
#define LIBGEAR_JOINT_OBJECT_NO_Z 0x40

// A script byte that introduces a 16-bit value instead of a relative step
#define LIBGEAR_SCRIPT_LITERAL -0x80

// LibGearStepModelAnimation's result bits: low bits are the state of the objects
// whose type is the model's, the 0x100 block the same for any object
#define LIBGEAR_JOINT_UPDATE_ADVANCED 0x1
#define LIBGEAR_JOINT_UPDATE_FINISHED 0x2
#define LIBGEAR_JOINT_UPDATE_LOOPED 0x4
#define LIBGEAR_JOINT_UPDATE_ADVANCED_ANY 0x100
#define LIBGEAR_JOINT_UPDATE_FINISHED_ANY 0x200
#define LIBGEAR_JOINT_UPDATE_LOOPED_ANY 0x400

// Temp3::curFrame stops accumulating before it reaches this
#define LIBGEAR_JOINT_FRAME_ACCUMULATE_MAX 0x7D00

// Temp3::type value meaning the object holds no queued command

// Interpolation curves LibGearGetInterpolationFunc picks by type; 0 (the default) is the sine
#define LIBGEAR_INTERPOLATE_RISE 1
#define LIBGEAR_INTERPOLATE_FALL 2
#define LIBGEAR_INTERPOLATE_FALL_CLAMPED 3

// Top of the frame range LibGearInterpolateRise and LibGearInterpolateFallClamped work in
#define LIBGEAR_INTERPOLATE_FRAME_MAX 32

// Frames an interpolation needs; fewer are written into the joint instead of queued
#define LIBGEAR_INTERPOLATE_MIN_FRAMES 2

// Frames UnkInner1::numFrames holds at most
#define LIBGEAR_COLOR_ENTRY_FRAME_MAX 7

// UnkInner1::jointIndex meaning the entry projects through no joint

// Model::frame meaning the model's animation script is not running

// Vertex entries LibGearInitialize creates the shared vertex buffer with
#define LIBGEAR_VERTEX_BUFFER_CAPACITY 16

// Vertex::age meaning the vertex buffer slot holds no vertex

// Degrees g_LibGearSwingAngle advances per stepped frame
#define LIBGEAR_SWING_ANGLE_STEP 56

// Value g_LibGearPendingFrameCount is clamped to
#define LIBGEAR_PENDING_FRAME_MAX 6

extern s32 g_GfxOTDepthShift;

// Interpolation helpers; LibGearGetInterpolationFunc picks one for a type
s16 LibGearInterpolateSine(s16 angle, s16 divisor, s16 offset);
s16 LibGearInterpolateRise(s16 a, s16 b, s16 c);
s16 LibGearInterpolateFall(s16 a, s16 b, s16 c);
s16 LibGearInterpolateFallClamped(s16 a, s16 b, s16 c);

extern Temp8* g_BattleSoundBankMain;
extern u32 g_LibGearDirectKeyframes;
extern u16 g_LibGearModelBitMask;
extern u16 g_LibGearCurrentModelIndex;
extern s32 g_LibGearPendingFrameCount;
extern s16 g_LibGearSwingAngle;
extern s16 g_LibGearSwingScale;

void func_801DCEC8(Model* pModel, MATRIX* pLightMatrix, MATRIX* pViewMatrix, s32 renderMode, s32 frameStep, u_long* pOt, s32 packetIndex);
void func_80026F44(s32 count, s32 level, void* pDst, void* pSrc);
void func_80026FE8(s32 count, s32 level, void* pDst, void* pSrc, void* pSrc2);
void LibGearUpdateModelAttachment(Model* pModel);
extern VertexBuffer g_LibGearVertexBuffer;

ModelMesh* LibGearInitializeMesh(ModelFileHeader* pModelFile, ModelMesh* pModel) {
    u_int numParts;
    int i;

    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);
    numParts = ModelResolvePointers(pModelFile);
    pModel->pParts = HeapAlloc(numParts * sizeof(ModelPart*), 0x0);
    pModel->numParts = numParts;
    if (pModel->pParts != NULL) {
        for (i = 0; i < numParts; i++) {
            pModel->pParts[i] = &pModelFile->modelParts[i];
        }
    }
    return pModel;
}

ModelJoint* LibGearInitializeSkeleton(ModelMesh* pModel, ModelJointEntry* pJointEntries, s32 arg2, s32 hasTexture, s16 texX, s16 texY, s16 clutX, s16 clutY) {
    int i;
    int numJoints;
    u_short jointIndex;
    u_short parentIndex;
    ModelJointEntry* pCurJointEntry;
    ModelJoint* pSkeleton;
    ModelJoint* pCurJoint;

    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);
    
    pCurJointEntry = pJointEntries;
    jointIndex = pCurJointEntry->jointIndex;
    numJoints = 0;
    while (jointIndex < pModel->numParts || jointIndex == LIBGEAR_JOINT_INDEX_NONE) {
        pCurJointEntry++;
        jointIndex = pCurJointEntry->jointIndex;
        numJoints++;
    }

    if (numJoints == 0) {
        return NULL;
    }

    // Always account for the root bone / joint
    numJoints++;
    
    pSkeleton = HeapAlloc(numJoints * sizeof(ModelJoint), 0x0);
    if (pSkeleton == NULL) {
        return NULL;
    }
    
    pCurJointEntry = pJointEntries;
    pCurJoint = pSkeleton + 1;
    i = 1;
    jointIndex = pCurJointEntry->jointIndex;
    parentIndex = pCurJointEntry->parentIndex;

    // Root bone / joint
    pSkeleton[0].doTransform = TRUE;
    pSkeleton[0].doRotate = TRUE;
    pSkeleton[0].rotDirection = 1;
    pSkeleton[0].scale.vx = 0x1000;
    pSkeleton[0].scale.vy = 0x1000;
    pSkeleton[0].scale.vz = 0x1000;
    pSkeleton[0].pParent = NULL;
    pSkeleton[0].doRender = 0;
    pSkeleton[0].jointIndex = LIBGEAR_JOINT_INDEX_NONE;
    pSkeleton[0].numChildren = numJoints;
    pSkeleton[0].pModelPacketBuffer = NULL;
    pSkeleton[0].pCurModelPacket = NULL;
    pSkeleton[0].rotation.vx = 0;
    pSkeleton[0].rotation.vy = 0;
    pSkeleton[0].rotation.vz = 0;
    pSkeleton[0].translation.x = 0;
    pSkeleton[0].translation.y = 0;
    pSkeleton[0].translation.z = 0;
    pSkeleton[0].pRotationObject = 0;
    pSkeleton[0].pTranslationObject = 0;
    pSkeleton[0].pScaleObject = 0;
  
    while (jointIndex < pModel->numParts || jointIndex == LIBGEAR_JOINT_INDEX_NONE) {
        if (parentIndex == LIBGEAR_PARENT_INDEX_NONE) {
            pCurJoint->pParent = NULL;
        } else {
            pCurJoint->pParent = &pSkeleton[parentIndex] + 1;
        }
        
        pCurJoint->numChildren = i++;
        pCurJoint->doTransform = TRUE;
        pCurJoint->doRotate = TRUE;
        pCurJoint->doRender = 1;
        pCurJoint->scale.vx = 0x1000;
        pCurJoint->scale.vy = 0x1000;
        pCurJoint->scale.vz = 0x1000;
        pCurJoint->rotDirection = 0;
        pCurJoint->scale.pad = 0;
        pCurJoint->jointIndex = jointIndex;
    
        if (jointIndex != LIBGEAR_JOINT_INDEX_NONE) {
            // Allocate model packets
            ModelAllocatePackets(pModel->pParts[jointIndex], &pCurJoint->pModelPacketBuffer, &pCurJoint->pCurModelPacket);
            if (pCurJoint->pModelPacketBuffer == NULL) {
                LibGearFreeModelSkeleton(pSkeleton);
                return NULL;
            }
    
            if (hasTexture) {
                ModelPacketSetBaseTexPage(texX, texY);
                ModelPacketSetBaseClut(clutX, clutY);
            }
    
            // Initialize model packets
            ModelInitializePacket(pModel->pParts[jointIndex], pCurJoint->pModelPacketBuffer, arg2);
            memcpy(pCurJoint->pCurModelPacket, pCurJoint->pModelPacketBuffer, pModel->pParts[jointIndex]->unk20[1].modelPacketSize);
        } else {
            pCurJoint->pModelPacketBuffer = NULL;
            pCurJoint->pCurModelPacket = NULL;
        }
    
        pCurJoint->rotation.vx = 0;
        pCurJoint->rotation.vy = 0;
        pCurJoint->rotation.vz = 0;
        pCurJoint->translation.x = 0;
        pCurJoint->translation.y = 0;
        pCurJoint->translation.z = 0;
        pCurJoint->pRotationObject = 0;
        pCurJoint->pTranslationObject = 0;
        pCurJoint->pScaleObject = 0;
        
        pCurJoint++;
        pCurJointEntry++;
        
        jointIndex = pCurJointEntry->jointIndex;
        parentIndex = pCurJointEntry->parentIndex;
    }
    
    return pSkeleton;
}

// Computes the local and global transform matrices for the joints of a skeleton
unsigned LibGearComputeJointMatrices(ModelJoint* pJoint, int degrees) {
    ModelJoint* pSkeleton = pJoint;
    MATRIX* scratch = (MATRIX*)PSX_SCRATCH;
    unsigned i;
    unsigned numChildren;

    pJoint->globalTransform.t[0] = pJoint->translation.x;
    pJoint->globalTransform.t[1] = pJoint->translation.y;
    pJoint->globalTransform.t[2] = pJoint->translation.z;

    numChildren = pJoint->numChildren;

    if (pJoint->rotDirection != 0) {
        RotMatrixYXZ(&pJoint->rotation, &pJoint->globalTransform);
    } else {
        RotMatrix(&pJoint->rotation, &pJoint->globalTransform);
    }

    scratch->m[0][0] = (degrees * pJoint->scale.vx) >> 0xC;
    scratch->m[0][1] = 0;
    scratch->m[0][2] = 0;
    scratch->m[1][0] = 0;
    scratch->m[1][1] = (degrees * pJoint->scale.vy) >> 0xC;
    scratch->m[1][2] = 0;
    scratch->m[2][0] = 0;
    scratch->m[2][1] = 0;
    scratch->m[2][2] = (degrees * pJoint->scale.vz) >> 0xC;

    MulMatrix0(&pJoint->globalTransform, scratch, &pJoint->localTransform);

    pJoint->localTransform.t[0] = pJoint->globalTransform.t[0];
    pJoint->localTransform.t[1] = pJoint->globalTransform.t[1];
    pJoint->localTransform.t[2] = pJoint->globalTransform.t[2];

    for (i = 1; i < numChildren; i++) {
        pJoint++;

        if (pJoint->doRotate) {
            if (pJoint->rotDirection != 0) {
                RotMatrixYXZ(&pJoint->rotation, &pJoint->localTransform);
                pJoint->doRotate = FALSE;
            } else {
                RotMatrix(&pJoint->rotation, &pJoint->localTransform);
                pJoint->doRotate = FALSE;
            }
        }

        if ((pJoint->pParent != NULL) && (pJoint->pParent->doTransform == TRUE)) {
            pJoint->doTransform = TRUE;
        }

        if(pJoint->doTransform) {
            pJoint->localTransform.t[0] = pJoint->translation.x;
            pJoint->localTransform.t[1] = pJoint->translation.y;
            pJoint->localTransform.t[2] = pJoint->translation.z;

            if(pJoint->pParent != NULL) {
                CompMatrix(&pJoint->pParent->globalTransform, &pJoint->localTransform, &pJoint->globalTransform);
            } else {
                pJoint->globalTransform = pJoint->localTransform;
            }
        }
    }

    for(i = 1; i < numChildren; i++) {
        pSkeleton++;
        pSkeleton->doTransform = FALSE;
    }

    return numChildren;
}

unsigned LibGearComputeScaledJointMatrices(ModelJoint* pJoint, int degrees) {
    ModelJoint* pSkeleton = pJoint;
    MATRIX* scratch = (MATRIX*)PSX_SCRATCH;
    unsigned i;
    unsigned numChildren;

    pJoint->globalTransform.t[0] = pJoint->translation.x;
    pJoint->globalTransform.t[1] = pJoint->translation.y;
    pJoint->globalTransform.t[2] = pJoint->translation.z;

    numChildren = pJoint->numChildren;

    if (pJoint->rotDirection != 0) {
        RotMatrixYXZ(&pJoint->rotation, &pJoint->globalTransform);
    } else {
        RotMatrix(&pJoint->rotation, &pJoint->globalTransform);
    }

    scratch->m[0][0] = (degrees * pJoint->scale.vx) >> 0xC;
    scratch->m[0][1] = 0;
    scratch->m[0][2] = 0;
    scratch->m[1][0] = 0;
    scratch->m[1][1] = (degrees * pJoint->scale.vy) >> 0xC;
    scratch->m[1][2] = 0;
    scratch->m[2][0] = 0;
    scratch->m[2][1] = 0;
    scratch->m[2][2] = (degrees * pJoint->scale.vz) >> 0xC;

    MulMatrix0(&pJoint->globalTransform, scratch, &pJoint->localTransform);

    pJoint->localTransform.t[0] = pJoint->globalTransform.t[0];
    pJoint->localTransform.t[1] = pJoint->globalTransform.t[1];
    pJoint->localTransform.t[2] = pJoint->globalTransform.t[2];

    for (i = 1; i < numChildren; i++) {
        pJoint++;

        if (pJoint->pParent != NULL) {
            if (pJoint->pParent->doRotate == TRUE) {
                pJoint->doRotate = TRUE;
            }
            if (pJoint->pParent->doTransform == TRUE) {
                pJoint->doTransform = TRUE;
            }
        }

        if (pJoint->doRotate) {
            MATRIX* pScratch = (MATRIX*)PSX_SCRATCH;

            if (pJoint->rotDirection != 0) {
                RotMatrixYXZ(&pJoint->rotation, &pJoint->localTransform);
            } else {
                RotMatrix(&pJoint->rotation, &pJoint->localTransform);
            }

            pScratch->m[0][0] = pJoint->scale.vx;
            pScratch->m[0][1] = 0;
            pScratch->m[0][2] = 0;
            pScratch->m[1][0] = 0;
            pScratch->m[1][1] = pJoint->scale.vy;
            pScratch->m[1][2] = 0;
            pScratch->m[2][0] = 0;
            pScratch->m[2][1] = 0;
            pScratch->m[2][2] = pJoint->scale.vz;

            MulMatrix0(&pJoint->localTransform, pScratch, &pJoint->localTransform);

            if (pJoint->pParent != NULL) {
                pScratch->m[0][0] = 0x1000000 / pJoint->pParent->scale.vx;
                pScratch->m[0][1] = 0;
                pScratch->m[0][2] = 0;
                pScratch->m[1][0] = 0;
                pScratch->m[1][1] = 0x1000000 / pJoint->pParent->scale.vy;
                pScratch->m[1][2] = 0;
                pScratch->m[2][0] = 0;
                pScratch->m[2][1] = 0;
                pScratch->m[2][2] = 0x1000000 / pJoint->pParent->scale.vz;

                MulMatrix0(pScratch, &pJoint->localTransform, &pJoint->localTransform);
            }
        }

        if (pJoint->doTransform) {
            pJoint->localTransform.t[0] = pJoint->translation.x;
            pJoint->localTransform.t[1] = pJoint->translation.y;
            pJoint->localTransform.t[2] = pJoint->translation.z;

            if (pJoint->pParent != NULL) {
                CompMatrix(&pJoint->pParent->globalTransform, &pJoint->localTransform, &pJoint->globalTransform);
            } else {
                pJoint->globalTransform = pJoint->localTransform;
            }
        }
    }

    for (i = 1; i < numChildren; i++) {
        pSkeleton++;
        pSkeleton->doRotate = FALSE;
        pSkeleton->doTransform = FALSE;
    }

    return numChildren;
}
void LibGearNoOp(void) {}

void LibGearRenderModel(ModelMesh* pMesh, ModelJoint* pSkeleton, MATRIX* pLightMatrix, MATRIX* pViewMatrix, s32 arg4, s32 arg5, s32 packetIndex) {
    MATRIX* scratch = (MATRIX*)PSX_SCRATCH;
    MATRIX* pRotMatrix = &scratch[1];
    MATRIX* pTransMatrix = &scratch[2];
    MATRIX* pMatrix = scratch;
    u_int numChildren;
    u_int i;

    MulMatrix0(pViewMatrix, &pSkeleton->globalTransform, pRotMatrix);
    CompMatrix(pLightMatrix, &pSkeleton->localTransform, pTransMatrix);

    numChildren = pSkeleton->numChildren;
    pSkeleton++;

    for (i = 1; i < numChildren; i++) {
        if (pSkeleton->jointIndex != LIBGEAR_JOINT_INDEX_NONE) {
            ModelPart* pPart;
            void* pPacket;

            MulMatrix0(pRotMatrix, &pSkeleton->globalTransform, pMatrix);
            SetLightMatrix(pMatrix);
            CompMatrix(pTransMatrix, &pSkeleton->globalTransform, pMatrix);
            SetRotMatrix(pMatrix);
            SetTransMatrix(pMatrix);

            pPart = pMesh->pParts[pSkeleton->jointIndex];
            pPacket = ((void**)&pSkeleton->pModelPacketBuffer)[packetIndex];
            ModelRenderPacket(pPart, pPacket, arg5, arg4);
        }

        pSkeleton++;
    }
}

void LibGearFreeModelSkeleton(ModelJoint* pSkeleton) {
    int i;
    ModelJoint* pJoint = pSkeleton;

    if (pSkeleton != NULL) {
        for (i = 0; i < pSkeleton->numChildren; i++) {
            if (pJoint->pModelPacketBuffer != NULL) {
                HeapFree(pJoint->pModelPacketBuffer);
                pJoint->pModelPacketBuffer = NULL;
                pJoint->pCurModelPacket = NULL;
            }
            pJoint++;
        }
        pSkeleton->numChildren = 0;
        HeapFree(pSkeleton);
    }
}

void LibGearFreeModelMesh(ModelMesh* pMesh, s32 shouldFreeLightData) {
    int i;

    if (pMesh != NULL) {
        for (i = 0; i < pMesh->numParts; i++) {
            if (pMesh->pParts != NULL) {
                if (pMesh->pParts[i] && shouldFreeLightData) {
                    ModelPartFreeLightData(pMesh->pParts[i]);
                }
            }
        }
        
        if (pMesh->pParts != NULL) {
            HeapFree(pMesh->pParts);
            pMesh->pParts = NULL;
        }
    }
}

// Model::pColorEntries entry (0x70 stride). UnkInner1 in libgear/main.h has the
// same layout under its own field names; this view exists for the parked body
// below: the joint it follows, the vertex it drives and the projected
// coordinates the previous frame left behind.
typedef struct {
    /* 0x00 */ s16 jointIndex; // joint whose transform projects the two sources; negative = free
    /* 0x02 */ u8 is3D; // non-zero: the sources are projected in 3D and pass through the GTE
    /* 0x03 */ u8 isSemiTrans; // handed to LibGearAllocVertex
    /* 0x04 */ VertexBuffer* pVertexBuffer; // buffer the vertex is allocated from
    /* 0x08 */ Vertex* pVertex; // the vertex this entry drives; 0 = none allocated yet
    /* 0x0C */ SVECTOR sourceA;
    /* 0x14 */ SVECTOR sourceB;
    /* 0x1C */ u16 screenA[16]; // projected coordinates, two 0x10 byte slots of 4 quads
    /* 0x3C */ u16 screenB[16];
    /* 0x5C */ s16 slot; // the quad the next projection writes; counts down and wraps at 8
    /* 0x5E */ s16 age; // frames drawn; 0 after the wrap retires the entry
    /* 0x60 */ s16 numFrames; // age the entry is driven to before the vertex is recycled
    /* 0x62 */ u16 lifetime; // copied into the vertex below
    /* 0x64 */ u16 red;
    /* 0x66 */ u16 green;
    /* 0x68 */ u16 blue;
    /* 0x6A */ u16 redDelta;
    /* 0x6C */ u16 greenDelta;
    /* 0x6E */ u16 blueDelta;
} ColorSlot; // Size: 0x70

extern s16 func_801E1258(Temp8* pTexture, s32 frameStep);
extern void func_801E22F8(Temp9* pEntry, SVECTOR* pVector, MATRIX* pLightMatrix, u_long* pOt, s32 packetIndex, s32 scale, s16 ground);

// PARK, round 284: objdiff 98.91% at retail's EXACT 3376 bytes. The OT tail below is
// SOLVED; what is left is two swapped saved-register pairs.
//  - the 4 missing instructions were TWO independent things. (1) both OT link pokes
//    mask BOTH sides of the OR: retail's `and v1,v1,t0` (0xFF000000) on the packet tag
//    is mirrored by `and v0,v0,t0` on the OT slot, so the slot poke is
//    `pOt[otz] = (pOt[otz] & 0xFF000000) | ((u32)pPoly & 0xFFFFFF);` and not a bare OR
//    (round 282's `| `-only form was 8 bytes short by itself, 97.13). (2) retail's
//    `otz` IS memory-homed in depthBuf[0]'s slot: `depthBuf[0] = otz;` as a separate
//    statement AFTER the two pokes, then the clamp on `depthBuf[0]` and the `0x6B -
//    depthBuf[0] / 8` through the array. That store sits before the `slti`, and the
//    pointer store inside the poke invalidates memory CSE, so gcc reloads it - which
//    is exactly retail's 3-insn `bgez/addiu 7/sra 3` division. Together: 3360 -> 3376.
//  - `ColorSlot.age` is **s16**, not u16: retail reads it with `lh` in the 2D path's
//    `(slot + age) & 7` and with `lhu` only for its own `age++`. s16 also lets the
//    `(s16)` casts on the age compares go away at no cost.
//  - still open: the saved-register map. s0=localT, s3=numChildren, s4=i,
//    s7=pScratch(0x1F800000), fp=pMesh are retail's, but retail has s1=pViewMatrix and
//    s2=pSkeleton where this body has s1=pSkeleton, s2=pViewMatrix, and retail has
//    s5=pModel, s6=pViewScratch(0x1F800020) where this body has s5=pViewScratch,
//    s6=pModel. Both pairs are ADJACENT in gcc's allocation order, i.e. their
//    n_refs/live_length priorities are within noise of each other and the two
//    parameter pseudos rank just below their local counterpart here. Every remaining
//    row (93 of 846) is one of those four register names, the delay-slot placement it
//    implies, and 2 `addu v0,v0,s2` / `addu v0,s2,v0` operand orders in the 2D colour
//    path. Measured dead in this round: `pScratch[1].t[0..2]` for the three
//    pViewScratch t[] writes (identical code), `numChildren = pRoot->numChildren` plus
//    a reordered pRoot assignment (98.09/3380), `&pRoot->localTransform` for the first
//    CompMatrix (pRoot and pSkeleton coalesce, no change).
// Superseded round-283 header, kept for its history:
// PARK, round 283: objdiff 98.79%, 3360 bytes. Round 282's 97.71 was an ENTRY-BLOCK
// REGISTER-MAP artefact, not a missing instruction: retail's pSkeleton value dies at
// the joint loop's head (its $s2 becomes the cursor) and every later use reads the
// SPILLED copy at 0x78(sp), so the source carries TWO locals for the same field -
// `pRoot = pModel->pSkeleton;` for the list/colour phases and `pSkeleton` for phase 1
// and the loop head - and the separate `pMeshLoaded` copy is not needed (one `pMesh`
// local). Measured on its own: the split alone 98.42/3360, the mesh-copy drop alone
// 97.59/3372, both 98.79/3360. The entry block's reload of pSkeleton disappears and
// the prologue's saved-register SET becomes retail's ten.
// WHAT IS LEFT, all measured from this body:
//  - TWO saved registers are swapped: s0=localT, s3=numChildren, s5=pModel,
//    s6=viewScratch(0x1F800020), s7=pScratch(0x1F800000) and fp=pMesh are retail's,
//    but pSkeleton takes s1 where retail has pViewMatrix there and pViewMatrix takes
//    s2 (retail's pSkeleton). gcc ranks pSkeleton's 4 refs above pViewMatrix's 2, so
//    it gets the lower number; the visible rows are the prologue's two swapped
//    save/restore pairs. Measured dead: `pJoint = pRoot + 1` (98.67/3364, takes the
//    loop head off pSkeleton), `numChildren = pModel->pSkeleton->numChildren`
//    (neutral), a live copy `pView = pViewMatrix` for the MulMatrix0 (98.02).
//  - (OT tail, since solved by round 284 - see the header.) Measured dead: `depthBuf[0]
//    >>= shift` write-back 97.46/3396, one-statement `otz = depthBuf[0] >> shift`
//    98.18, ternary clamp and `> 0x2D8` clamp both neutral.
//  - `addiu v0,i,0x84` at the joint loop head where retail keeps the coalesced cursor
//    (`addiu s2,s2,0x7C` then `addiu s1,s2,8`); now that pSkeleton dies there,
//    `pJoint = pSkeleton; pJoint++;` was re-measured and is worse (98.69).
//  - (the 0x5C/0x5E `lh`/`lhu` pair was `ColorSlot.age` being s16 - fixed in round 284.)
// PERMUTER: a fourth round from THIS body found nothing (base=1336, best=1336).
// Superseded round-282 header, kept for its history:
// PARK, round 282: objdiff 97.71%, 3376 bytes - retail's EXACT size, so every
// remaining row is a register name or a statement order, not a missing instruction.
// 31 diff blocks, and most of them are the same thing: the two builds assigned the
// nine saved registers differently (retail s1=pViewMatrix, s2=pSkeleton,
// s3=numChildren, s6=viewScratch, s8=pMesh; this body s1=pMeshLoaded,
// s2=pViewMatrix, s6=numChildren, s8=viewScratch). That map is the wall: objdiff
// charges a row for every one of those renames.
// CLOSED IN ROUND 282, each measured on its own from the round-281 body (96.88):
//  - both OT link pokes OR into the entry instead of masking it off first:
//    `pOt[otz] = pOt[otz] | ((u32)pPoly & 0xFFFFFF);` 96.88 -> 97.13, -8 bytes.
//  - the 3D colour path takes the joint index through a local first
//    (`otz = pEntry->jointIndex; ... &pSkeleton[otz].globalTransform`): 97.08 AT
//    RETAIL'S 3376 BYTES, and it stays exact from here on.
//  - the OT shift is two statements (`otz = depthBuf[0]; otz >>= shift;`), not one
//    expression: 97.18.
//  - the joint loop's mesh pointer comes from a SECOND copy of `pModel->pMesh` that
//    is loaded in the entry block (`pMeshLoaded`), assigned to `pMesh` just before
//    the loop: 97.44. Removing the assignment and using pMeshLoaded directly is
//    3372 bytes / 97.59 - the copy is load-bearing.
//  - the model-list latch is `pListEntry++, i++` (pointer first): 97.64. This is the
//    block whose `nop` delay slot was the last extra instruction.
//  - the 2D quad index goes through its own s32 temp (`quadIndex`, then
//    `quadSlot = quadIndex;`): 97.71.
//  - `LIBGEAR_QUARTER_TURN` names the `+ 0x400` rsin/rcos offset, held in a local
//    assigned in the entry block (a literal folds back per block); measured neutral.
// THE PERMUTER IS DONE WITH THIS BODY: three rounds from 96.88 (score 3215 -> 2378)
// found the `|=` poke, the jointIndex local, the quadSlot split and the 0x400 hoist,
// and the last round produced only a bogus `numChildren = (pModel->doUpdate == 0)`.
// CLOSED IN ROUND 281, kept for the record:
//  - the 2D/3D quad index wants a NARROW local, not `s32 slot`: `u16 quadSlot` (the
//    `s32` version left it in a callee-saved register). 94.35 -> 94.96%.
//  - the declaration order of the scratch pointers sets the spilled-slot order:
//    declaring `pScratch/pViewScratch/pLightScratch` AFTER `modelScale` moves
//    pSkeleton's home to 0x78, retail's, instead of 0x80.
//  - retail reads `pModel->pSkeleton` DIRECTLY (a fresh `lw 0x4(s5)`) at two phase-1
//    sites - `&pModel->pSkeleton[1].globalTransform` and the
//    `pModel->pSkeleton->translation.y` of the depth clamp - while the joint-loop and
//    phase-3/5 uses go through the local. Writing the local at those two sites is
//    what kept it alive across the whole of phase 1. 95.49 -> 96.46% together with
//    the t[] order below.
//  - `pViewScratch->t[]`'s source order is t[0], t[1], t[2] (trans.vx, ground,
//    trans.vz); the "obvious" t[0], t[2], t[1] order is 95.81.
//  - the 3D colour path holds TWO bank pointers (retail `addiu a0,v1,0x1c` and
//    `addiu v1,v1,0x3c` off one `8*(1-slot)` scale): `pBankA = &pEntry->screenA[8*(1-slot)]`
//    and `pBankB = &pEntry->screenB[8*(1-slot)]`, not six indexed reads off one base.
//    94.96 -> 95.47%.
//  - `pMesh = pModel->pMesh;` assigned just before the joint loop (not in the entry
//    block) frees a register there: 96.68 -> 96.88%. Moving `numChildren` the same
//    way is 96.12 (worse) and swapping scale/numChildren is 96.46.
//  - joint/section loops: `for (...; i++, p++)` - the increments in the for-clause,
//    not `p++` at the end of the body - is retail's latch order.
//  - the light-colour else-arm is m[0][1]=0; m[1][1]=scale; m[2][1]=0 in that order
//    (retail stores m[2][1] into the branch delay slot). 96.49 -> 96.68%.
// CLOSED IN ROUND 280, kept for the record:
//  - the corner depth read-back is `gte_stszotz(&depthBuf[0/1])`, NOT a `gte_stsz3_val`
//    plus a shift: gte_stszotz already carries mfc2 $19 / nop / sra $12,$12,2 / sw
//    through the address operand, which is retail's exact four-instruction shape and
//    why retail materialises sp+0x48 and sp+0x4C once each. 87.94 -> 90.05%, and the
//    six missing instructions (four `mfc2` nops plus two) come from it. The round-265
//    note's "a second, nop-bearing SZ3 macro is needed" is WRONG - no header change.
//  - the OT index is its own register value, not a `depthBuf[0] >>=` write-back:
//    `otz = depthBuf[0] >> g_GfxOTDepthShift;` and then `pOt[otz]` twice. That keeps
//    &pOt[otz] in one register across both pokes (retail's a1) instead of re-forming
//    the address from a memory reload. 90.05 -> 91.57%.
//  - `pPoly = &pModel->polys[packetIndex];` is assigned AFTER the first
//    `gte_ldv0/gte_rtps`, immediately before the first `gte_stsxy2`: retail computes
//    the packet pointer in the RTPS shadow (its `lw t2,0xF8(sp)` sits right after
//    RTPS) and a hoisted assignment costs a 12-row block. 91.57 -> 93.30%.
//  - the 3D path's `pSection` was a `Temp9Section*`, so `pSection + 4` scaled by 0x10:
//    retail's `lhu 0x4(a0)` is `screenA[8 * (1 - quadSlot) + 2]`. Write the six reads
//    through the u16 arrays. 93.30 -> 94.07%.
//  - the root-joint CompMatrix is IN PLACE: retail materialises 0x1F800020 in BOTH a1
//    and a2 (two independent lui/ori pairs, at 0x1034 and in 0x1068's delay slot), so
//    the call is `CompMatrix(pLightMatrix, pViewScratch, pViewScratch)`, not
//    `...&pSkeleton->globalTransform, pViewScratch`. 94.07 -> 94.30%.
//  - ONE loop variable serves all three loops (retail resets `$s4` with
//    `addu s4,zero,zero` at each head and increments `s4` at the joint loop's latch);
//    dropping the separate `jointIndex` local is 94.30 -> 94.35, and its only other
//    effect is to move the permutation around.
// STILL OPEN (all ALLOCATOR calls: the saved set and the 0xE0 frame match retail
// exactly, so none of them is over-allocation):
//  - the saved-register map above.
//  - pSkeleton has no callee-saved home in the entry block: this body reloads
//    `lw t2,0x78(sp)` right after storing it, where retail keeps it in $s2 up to
//    0x1478 (its pJoint cursor then takes s2 over) and only reloads in phase 3/5.
//    Measured dead: moving numChildren out of the entry block (96.12), swapping
//    scale/numChildren (96.46), using the local at the two phase-1 sites where retail
//    loads `0x4(s5)` fresh (96.68), every declaration order of the pointer locals.
//  - the OT tail keeps `otz` in a register where retail spills it to 0x48(sp) (the
//    depthBuf[0] slot) and reloads it for the /8, which also gives retail's 3-insn
//    `bgez / addiu 7 / sra 3` division against 4 here. `depthBuf[0] >>= shift` and
//    every other write-back spelling is much worse (3416 bytes, 95.99), so the
//    register form below is the best measured.
//  - `(pEntry->slot + pEntry->age) & 7` reads both fields with `lh` in retail and
//    `lhu` here (2 rows; behaviour is identical after the mask). `s16 age` on the
//    ColorSlot field changes nothing.
//  - the 2D colour path's two `screenA[2*slot + 1]` / `screenB[2*slot + 1]` reads:
//    retail `addu v0,v0,s2`, this body `addu v0,s2,v0` (2 rows).


// PARKED at 99.23% / 3376 bytes / 832 insns = retail's exact size, 78 differing lines,
// all inside the phase-1b OT-link block. Re-measured this round from the un-parked body
// (the note below said 87.92 when it was written).
// - WHAT CLOSED IT (one edit, 176 -> 78 differing lines, 98.91 -> 99.23): the four
//   corner RTPS projections plus `otz = depthBuf[0] / otz >>= g_GfxOTDepthShift;` are
//   wrapped in one `do { } while (0);`. That block boundary alone removed the whole
//   callee-saved rotation (retail pModel $s5 / pViewMatrix $s1 / pViewScratch $s6 /
//   pMesh $s2 against our mirror before it). Found by the permuter (best 645 vs 915),
//   then ported by hand: no instruction, byte or semantic change.
// - THE RESIDUAL, one named construct: the OT-link block's temporaries. Retail holds
//   otz in $a0, &pOt[otz] in $a1, the 0x00FFFFFF mask in $a2 and 0xFF000000 in $t0 and
//   stores `depthBuf[0] = otz` (`sw a0,72(sp)`) BEFORE the `slti a0,a0,729` clamp test;
//   our body holds otz in $t0, &pOt[otz] in $a0, the mask in $a1/$a3 and puts the
//   `sw t0,72(sp)` in the clamp branch's delay slot. Same instruction set, different
//   register roles plus that one displaced store.
// - Measured on that residual, all 832 insns / 3376 bytes unless noted: closing the
//   do-while AFTER the clamp and the depthShade store (172 lines, 98.92), a SECOND
//   do-while around just the two OT tag stores (172 lines, 98.92). Retail's `addu
//   a3,a3,s5` (index-first) against our `addu a2,s5,a2` is part of the same residual.
// - Allocator arithmetic (cc1 -da/-dl/-dg, 2.6.0 -O2 -G8): the contested near-miss was
//   pModel 42 refs / 647 insns (5*42/647 = 0.3246) against the phase-5 pQuadB 10 / 92
//   (3*10/92 = 0.3261), a 0.5% margin decided by a third allocno ($s5 was held by a
//   10-ref/92-insn pseudo when pModel was processed). The barrier above is what moved it.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/lib_gear/nonmatchings/main/main", func_801DCEC8);
#else
void func_801DCEC8(Model* pModel, MATRIX* pLightMatrix, MATRIX* pViewMatrix, s32 renderMode, s32 frameStep, u_long* pOt, s32 packetIndex) {
    ModelJoint* pSkeleton;
    ModelMesh* pMesh;
    ModelJoint* pJoint;
    Temp9* pListEntry;
    Temp8* pTexture;
    ColorSlot* pEntry;
    Temp9Section* pSection;
    u8* pQuadA;
    u8* pQuadB;
    u16* pBankA;
    u16* pBankB;
    POLY_FT4* pPoly;
    SVECTOR svec;
    VECTOR vec;
    s32 quadIndex;
    VECTOR trans;
    s32 depthBuf[2]; // [0] shallowest corner depth, [1] the corner just projected
    VECTOR proj;
    SVECTOR swingVec;
    ModelJoint* pRoot;
    s32 quarterTurn;
    u16 modelScale;
    MATRIX* pScratch = (MATRIX*)PSX_SCRATCH;
    MATRIX* pViewScratch = &pScratch[1];
    MATRIX* pLightScratch = &pScratch[2];
    s32 depth;
    s32 otz;
    u16 quadSlot; // the quad bank the 2D/3D paths pick from the entry's slot
    u_int numChildren;
    s32 i;
    s32 j;

    if (pModel->doUpdate == 0) {
        return;
    }

    pSkeleton = pModel->pSkeleton;
    pMesh = pModel->pMesh;
    quarterTurn = LIBGEAR_QUARTER_TURN;
    modelScale = pModel->scale;
    numChildren = pSkeleton->numChildren;
    pRoot = pModel->pSkeleton;

    CompMatrix(pLightMatrix, &pSkeleton->localTransform, pLightScratch);

    if ((pModel->flags & 1) == 0) {
        CompMatrix(&pSkeleton->localTransform, &pModel->pSkeleton[1].globalTransform, pScratch);
        SetRotMatrix(pScratch);
        SetTransMatrix(pScratch);

        svec.vx = 0;
        svec.vy = 0;
        svec.vz = 0x1000;
        gte_ldv0(&svec);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(&vec);

        svec.vx = 0;
        svec.vy = 0;
        svec.vz = 0;
        gte_ldv0(&svec);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(&trans);

        svec.vy = -ratan2(vec.vz - trans.vz, vec.vx - trans.vx);
        svec.vx = 0;
        svec.vz = 0;
        RotMatrix(&svec, pViewScratch);

        pViewScratch->t[0] = trans.vx;
        pViewScratch->t[1] = pModel->ground;
        pViewScratch->t[2] = trans.vz;

        // Retail composes the light matrix with the view scratch in place, not
        // with the root joint's globalTransform: the call site carries two
        // materialised 0x1F800020 immediates (a1 and a2).
        CompMatrix(pLightMatrix, pViewScratch, pViewScratch);

        depth = pModel->scale - (pModel->ground - pModel->pSkeleton->translation.y) / 4;
        if (depth < 0) {
            depth = 0;
        }

        pScratch->m[0][0] = depth;
        pScratch->m[0][1] = 0;
        pScratch->m[0][2] = 0;
        pScratch->m[1][0] = 0;
        pScratch->m[1][1] = depth;
        pScratch->m[1][2] = 0;
        pScratch->m[2][0] = 0;
        pScratch->m[2][1] = 0;
        pScratch->m[2][2] = depth;

        MulMatrix(pViewScratch, pScratch);
        SetRotMatrix(pViewScratch);
        SetTransMatrix(pViewScratch);

        svec.vx = pModel->width;
        svec.vy = 0;
        svec.vz = pModel->depth;
        gte_ldv0(&svec);
        gte_rtps();
        pPoly = &pModel->polys[packetIndex];
        gte_stsxy2((u_long*)&pPoly->x0);
        gte_stszotz(&depthBuf[0]);

        do {
        svec.vx = -pModel->width;
        gte_ldv0(&svec);
        gte_rtps();
        gte_stsxy2((u_long*)&pPoly->x1);
        gte_stszotz(&depthBuf[1]);
        if (depthBuf[1] < depthBuf[0]) {
            depthBuf[0] = depthBuf[1];
        }

        svec.vx = pModel->width;
        svec.vz = -pModel->depth;
        gte_ldv0(&svec);
        gte_rtps();
        gte_stsxy2((u_long*)&pPoly->x2);
        gte_stszotz(&depthBuf[1]);
        if (depthBuf[1] < depthBuf[0]) {
            depthBuf[0] = depthBuf[1];
        }

        svec.vx = -pModel->width;
        gte_ldv0(&svec);
        gte_rtps();
        gte_stsxy2((u_long*)&pPoly->x3);
        gte_stszotz(&depthBuf[1]);
        if (depthBuf[1] < depthBuf[0]) {
            depthBuf[0] = depthBuf[1];
        }

        otz = depthBuf[0];
        otz >>= g_GfxOTDepthShift;
        } while (0);
        pModel->polys[packetIndex].tag = (pModel->polys[packetIndex].tag & 0xFF000000) | (pOt[otz] & 0xFFFFFF);
        pOt[otz] = (pOt[otz] & 0xFF000000) | ((u32)pPoly & 0xFFFFFF);
        depthBuf[0] = otz;
        if (depthBuf[0] >= 0x2D9) {
            depthBuf[0] = 0x2D8;
        }
        pModel->depthShade = 0x6B - depthBuf[0] / 8;
    }

    MulMatrix0(pViewMatrix, &pSkeleton->globalTransform, pViewScratch);

    pMesh = pMesh;
    pJoint = pSkeleton + 1;
    for (i = 1; i < numChildren; i++, pJoint++) {
        if (pJoint->jointIndex != LIBGEAR_JOINT_INDEX_NONE && pJoint->doRender != 0) {
            MulMatrix0(pViewScratch, &pJoint->globalTransform, pScratch);
            SetLightMatrix(pScratch);
            CompMatrix(pLightScratch, &pJoint->globalTransform, pScratch);

            if (pJoint->scale.pad > 0) {
                pScratch->m[0][0] = pModel->scale;
                pScratch->m[0][2] = 0;
                pScratch->m[1][0] = 0;
                pScratch->m[1][2] = 0;
                pScratch->m[2][0] = 0;
                pScratch->m[2][2] = pModel->scale;

                if (pJoint->scale.pad == 1) {
                    pScratch->m[0][1] = pLightScratch->m[0][1];
                    pScratch->m[1][1] = pLightScratch->m[1][1];
                    pScratch->m[2][1] = pLightScratch->m[2][1];
                } else {
                    pScratch->m[0][1] = 0;
                    pScratch->m[1][1] = pModel->scale;
                    pScratch->m[2][1] = 0;
                }
            }

            SetRotMatrix(pScratch);
            SetTransMatrix(pScratch);

            ModelRenderPacket(
                pMesh->pParts[pJoint->jointIndex],
                ((void**)&pJoint->pModelPacketBuffer)[packetIndex],
                pOt,
                renderMode
            );
        }
    }

    pListEntry = pModel->pModelListEntries;
    for (i = 0; i < pModel->numModelListEntries; pListEntry++, i++) {
        if (pListEntry->jointIndex < 0) {
            continue;
        }

        swingVec.vx = -g_LibGearSwingScale * rsin(pRoot->rotation.vy + quarterTurn) / 0x1000;
        swingVec.vz = g_LibGearSwingScale * rcos(pRoot->rotation.vy + quarterTurn) / 0x1000;
        swingVec.vy = pModel->swingOffsetY;

        CompMatrix(&pRoot->localTransform, &pRoot[pListEntry->jointIndex].globalTransform, pScratch);
        SetRotMatrix(pScratch);
        SetTransMatrix(pScratch);

        for (j = 0; j < pListEntry->numVectors; j++) {
            gte_ldv0(&pListEntry->pVectors[j]);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl(&proj);

            pListEntry->pPoints[j]->x = proj.vx;
            pListEntry->pPoints[j]->y = proj.vy;
            pListEntry->pPoints[j]->z = proj.vz;
        }

        pSection = pListEntry->pSections;
        for (j = 0; j < pListEntry->numSections; j++, pSection++) {
            CompMatrix(&pRoot->localTransform, &pRoot[pSection->vector.pad].globalTransform, pScratch);
            SetRotMatrix(pScratch);
            SetTransMatrix(pScratch);

            gte_ldv0(&pSection->vector);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl(&proj);

            pSection->x = proj.vx;
            pSection->y = proj.vy;
            pSection->z = proj.vz;
        }

        func_801E22F8(pListEntry, &swingVec, pLightMatrix, pOt, packetIndex, modelScale, pModel->ground);
    }

    pTexture = pModel->pTextures;
    for (i = 0; i < pModel->numTextures; i++, pTexture++) {
        func_801E1258(pTexture, frameStep);
    }

    pEntry = (ColorSlot*)pModel->pColorEntries;
    for (i = 0; i < pModel->numColorEntries; i++) {
        if (pEntry->jointIndex < 0) {
            pEntry++;
            continue;
        }

        pEntry->slot = (pEntry->slot - 1) & 7;

        if (pEntry->is3D == 0) {
            CompMatrix(pLightScratch, &pRoot[pEntry->jointIndex].globalTransform, pScratch);
            SetRotMatrix(pScratch);
            SetTransMatrix(pScratch);

            gte_ldv0(&pEntry->sourceA);
            gte_rtps();
            gte_stsxy2((u_long*)&pEntry->screenA[2 * pEntry->slot]);

            gte_ldv0(&pEntry->sourceB);
            gte_rtps();
            gte_stsxy2((u_long*)&pEntry->screenB[2 * pEntry->slot]);

            pEntry->age++;
            if (pEntry->age == 0) {
                continue;
            }

            if (pEntry->numFrames < pEntry->age || pEntry->pVertex == NULL) {
                pEntry->age = 1;
                pEntry->pVertex = LibGearAllocVertex(pEntry->pVertexBuffer, pEntry->isSemiTrans);
                pEntry->pVertex->is3D = 0;
                pEntry->pVertex->age = 0;
                pEntry->pVertex->lifetime = pEntry->lifetime;
                pEntry->pVertex->red = pEntry->red;
                pEntry->pVertex->green = pEntry->green;
                pEntry->pVertex->blue = pEntry->blue;
                pEntry->pVertex->redDelta = pEntry->redDelta;
                pEntry->pVertex->greenDelta = pEntry->greenDelta;
                pEntry->pVertex->blueDelta = pEntry->blueDelta;

                quadIndex = (pEntry->slot + pEntry->age) & 7;
        quadSlot = quadIndex;
                pEntry->pVertex->x0 = pEntry->screenA[2 * quadSlot];
                pEntry->pVertex->y0 = pEntry->screenA[2 * quadSlot + 1];
                pEntry->pVertex->x2 = pEntry->screenB[2 * quadSlot];
                pEntry->pVertex->y2 = pEntry->screenB[2 * quadSlot + 1];
            }

            pEntry->pVertex->x1 = pEntry->screenA[2 * pEntry->slot];
            pEntry->pVertex->y1 = pEntry->screenA[2 * pEntry->slot + 1];
            pEntry->pVertex->x3 = pEntry->screenB[2 * pEntry->slot];
            pEntry->pVertex->y3 = pEntry->screenB[2 * pEntry->slot + 1];
        } else {
            otz = pEntry->jointIndex;
            CompMatrix(&pRoot->localTransform, &pRoot[otz].globalTransform, pScratch);
            SetRotMatrix(pScratch);
            SetTransMatrix(pScratch);

            quadSlot = pEntry->slot & 1;
            pQuadA = (u8*)pEntry + 0x1C + 0x10 * quadSlot;
            pQuadB = (u8*)pEntry + 0x3C + 0x10 * quadSlot;

            gte_ldv0(&pEntry->sourceA);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl(pQuadA);

            gte_ldv0(&pEntry->sourceB);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl(pQuadB);

            pEntry->age++;
            if (pEntry->age == 0) {
                continue;
            }

            if (pEntry->numFrames < pEntry->age || pEntry->pVertex == NULL) {
                pEntry->age = 1;
                pEntry->pVertex = LibGearAllocVertex(pEntry->pVertexBuffer, pEntry->isSemiTrans);
                pEntry->pVertex->is3D = 1;
                pEntry->pVertex->age = 0;
                pEntry->pVertex->lifetime = pEntry->lifetime;
                pEntry->pVertex->red = pEntry->red;
                pEntry->pVertex->green = pEntry->green;
                pEntry->pVertex->blue = pEntry->blue;
                pEntry->pVertex->redDelta = pEntry->redDelta;
                pEntry->pVertex->greenDelta = pEntry->greenDelta;
                pEntry->pVertex->blueDelta = pEntry->blueDelta;

                pBankA = &pEntry->screenA[8 * (1 - quadSlot)];
                pBankB = &pEntry->screenB[8 * (1 - quadSlot)];

                pEntry->pVertex->x0 = pBankA[0];
                pEntry->pVertex->y0 = pBankA[2];
                pEntry->pVertex->z0 = pBankA[4];
                pEntry->pVertex->x2 = pBankB[0];
                pEntry->pVertex->y2 = pBankB[2];
                pEntry->pVertex->z2 = pBankB[4];
            }

            pEntry->pVertex->x1 = *(u16*)(pQuadA + 0);
            pEntry->pVertex->y1 = *(u16*)(pQuadA + 4);
            pEntry->pVertex->z1 = *(u16*)(pQuadA + 8);
            pEntry->pVertex->x3 = *(u16*)(pQuadB + 0);
            pEntry->pVertex->y3 = *(u16*)(pQuadB + 4);
            pEntry->pVertex->z3 = *(u16*)(pQuadB + 8);
        }

        pEntry++;
    }
}
#endif




// Decoded from the .s, verified against the near-twin function LibGearRenderModel
// in this file (its joint loop is already matched - start from it):
//
// PARK_NOTE 1 — signature (7 params, frame 0xE0, no gp use): 'void func_801DCEC8(Model* pModel,
// MATRIX* pLightMatrix, MATRIX* pViewMatrix, s32 renderMode, s16 frameStep, u_long* pOt, s32
// packetIndex)'.
// PARK_NOTE 2 — early exit: 'if (pModel->doUpdate == 0) return;' ('lbu 0x34' / beqz to the
// epilogue at 0x1BC4).
// PARK_NOTE 3 — scratch matrices: 0x1F800000, 0x1F800020, 0x1F800040 are MATRIX* bases (use the
// existing 'PSX_SCRATCH' idiom as 'LibGearRenderModel' at main.c:390 does), plus a fourth
// scratch whose base register is the literal constant 0x1F80000E, used for SetLightMatrix and
// CompMatrix output inside the joint loop — that odd base is retail's, not a typo.
// PARK_NOTE 4 — phase 1 (0xEC8-0x1310), root/packet setup, no known C yet:
// CompMatrix(pLightMatrix, &pSkeleton->localTransform, scratch40); if '!(pModel->flags & 1)'
// then CompMatrix(&pSkeleton->localTransform, &pSkeleton[1].globalTransform, scratch00) +
// SetRotMatrix/SetTransMatrix(scratch00), then a GTE projection block: two MVMVA with swc2
// $25-$27 stores (the 3.x macro family, 'gte_stlvnl'), 'ratan2' of the projected deltas, 'neg'
// into an SVECTOR at sp+0x20, 'RotMatrix(&svec, scratch20)', writes to 0x1F800034/38/3C,
// 'CompMatrix(pLightMatrix, &pSkeleton->globalTransform, scratch20)', then a signed divide-by-4
// clamp: 'v = pModel->scale - ((pModel->ground - pSkeleton->translation.y) / 4); if (v < 0) v =
// 0;' stored as the diagonal of a scratch matrix, then 'MulMatrix(scratch20, scratch00)',
// SetRotMatrix/SetTransMatrix(scratch20).
// PARK_NOTE 5 — phase 1b (0x1110-0x1310), bounding-box corners + OT link: four 'RTPS' calls load
// SVECTORs at sp+0x20 built from 'pModel->width'/'pModel->depth' (offsets 0x26/0x28,
// sign-flipped per corner), store SXY2 with 'swc2 $14' into 'pModel->polys[packetIndex]' at
// +8/+0x10/+0x18/+0x20, read SZ3 with 'mfc2 $19' + 'sra 2' (⇒ the 'gte_stsz3_val'-style
// read-back) and keep the max in a stack local at 0x48(sp). Then the OT link: 'word = (prim.tag
// & 0xFF000000) | (otEntry & 0x00FFFFFF)' and the mirror poke on the OT slot, 'if (otz >= 0x2D8)
// otz = 0x2D8;', and 'pModel->depthShade = 0x6B - (otz / 8)' (0x2D8, 0x6B and the '+7' before 'sra 3'
// are all visible here — a constant round will want names).
// PARK_NOTE 6 — phase 2 (0x1314): 'MulMatrix0(pViewMatrix, &pSkeleton->globalTransform,
// scratch20);' then the joint loop 'for (i = 1; i < pSkeleton->numChildren; i++)' with 'if
// (pJoint->jointIndex != 0xFFFF)': MulMatrix0(scratch20, &pJoint->globalTransform,
// lightScratch); SetLightMatrix(lightScratch); CompMatrix(scratch ?, &pJoint->globalTransform,
// lightScratch); 'if (pJoint->rotation.w? (lh 0x4A) > 0)' writes the light colour halfwords at
// 0x1F800002/8/E from scratch+2/+8/+0xE else zeros, then SetRotMatrix/SetTransMatrix and
// 'ModelRenderPacket(pMesh->pParts[pJoint->jointIndex],
// ((void**)&pJoint->pModelPacketBuffer)[packetIndex], pOt, renderMode)'. **This loop is the
// near-twin of the already-matched 'LibGearRenderModel' (main.c:390) — start the body from that
// function.**
// PARK_NOTE 7 — phase 3 (0x1450-0x16B4), model-list loop: 'for (i = 0; i <
// pModel->numModelListEntries; i++)' over 'Temp9 pModel->pModelListEntries' (stride 0x24),
// skipped when 'entry->unk0 < 0'. Per entry: an SVECTOR at sp+0x60 = '{
// (s16)((-g_LibGearSwingScale * rsin(*(s16*)(entry+0x56) + 0x400)) >> 12), pModel->swingOffsetY,
// (s16)((g_LibGearSwingScale * rcos(...)) >> 12) }' (note the '+0xFFF' before 'sra 12'
// signed-divide fixup); 'CompMatrix(&pSkeleton->localTransform,
// &pSkeleton[entry->unk0].globalTransform, lightScratch)'; MVMVA+swc2 $25-$27 into a stack
// SVECTOR at 0x50(sp); a loop 'for (j = 0; j < entry->unk0x0E? count; j++)' writing three 'lhu'
// from the projected vector into each of 'entry->pUnk1C[j]''s +4/+6/+8 (two offsets must come
// from the Temp9 view, which is still opaque at 0x0-0x13 and 0x14-0x20); a second loop over
// 'entry->unk0E' writing the projected xyz into 'entry'+0xC+16*j; then 'func_801E22F8(entry,
// &svec60, pLightMatrix, pOt, frameStep, packetIndex, pModel->ground)'.
// PARK_NOTE 8 — phase 4 (0x16B8): 'for (i = 0; i < pModel->numTextures; i++)
// func_801E1258(&pModel->pTextures[i], frameStep);' (stride 0x30).
// PARK_NOTE 9 — phase 5 (0x16EC-0x1BC0), colour-entry loop over 'UnkInner1
// pModel->pColorEntries' (stride 0x70), skipped when 'entry->unk0 < 0': 'entry->unk54 =
// (entry->unk54 - 1) & 7;' then 'if (entry->unk56 == 0)' the one-quad path ('RTPS' on
// 'entry+0xC', 'swc2 $14' to 'entry + 0x1C + 4*entry->unk54' then 'entry+0x14' → '+0x3C +
// 4*unk54', 'LibGearAllocVertex(g_LibGearVertexBufferPtr, entry->unk... / * lbu at -0x5(s1) *
// /)', 'vertex->unkE = 0', lifetime/colour stores from entry 0x5A..0x66, then the 4 corners from
// 'entry[0x1C + 4*((unk54+unk56)&7)]' etc.) else the two-quad path with 'MVMVA'+'swc2 $25-$27'
// into two vertices selected by 'unk54 & 1' and 'LibGearAllocVertex'. The 'lbu -0x5($s1)' / 'lw
// -0x4($s1)' reads are 'entry->unk?' fields just before +0x70 — the loop pointer is already
// advanced, so those are 'pColorEntries[i].…' at 0x6B/0x6C of the previous-entry layout; that is
// where the 0x70 stride must be nailed down.
// PARK_NOTE 10 — globals used: 'g_GfxOTDepthShift' (s32, OT index) and 'g_LibGearSwingScale'
// (s16, swing amplitude); scratchpad bases 0x1F800000/0x20/0x40/0x0E. 'Model', 'Temp8', 'Temp9',
// 'UnkInner1', 'Vertex', 'VertexBuffer' all already exist in 'include/libgear/main.h' and look
// sufficient — no header change expected.
//
// CORRECTIONS after writing the body (the full body is parked above, 87.92%):
// - PARK_NOTE 3 is wrong about the fourth base: $s7 is loaded with a bare
//   'lui $s7,0x1F80' and no 'ori', so it is 0x1F800000 (PSX_SCRATCH), not 0x1F80000E.
//   splat prints (0x1F80000E>>16) only because some symbol access used that hi part.
//   The 'light colour' halfwords at 0x1F800000/2/8/E are plain fields of the scratch
//   MATRIX (m[0][0], m[0][1], m[1][1], m[2][1]), and the joint loop's
//   SetLightMatrix/SetRotMatrix/SetTransMatrix all take PSX_SCRATCH.
// - PARK_NOTE 9's offsets are all 8 too low: the phase-5 cursor is entry+8, so the
//   quad counter is entry+0x5C, the age 0x5E, the frame cap 0x60, and the seven u16
//   copied into the Vertex (0x1E..0x2A: lifetime, rgb, rgb deltas) are 0x62..0x6E.
//   The entry head (not covered by UnkInner1, so this file declares a local view
//   'ColorSlot'): 0x0 s16 joint index (-1 = free), 0x2 u8 3D flag, 0x3 u8 semi-trans,
//   0x4 VertexBuffer*, 0x8 Vertex*, 0xC/0x14 SVECTORs projected with the joint matrix,
//   0x1C and 0x3C two banks of 16 u16 = two 0x10-byte slots of four SXY quads each.
// - Temp9 (0x24 stride) is nailed down: +0x0 s16 (negative = free), +0x4 s16 vector
//   count for the SVECTOR array at +0x14, +0xA s16 record count for the stride-0x10
//   records at +0x18 (SVECTOR at +0, s16 joint index at +6, u16 x/y/z at +8/+A/+C).
// - Phase 4's callee takes frameStep in $a1 and func_801E22F8 takes
//   (entry, &swingVec, pLightMatrix, pOt, packetIndex, scale, ground) - the last three
//   are pushed at 0x10/0x14/0x18(sp).

// A joint's queued object (Temp3) as this update reads it. Bytes 0x4..0xE are a
// byte script while opcode & 0xF is below LIBGEAR_JOINT_OBJECT_STEP and an
// interpolation from LIBGEAR_JOINT_OPCODE_INTERPOLATE up, so they share one
// union: the script holds its start and its cursor, the interpolation its start
// and target values.
typedef struct {
    /* 0x0 */ u8* pScript;
    /* 0x4 */ u8* pCursor;
} JointObjectStep;
typedef struct {
    /* 0x0 */ s16 startX;
    /* 0x2 */ s16 startY;
    /* 0x4 */ s16 startZ;
    /* 0x6 */ s16 targetX;
    /* 0x8 */ s16 targetY;
    /* 0xA */ s16 targetZ;
} JointObjectLerp;
typedef union {
    JointObjectStep step;
    JointObjectLerp lerp;
} JointObjectValue;
typedef struct {
    /* 0x0  */ u8 inUse;
    /* 0x1  */ u8 loops;
    /* 0x2  */ u8 opcode;
    /* 0x3  */ u8 type;
    /* 0x4  */ JointObjectValue value;
    /* 0x10 */ s16 curFrame;
    /* 0x12 */ s16 endFrame;
} JointObject; // Size: 0x14

// REDO lane round 435. Best body 82.84% / 5092 bytes / 1273 insns against
// retail's 4888 / 1222 - 51 instructions over, all of it register identity plus
// arm shape; the prologue, the loop tail and the ApplyMatrix site already carry
// retail's instruction sequence apart from register names. This is the same
// function as battle/main/misc21's func_800A0838 (twin_for.py ratio 1.000; that
// unit parks the identical body at 82.84% / 5092 too), so anything learned here
// ports there and back.
//
// What this round established, each measured with diff_func.sh:
// - `u32 i;` declared BEFORE `u32 numChildren;` and `u32 numChildren` (retail
//   stores it with `sw` and tests the entry with a bare `beqz count`): i lands at
//   0x48 and count at 0x50, retail's slots. u16 gives `sh` + an sltu/beqz pair.
// - the single-walker loop `for (i = 0; i < numChildren; i++, pJoint++)` with NO
//   second pointer is what makes gcc produce retail's register copy biased by +4
//   (retail's `addiu s1,a1,4`, hence the 0x6C/0x48/0x58(s1) displacements) and
//   the +0x7C step on the spilled home as well.
// - the script cursor is written per component (`pObject->value.step.pCursor +=
//   2;` after each store) AND kept in a `pCursor` local advanced in the same
//   component; see the R500 note below, which closed this class (a pCursor
//   stored once at the end of the arm is 4888 bytes but 3 instructions short per
//   arm, so only the double advance is retail's).
// - the RELATIVE arm's literal branch reads the high byte with `lb` (signed) and
//   the low byte with `lbu` (retail `lbu $a0,0x1($v1)` / `lb $v0,0x2($v1)`), so
//   the source's high byte is a signed s8; the cursor advances before each read.
//   Six sites in the two RELATIVE arms; the rotation channel's three still come
//   out `lbu` + `sll 24`/`sra 16` (see residual 2 below).
// - the frame is 0xA0 against retail's 0xB8: this body spills a0@0x28, a3@0x30
//   and a1@0x38 and keeps a2 in $s8, where retail spills a0..a3 at
//   0x28/0x30/0x38/0x40 and reloads a2 from 0x38(sp) nine times. Declaration
//   order of the locals, u16 vs u32 count and the two walker forms were all
//   measured and none of them moves the spill order.


// R500 REDO lane: best 95.66% / 4876 bytes / 1218 insns against retail's 4888 /
// 1222 (4 instructions and 12 bytes SHORT). Every remaining difference is
// allocation plus the three items at the end; the arm shapes are retail's.
// Closed this round, each measured with diff_func.sh:
// - the four SET/ADD arms each open with `pCursor = pObject->value.step.pCursor;`
//   and then do BOTH `pCursor += 2;` and `pObject->value.step.pCursor += 2;` per
//   component. That double advance is retail's `lhu 0(a0)` / `addiu a0,a0,2`
//   next to `lw v0,8(s0)` / `addiu v0,v0,2` / `sw` (82.84 -> 86.02).
// - the six RELATIVE literal paths advance the field BEFORE each byte read
//   (`field++; low = pCursor[0]; field++; delta = *(s8*)(pCursor+1);`) and
//   combine through a u8 `low` local (86.02 -> 90.82).
// - the STEP arms want 16-bit dx/dy/dz (retail's all-zero test is `sll 16` /
//   `bnez`, i.e. it compares the low half only) while MOVE_BASE wants 32-bit
//   ones (`subu` then `mult dx,dx` with no truncation): split into s16 dx/dy/dz
//   plus s32 moveX/moveY/moveZ (90.82 -> 93.78).
// - MOVE_BASE computes ratan2 BEFORE the maxStep division (93.78 -> 95.01), and
//   `angle`/`maxStep` are s32, not s16 (95.01 -> 95.45).
// - the TRANSLATION channel block sets only pJoint->doTransform; rotation and
//   scale set doRotate as well (retail has one `sb v0,0x0(s1)` at 0x2ACC but two
//   at 0x23E4 and 0x2EA8) (95.45 -> 95.66).
// Residual, all measured:
// 1) retail spills objectType (a2) to 0x38(sp) and reloads it as t3/t4 in every
//    channel tail (nine sites); this body keeps it in $s8 instead. Retail needs
//    the register because it also copies pObject to $s6 and runs maxStep in $s0
//    in the MOVE_BASE arm. Re-ordering the local declarations does not move it.
// 2) three rotation RELATIVE literal paths still read the high byte as `lbu` +
//    `sll 24`/`sra 16` where retail has `lb` + `sll 8`; the translation
//    channel's three (32-bit LVEC3 target) do match. The s16 rotation target is
//    what lets gcc drop the sign-extending load.
// 3) two extra `nop` + `negu` pairs at the `(angle < 0 ? -angle : angle) >=
//    maxStep` clamp.
// R521 re-measured at 95.66% / 4876 bytes / 1218 insns against retail's 4888 /
// 1222; the R500 number is still honest. One finding, and it merges residual 1
// with retail's `s6` copies into a single cause: retail's nine
// `lw t3/t4,0x38(sp)` objectType reloads and its ten `addu s6,s0` copies are the
// same allocation, not two. Two
// callee-saved registers hold pObject at once in retail (`s0` the channel's
// pointer, `s6` a fresh copy made at ten block entries inside the arms), which
// is what leaves objectType without a register; our body has `$s8` free for it
// and pays no reload. Ten copies at ten entries is the signature of a
// cross-jump-merged block wanting its input in a fixed register, so the surplus
// is not a source pseudo and the four short instructions cannot be bought by
// adding one.
// Measured dead in R521 (4876 bytes unless noted): three separate per-channel
// pointer locals (`pRotObject` / `pTransObject` / `pScaleObject` instead of one
// `pObject` reused by all three) = 95.46%, 806 differing lines - supplying
// distinct pseudos makes the merge worse, so the shared `pObject` is the right
// spelling and the `s6` copy is gcc's own.
// R582 REDO lane: best 96.86% / 4908 bytes / 1226 insns against retail's 4888 /
// 1222 (20 bytes and 4 instructions OVER; the R500 body was 4 under). Everything the
// arms do is retail's; what is left is one allocator decision plus its copies.
// New this round, each measured with diff_func.sh:
// - CHANNEL HEADS: writing the three channels as
//   'if (pJoint->pRotationObject != NULL) { pObject = (JointObject*)pJoint->pRotationObject;'
//   (the field read twice: once for the test, once for the body) buys retail's
//   'lw a1,0x6C(s1)' / 'beqz a1' / delay-slot 'addu s0,a1,zero' exactly, because it
//   keeps two pseudos over one load - the same class as the pCursor double advance
//   below. 95.66 -> 96.45. A single read (the R500 body) loads straight into s0.
// - A 's16 turnAngle;' local holding 'pJoint->rotation.vy' from before the ratan2
//   subtraction to the store ('pJoint->rotation.vy = turnAngle + angle;') buys
//   retail's 'addu a1,v1,zero' copy (in the slti branch delay slot) and its
//   'addu v0,a1,a0' add. 96.45 -> 96.77.
// - The same local at the SECOND clamp site (rotation.vx inside the MOVE_BASE
//   'if (opcode == MOVE_BASE)') takes it to 96.86 / 4908 / 1226, but it emits
//   'sll v1,s4,0x10' / 'sra v1,v1,0x10' where retail RELOADS 'lh v1,0x50(s1)' after
//   the two calls - so at that site the local is a 0.09% wash with the wrong shape;
//   prefer the reloading spelling there and expect 96.77 / 4912.
// Measured dead this round:
// - parameter-as-cursor the R581 way (loop on pSkeleton itself, 'pSkeleton++', no
//   pJoint local, all reads through it) on the 96.45 body: byte-identical 4876 /
//   1218 and the same 95.66 - the pseudo was already merged, and retail's
//   'addiu s1,a1,4' biased base comes out in BOTH spellings.
// - re-reading the field after the switch ('pObject = (JointObject*)pJoint-
//   >pRotationObject;' just before the tail's curFrame++) = 95.37 / 4900 / 1224:
//   +2 insns per channel, so retail's ten 'addu s6,s0' are not a source pseudo.
// Residual, one cause: retail spills objectType (a2) to 0x38(sp) and reloads it as
// t3/t4 about nine times in the channel tails, and carries pObject in $s6 through
// the vector arms (ten 'addu s6,s0' at block entries) so that $s0 is free for
// maxStep ('addu s0,v0,v1' at 0x2230). Our body keeps objectType in $fp and pObject
// stays in $s0, so neither the reloads nor the copies exist; the frame is 0xA0
// against retail's 0xB8 with the same nine callee-saved registers. That is one
// allocno hand-out, not a spelling - see the round-462 lever.
// R592: 97.50% / 4892 bytes / 1222 insns (retail 4888 / 1222, 4 bytes over).
// The clamp was NOT an allocator tie - the body had the clamp folded into a
// variable and retail does not. Writing 'if (|angle| < maxStep) { vy = turnAngle
// + angle; } else if (angle < 0) { vy = turnAngle - maxStep; } else { vy =
// turnAngle + maxStep; }' (store repeated in every arm, i.e. the add NOT hoisted
// out of the clamp) bought +0.64% and 16 bytes at BOTH clamp sites: retail's
// 'bnez' takes the unclamped arm with the add in the branch delay slot, and the
// two clamp arms each carry their own add. 96.86 -> 97.50, 4908 -> 4892, and the
// instruction count is now retail's exactly. Folding the clamp back into
// 'angle = (angle < 0) ? -maxStep : maxStep;' restores the 4908-byte shape.
// Measured dead this round: 's16 delta' (the literal path's high byte local) =
// 95.26 / 4956 / 1238.
// What is left: (1) the literal path's high byte, retail 'lb' + 'sll 8' vs ours
// 'lbu' + 'sll 24' + 'sra 16', 3 sites = exactly the 4 surplus bytes - retail's
// sign-extended load means its '|=' keeps the 32-bit high bits, so the source
// likely ORs into an s32, not straight into the u16 field; (2) the allocator
// hand-out below, unchanged (retail $s5 = result, $s6 = pObject copy in the
// vector arms; ours $s6 = result, pObject stays in $s0).
// R593 (re-measured from this park, 97.50 / 4892 confirmed): the old note's reading
// of residual (2) is wrong in one detail and the wrongness is the useful part.
// Our body does NOT keep objectType in a register - it spills it exactly as retail
// does and reloads 'lw $t2,0x30(sp)' / 'lw $t3,0x30(sp)' (retail 'lw $t3,0x38(sp)' /
// 'lw $t4,0x38(sp)'), so the spill decision is the same and the reload registers are
// off by one because the ARG HOME SLOTS are assigned in a different order:
//   retail a0@0x28 a1@0x30 a2@0x38 a3@0x40   (plain ABI order)
//   ours   a0@0x28 a2@0x30 a3@0x38 a1@0x40   (a 3-cycle: a1 is given the last slot)
// Every secondary offset follows from that one fact - the vector arm reads the
// matrix base as 'lw $t4,0x30(sp)' in retail (pSkeleton, a1's home) and
// 'lw $11,64(sp)' here, and scale as 0x40 in retail against 0x38 here; the
// instruction stream around them is identical. So residual (2) is one stack-slot
// assignment, not a callee-saved hand-out, and the $s5/$s6 rotation above is a
// second, separate one.
// The frame is 16 bytes short (0xA8 against retail's 0xB8) and it is NOT a named
// local: the highest sp slot either body touches is 0x50 (numChildren), and
// retail's 0x54..0x8C is unused padding before the saves at 0x90. Both reserve the
// same 16-byte outgoing-arg area (vec sits at 0x10, out at 0x18 in both).
// Residual (1) re-counted off the .s: 3 sites of 'lbu 0x2(v1) / sll 0x18 / sra 0x10'
// against retail's 'lb 0x2(v1) / nop / sll 0x8' - 3 surplus instructions, and the
// whole function is only 1 instruction over retail (4892 vs 4888 bytes), so 2
// instructions are missing elsewhere in the stream and (1) alone cannot balance it.
// Not tried this round: the arg-home order (no spelling known to move it - the two
// levers that touch it, R400's 'u8 parameter read after a call is copied to a fresh
// slot' and R496's default-copy, both work through a copy that ADDS a slot, and
// retail here wants 16 unused bytes, not a used one); a 3-minute permuter run was
// not spent because the body is below the 99% threshold.
// R602: 97.42% / 4880 bytes / 1219 insns against retail's 4888 / 1222 (8 bytes and 3 instructions SHORT; the R592 body was 4892 / 1 over at 97.50).
// The three surplus instructions are GONE and they were exactly the literal-path
// high-byte sites: retail's 'lb 0x2(v1)' + 'sll 0x8' needs the OR to be done in a
// 32-bit value, so the s16 rotation target must not narrow the shift operand.
// Writing 'literal = low | (delta << 8); pJoint->rotation.vX = literal;' through a
// shared 's32 literal;' local reproduces retail at all three sites (the translation
// channel always matched because its destination is 32-bit). Measured dead on the
// same body: 's16 literal' (back to lbu + sll 24 + sra 16), the inline form
// (97.50 / 4892 / 1223, the R592 park).
// What is left is now EXACTLY the three documented residuals and nothing else:
// (1) retail's three 'move s6,s0' (ten sites over the function, three inside the
//     STEP/MOVE_BASE arms' 'j' delay slots): pObject is copied to $s6 whenever an
//     arm needs $s0 for a division result, which is register pressure our body does
//     not have - R521 measured separate per-channel pointer locals as worse (95.46),
//     R582 re-reading the field per channel costs 2 insns per channel, so 1219 + the
//     3 copies = retail's 1222 exactly and no unexplained instruction remains.
// (2) the four incoming arg home slots are assigned a0,a2,a3,a1 here against retail's
//     ABI order a0,a1,a2,a3 (round-593 appendix in levers.md: every secondary
//     reload offset in the body follows from it, one fact, not a register tie).
// (3) the frame is 0xA8 against retail's 0xB8; the highest slot either body touches
//     is 0x50, so retail's surplus is a backend reservation the C cannot name.
// Both (2) and (3) have no known spelling; park on them.
// R643 (lib_gear lane): re-measured 97.42% / 4880 bytes / 1219 insns (retail 4888 / 1222) - the
// R602 body above, unchanged, so all three residuals below still stand verbatim.
// MEASURED THIS ROUND, the frame residual (3) is reachable only at the cost of (2): adding a dead
// 'u_long unusedFrame[4];' as the FIRST declaration puts the frame on retail's exact 0xB8 with the
// ten saves on retail's 0x90..0xB4 (the whole prologue/epilogue goes instruction-identical) and
// scores 97.41% at the same 4880 bytes, because an expand-time object takes the LOWEST var slot -
// the array takes 0x10, and every used slot moves up 16 (arg homes 0x38/0x40/0x48/0x50, numChildren
// 0x58). Declaring it anywhere else gives the same shift (round 428's rule: expand-time objects are
// allotted first, from the bottom, then alter_reg spills upward), and retail's surplus is ABOVE the
// spills (its highest sp access is 0x50; 0x54..0x8F is referenced nowhere), so the 16 bytes are
// not source-reachable. Frame residual CLOSED by measurement - do not re-add a dead local here.
// R666 (lib_gear lane): NEW BEST 98.25% / 4888 bytes / 1221 insns against retail's 4888 / 1222 -
// the SIZE IS RETAIL'S EXACTLY (the R602 park was 4880 / 1219, 8 bytes and 3 instructions short, so
// it could never link). Three edits ported from the battle twin func_800A0838's round-658 body
// (twin_for.py ratio 1.000; the twin measures the same 98.25 / 4888 / 1221 on this body):
// 1. the R602 's32 literal;' local is GONE. With the clamp no longer folded, the literal path's
//    high-byte site is retail's 'lb'+'sll 8' at all three rotation sites without it, and the shared
//    'literal' local - which was R602's whole gain - is what makes the body 8 bytes short here.
//    Removing it buys +0.83% and retail's exact size together.
// 2. both clamp sites are the 3-arm form with the NON-NEGATIVE arm first ('else if (angle >= 0)
//    { + maxStep } else { - maxStep }'), and the SECOND site (rotation.vx inside MOVE_BASE) reads
//    pJoint->rotation.vx INLINE at all three arms instead of through the turnAngle local, so the
//    'lh v1,0x50(s1)' re-read happens after the two calls as retail's does.
// 3. the scale channel caches 'command = pObject->opcode & LIBGEAR_JOINT_OPCODE_MASK;' and uses it
//    for both the switch and the LOOPED tail's ACCUMULATE test (retail re-truncates with
//    'andi v1,$reg,0xFF' there, i.e. a u8 local). Measured on this body: the inline
//    '(pObject->opcode & MASK)' switch + inline tail compare is 97.43% / 4888 / 1221 (719 differing
//    lines against 683 here), so the u8 local is worth 0.82% at identical size.
// Residual, unchanged from the R602 note except that the instruction count now balances: retail
// carries pObject in BOTH $s0 and $s6 (ten 'addu s6,s0' at arm entries, three of them in the
// STEP/MOVE_BASE arms' 'j' delay slots) because the MOVE_BASE arm gives maxStep $s0; our body keeps
// pObject in $s0 alone, so the copies are absent and the one missing instruction is one of them.
// That is one global_alloc hand-out, not a spelling (R521/R582 measured per-channel pointer locals
// 95.46, the field re-read per channel +2 insns per channel, Park's per-arm copy 4912 bytes over).
// The other two residuals stand: the arg home slots come out a0,a2,a3,a1 here against retail's ABI
// order a0,a1,a2,a3 (every secondary reload offset follows from it), and the frame is 0xB0 against
// retail's 0xB8 with the same ten saves (the 8 bytes are unused padding above our spills - R643
// closed the dead-local route). Below 99%, so no permuter run per the brief.
// R697 (lib_gear lane): un-parked and RE-MEASURED live - 98.25% / 4888 bytes (retail's exact
// size) / 1221 insns, so the R666 numbers below are not stale and the body in the park IS the
// best known. One new fact read off this unit's own compiled .s (build/src/.../main.c.s), which
// names the residual exactly: OUR body puts 'result' in $s6 (22 refs: 'move $22,$0' at the
// prologue, 18 'ori $22,$22,<bit>' accumulations, 'move $2,$22' in the epilogue) and puts a
// MOVE_BASE arm delta in $s5 ('subu $21,$3,$2; mult $21,$21' ... 'subu $4,$0,$21'), while
// retail has 'result' in $s5 ('addu $s5,$zero,$zero', 'addu $v0,$s5,$zero') and spends $s6
// on a SECOND pObject allocno. Our body emits ZERO 'addu $s6,$s0' copies against retail's ten,
// and our MOVE_BASE moveX lands in $s5 where retail has it in $s3 - i.e. the whole residual is
// one rank permutation of the same callee-saved set (s0=pObject, s1=pJoint are the same on both
// sides; the save set and ra are identical), not a missing value. That is the 'do not reorder
// locals to move a callee-saved hand-out' lever (all six declaration orders measured unchanged on
// the twin body) plus the round-593 arg-home-slot appendix for the a0,a2,a3,a1 vs a0..a3 stores,
// both already closed by measurement. Below 99%, so no permuter run per the brief; the twin
// func_800A0838 ran one on this identical body in R666 and both candidates were dead code.
// R734 (lib_gear park lane): re-measured live, NEW BEST 98.53% / 4876 bytes / 1218 insns against retail's
// 4888 / 1222, 668 differing lines (the R666/R697 parked body read 98.25 / 4888 / 683). The gain is the
// R602 literal-path fix restored: 'value = low | (delta << 8); pJoint->rotation.vX = value;' through a
// shared 's32 value;' makes all three rotation literal sites emit retail's 'lb 0x2(v1)' + 'sll v0,v0,0x8'
// instead of 'lbu' + 'sll 24' + 'sra 16' - a s16 destination lets cc1 load the high byte unsigned.
// New on the R666 body, so nobody retries it: '*(s8*)&pCursor[1]' and '*(s8*)(pCursor + 1)' both fold
// back to lbu+sll24+sra16 at those three sites (byte-identical, 98.25), so the 32-bit intermediate is
// what the spelling needs, not a signed load; the translation channel always matched because its
// destination (LVEC3) is 32-bit.
// The cost is 12 bytes: this body is 3 instructions SHORT of retail, and the diff names the deficit
// exactly - only THREE '-move s6,s0' rows remain (retail copies pObject into $s6 at three arm exits
// whose 'j' delay slots our body fills with the next arm's first operation). 1218 + 3 = retail's 1222.
// Residual is therefore three named constructs, all closed by measurement in the notes below:
// (1) those three copies (one allocator hand-out; R521 per-channel pointer locals 95.46, R582 re-reading
// the field 2 insns per channel, R697 the compiled .s read), (2) incoming arg home slots landing
// a0,a2,a3,a1 against retail's a0,a1,a2,a3, (3) frame 0xB0 against retail's 0xB8 with the same saves.
// Parked at 98.53 rather than R666's exact-size 98.25 (4888) because it scores higher AND its only
// remaining size delta is the named one; a round that wants a linkable-size body instead can restore
// that variant from git. Below 99%, so no permuter run per the brief.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/lib_gear/nonmatchings/main/main", func_801DDBF8);
#else
s32 func_801DDBF8(Temp4* pList, ModelJoint* pSkeleton, u32 objectType, s32 scale) {
    s32 result;
    JointObject* pObject;
    ModelJoint* pJoint;
    u32 i;
    u32 numChildren;
    s16 frame;
    u8* pCursor;
    u8 opcode;
    u8 command;
    s8 delta;
    u8 low;
    SVECTOR vec;
    VECTOR out;
    s16 dx;
    s16 dy;
    s16 dz;
    s32 dist;
    s32 angle;
    s32 maxStep;
    s32 moveX;
    s32 moveY;
    s32 moveZ;
    s16 turnAngle;
    s32 value;

    result = 0;
    numChildren = pSkeleton->numChildren;
    pJoint = pSkeleton;

    for (i = 0; i < numChildren; i++, pJoint++) {

        // Rotation channel
        if (pJoint->pRotationObject != NULL) {
            pObject = (JointObject*)pJoint->pRotationObject;
            opcode = pObject->opcode;

            switch (opcode & LIBGEAR_JOINT_OPCODE_MASK) {
            case LIBGEAR_JOINT_OBJECT_SET:
                pCursor = pObject->value.step.pCursor;
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    pJoint->rotation.vx = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    pJoint->rotation.vy = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    pJoint->rotation.vz = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_RELATIVE:
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pJoint->rotation.vx += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        value = low | (delta << 8);
                        pJoint->rotation.vx = value;
                    }
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pJoint->rotation.vy += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        value = low | (delta << 8);
                        pJoint->rotation.vy = value;
                    }
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pJoint->rotation.vz += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        value = low | (delta << 8);
                        pJoint->rotation.vz = value;
                    }
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ADD:
                pCursor = pObject->value.step.pCursor;
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    pJoint->rotation.vx += *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    pJoint->rotation.vy += *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    pJoint->rotation.vz += *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                break;

            case LIBGEAR_JOINT_OPCODE_INTERPOLATE:
                frame = pObject->curFrame + 1;
                pJoint->rotation.vx = pObject->value.lerp.startX +
                    (pObject->value.lerp.targetX * frame) / pObject->endFrame;
                pJoint->rotation.vy = pObject->value.lerp.startY +
                    (pObject->value.lerp.targetY * frame) / pObject->endFrame;
                pJoint->rotation.vz = pObject->value.lerp.startZ +
                    (pObject->value.lerp.targetZ * frame) / pObject->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP:
                dx = (pObject->value.lerp.targetX - pJoint->rotation.vx) / pObject->endFrame;
                dy = (pObject->value.lerp.targetY - pJoint->rotation.vy) / pObject->endFrame;
                dz = (pObject->value.lerp.targetZ - pJoint->rotation.vz) / pObject->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pObject->curFrame = pObject->endFrame;
                    pJoint->rotation.vx = pObject->value.lerp.targetX;
                    pJoint->rotation.vy = pObject->value.lerp.targetY;
                    pJoint->rotation.vz = pObject->value.lerp.targetZ;
                } else {
                    pJoint->rotation.vx += dx;
                    pJoint->rotation.vy += dy;
                    pJoint->rotation.vz += dz;
                    pObject->curFrame = 0;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pObject->value.lerp.startX += pObject->value.lerp.targetX;
                pJoint->rotation.vx += pObject->value.lerp.startX;
                pObject->value.lerp.startY += pObject->value.lerp.targetY;
                pJoint->rotation.vy += pObject->value.lerp.startY;
                pObject->value.lerp.startZ += pObject->value.lerp.targetZ;
                pJoint->rotation.vz += pObject->value.lerp.startZ;
                break;

            case LIBGEAR_JOINT_OPCODE_MOVE_BASE:
            case LIBGEAR_JOINT_OPCODE_MOVE_BASE + 1:
                moveX = pObject->value.lerp.targetX - pJoint->translation.x;
                moveY = pObject->value.lerp.targetY - pJoint->translation.y;
                moveZ = pObject->value.lerp.targetZ - pJoint->translation.z;
                dist = SquareRoot0((moveX * moveX) + (moveY * moveY) + (moveZ * moveZ)) + 1;
                turnAngle = pJoint->rotation.vy;
                angle = (ratan2(-moveX, -moveZ) - turnAngle) & LIBGEAR_ANGLE_MASK;
                if (angle >= LIBGEAR_ANGLE_HALF_TURN) {
                    angle -= LIBGEAR_ANGLE_FULL_TURN;
                }
                maxStep = pObject->value.lerp.startY +
                    ((dist + pObject->curFrame) * pObject->value.lerp.startZ) /
                        pObject->value.lerp.startX;
                if ((angle < 0 ? -angle : angle) < maxStep) {
                    pJoint->rotation.vy = turnAngle + angle;
                } else if (angle >= 0) {
                    pJoint->rotation.vy = turnAngle + maxStep;
                } else {
                    pJoint->rotation.vy = turnAngle - maxStep;
                }
                if ((opcode & LIBGEAR_JOINT_OPCODE_MASK) == LIBGEAR_JOINT_OPCODE_MOVE_BASE) {
                    angle = (ratan2(moveY, SquareRoot0((moveX * moveX) + (moveZ * moveZ))) -
                                pJoint->rotation.vx) &
                        LIBGEAR_ANGLE_MASK;
                    if (angle >= LIBGEAR_ANGLE_HALF_TURN) {
                        angle -= LIBGEAR_ANGLE_FULL_TURN;
                    }
                    if ((angle < 0 ? -angle : angle) < maxStep) {
                        pJoint->rotation.vx = pJoint->rotation.vx + angle;
                    } else if (angle >= 0) {
                        pJoint->rotation.vx = pJoint->rotation.vx + maxStep;
                    } else {
                        pJoint->rotation.vx = pJoint->rotation.vx - maxStep;
                    }
                }
                if (pObject->curFrame < LIBGEAR_JOINT_FRAME_ACCUMULATE_MAX) {
                    pObject->curFrame += pObject->endFrame;
                }
                break;
            }

            pObject->curFrame++;
            if (pObject->curFrame >= pObject->endFrame) {
                if (pObject->loops == 0) {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_FINISHED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_FINISHED_ANY;
                    LibGearFreeJointObject(pList, (Temp3*)pObject);
                    pJoint->pRotationObject = NULL;
                } else {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_LOOPED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_LOOPED_ANY;
                    if ((opcode & LIBGEAR_JOINT_OPCODE_MASK) < LIBGEAR_JOINT_OPCODE_INTERPOLATE) {
                        pObject->curFrame = 0;
                        pObject->value.step.pCursor = pObject->value.step.pScript;
                    } else {
                        pObject->curFrame = -1;
                        if ((opcode & LIBGEAR_JOINT_OPCODE_MASK) == LIBGEAR_JOINT_OBJECT_ACCUMULATE) {
                            pObject->value.lerp.targetX = 0;
                            pObject->value.lerp.targetY = 0;
                            pObject->value.lerp.targetZ = 0;
                        }
                    }
                }
            } else {
                if (pObject->type == objectType) {
                    result |= LIBGEAR_JOINT_UPDATE_ADVANCED;
                }
                result |= LIBGEAR_JOINT_UPDATE_ADVANCED_ANY;
            }

            pJoint->doRotate = TRUE;
            pJoint->doTransform = TRUE;
        }

        // Translation channel
        if (pJoint->pTranslationObject != NULL) {
            pObject = (JointObject*)pJoint->pTranslationObject;
            opcode = pObject->opcode;

            switch (opcode & LIBGEAR_JOINT_OPCODE_MASK) {
            case LIBGEAR_JOINT_OBJECT_SET:
                pCursor = pObject->value.step.pCursor;
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    pJoint->translation.x = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    pJoint->translation.y = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    pJoint->translation.z = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_RELATIVE:
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pJoint->translation.x += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        pJoint->translation.x = low | (delta << 8);
                    }
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pJoint->translation.y += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        pJoint->translation.y = low | (delta << 8);
                    }
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pJoint->translation.z += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        pJoint->translation.z = low | (delta << 8);
                    }
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ADD:
                pCursor = pObject->value.step.pCursor;
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    vec.vx = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                } else {
                    vec.vx = 0;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    vec.vy = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                } else {
                    vec.vy = 0;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    vec.vz = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                } else {
                    vec.vz = 0;
                }
                vec.vx = (vec.vx * pJoint->scale.vx) >> 12;
                vec.vy = (vec.vy * pJoint->scale.vy) >> 12;
                vec.vz = (vec.vz * pJoint->scale.vz) >> 12;
                ApplyMatrix(&pJoint->globalTransform, &vec, &out);
                pJoint->translation.x += (scale * out.vx) >> 12;
                pJoint->translation.y += (scale * out.vy) >> 12;
                pJoint->translation.z += (scale * out.vz) >> 12;
                break;

            case LIBGEAR_JOINT_OPCODE_INTERPOLATE:
                frame = pObject->curFrame + 1;
                pJoint->translation.x = pObject->value.lerp.startX +
                    (pObject->value.lerp.targetX * frame) / pObject->endFrame;
                pJoint->translation.y = pObject->value.lerp.startY +
                    (pObject->value.lerp.targetY * frame) / pObject->endFrame;
                pJoint->translation.z = pObject->value.lerp.startZ +
                    (pObject->value.lerp.targetZ * frame) / pObject->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP:
                dx = (pObject->value.lerp.targetX - pJoint->translation.x) / pObject->endFrame;
                dy = (pObject->value.lerp.targetY - pJoint->translation.y) / pObject->endFrame;
                dz = (pObject->value.lerp.targetZ - pJoint->translation.z) / pObject->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pObject->curFrame = pObject->endFrame;
                    pJoint->translation.x = pObject->value.lerp.targetX;
                    pJoint->translation.y = pObject->value.lerp.targetY;
                    pJoint->translation.z = pObject->value.lerp.targetZ;
                } else {
                    pJoint->translation.x += dx;
                    pJoint->translation.y += dy;
                    pJoint->translation.z += dz;
                    pObject->curFrame = 0;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pObject->value.lerp.startX += pObject->value.lerp.targetX;
                pJoint->translation.x += pObject->value.lerp.startX;
                pObject->value.lerp.startY += pObject->value.lerp.targetY;
                pJoint->translation.y += pObject->value.lerp.startY;
                pObject->value.lerp.startZ += pObject->value.lerp.targetZ;
                pJoint->translation.z += pObject->value.lerp.startZ;
                break;
            }

            pObject->curFrame++;
            if (pObject->curFrame >= pObject->endFrame) {
                if (pObject->loops == 0) {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_FINISHED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_FINISHED_ANY;
                    LibGearFreeJointObject(pList, (Temp3*)pObject);
                    pJoint->pTranslationObject = NULL;
                } else {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_LOOPED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_LOOPED_ANY;
                    if ((opcode & LIBGEAR_JOINT_OPCODE_MASK) < LIBGEAR_JOINT_OPCODE_INTERPOLATE) {
                        pObject->curFrame = 0;
                        pObject->value.step.pCursor = pObject->value.step.pScript;
                    } else {
                        pObject->curFrame = -1;
                        if ((opcode & LIBGEAR_JOINT_OPCODE_MASK) == LIBGEAR_JOINT_OBJECT_ACCUMULATE) {
                            pObject->value.lerp.targetX = 0;
                            pObject->value.lerp.targetY = 0;
                            pObject->value.lerp.targetZ = 0;
                        }
                    }
                }
            } else {
                if (pObject->type == objectType) {
                    result |= LIBGEAR_JOINT_UPDATE_ADVANCED;
                }
                result |= LIBGEAR_JOINT_UPDATE_ADVANCED_ANY;
            }

            pJoint->doTransform = TRUE;
        }

        // Scale channel; it has no script form, so its opcode starts at the interpolation
        if (pJoint->pScaleObject != NULL) {
            pObject = (JointObject*)pJoint->pScaleObject;
            command = pObject->opcode & LIBGEAR_JOINT_OPCODE_MASK;
            switch (command) {
            case LIBGEAR_JOINT_OPCODE_INTERPOLATE:
                frame = pObject->curFrame + 1;
                pJoint->scale.vx = pObject->value.lerp.startX +
                    (pObject->value.lerp.targetX * frame) / pObject->endFrame;
                pJoint->scale.vy = pObject->value.lerp.startY +
                    (pObject->value.lerp.targetY * frame) / pObject->endFrame;
                pJoint->scale.vz = pObject->value.lerp.startZ +
                    (pObject->value.lerp.targetZ * frame) / pObject->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP:
                dx = (pObject->value.lerp.targetX - pObject->value.lerp.startX) /
                    pObject->endFrame;
                dy = (pObject->value.lerp.targetY - pObject->value.lerp.startY) /
                    pObject->endFrame;
                dz = (pObject->value.lerp.targetZ - pObject->value.lerp.startZ) /
                    pObject->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pObject->curFrame = pObject->endFrame;
                    pJoint->scale.vx = pObject->value.lerp.targetX;
                    pJoint->scale.vy = pObject->value.lerp.targetY;
                    pJoint->scale.vz = pObject->value.lerp.targetZ;
                } else {
                    pObject->value.lerp.startX += dx;
                    pObject->value.lerp.startY += dy;
                    pObject->value.lerp.startZ += dz;
                    pJoint->scale.vx = pObject->value.lerp.startX;
                    pJoint->scale.vy = pObject->value.lerp.startY;
                    pJoint->scale.vz = pObject->value.lerp.startZ;
                    pObject->curFrame = 0;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pObject->value.lerp.startX += pObject->value.lerp.targetX;
                pJoint->scale.vx += pObject->value.lerp.startX;
                pObject->value.lerp.startY += pObject->value.lerp.targetY;
                pJoint->scale.vy += pObject->value.lerp.startY;
                pObject->value.lerp.startZ += pObject->value.lerp.targetZ;
                pJoint->scale.vz += pObject->value.lerp.startZ;
                break;
            }

            pObject->curFrame++;
            if (pObject->curFrame >= pObject->endFrame) {
                if (pObject->loops == 0) {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_FINISHED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_FINISHED_ANY;
                    LibGearFreeJointObject(pList, (Temp3*)pObject);
                    pJoint->pScaleObject = NULL;
                } else {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_LOOPED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_LOOPED_ANY;
                    pObject->curFrame = -1;
                    if (command == LIBGEAR_JOINT_OBJECT_ACCUMULATE) {
                        pObject->value.lerp.targetX = 0;
                        pObject->value.lerp.targetY = 0;
                        pObject->value.lerp.targetZ = 0;
                    }
                }
            } else {
                if (pObject->type == objectType) {
                    result |= LIBGEAR_JOINT_UPDATE_ADVANCED;
                }
                result |= LIBGEAR_JOINT_UPDATE_ADVANCED_ANY;
            }

            pJoint->doRotate = TRUE;
            pJoint->doTransform = TRUE;
        }
    }

    return result;
}
#endif
















// Applies one keyframe-block frame to every joint but the root. Same function as
// battle/main/misc21's BattleApplySpriteAnimFrame: the s32 return and the
// single `i` carrying the block's type test are what make retail's epilogue
// (`andi v0,count,0xFFFF` in the loop's back-edge delay slot) come out.
s32 LibGearApplyKeyframeFrame(ModelJoint* pSkeleton, s16* pFrame) {
    ModelJoint* pJoint;
    Temp3* pObject;
    u16 rotFrame;
    u16 transFrame;
    u16 numRotFrames;
    u16 numTransFrames;
    u16 flags;
    u16 count;
    s32 skipFirst;
    s32 i;
    s32 x;
    s32 y;
    s32 z;
    s32 stride;
    KeyframeBlock* pKeyframes;

    pKeyframes = (KeyframeBlock*)pFrame;
    rotFrame = 0;
    transFrame = 0;
    i = (s16)pKeyframes->type;
    skipFirst = i == 0;
    numRotFrames = pKeyframes->numRotFrames;
    numTransFrames = pKeyframes->numTransFrames;
    flags = pKeyframes->flags;
    pFrame = pKeyframes->keyframes;
    if (skipFirst) {
        stride = numRotFrames + 1;
        pFrame += stride * 3;
    }
    count = pSkeleton->numChildren - 1;
    pJoint = pSkeleton;
    for (i = 0; i < count; i++) {
        pJoint++;
        if (!(flags & LIBGEAR_KEYFRAME_NO_ROTATION) && rotFrame < numRotFrames) {
            x = *pFrame++;
            y = *pFrame++;
            z = *pFrame++;
            rotFrame++;
            if (pJoint->rotation.vx != x || pJoint->rotation.vy != y || pJoint->rotation.vz != z) {
                pObject = pJoint->pRotationObject;
                if (pObject == NULL || pObject->type != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                    pJoint->rotation.vx = x;
                    pJoint->rotation.vy = y;
                    pJoint->rotation.vz = z;
                    pJoint->doTransform = 1;
                    pJoint->doRotate = 1;
                }
            }
        }
        if (!(flags & LIBGEAR_KEYFRAME_NO_TRANSLATION) && transFrame < numTransFrames) {
            x = *pFrame++;
            y = *pFrame++;
            z = *pFrame++;
            transFrame++;
            if (pJoint->translation.x != x || pJoint->translation.y != y || pJoint->translation.z != z) {
                pObject = pJoint->pTranslationObject;
                if (pObject == NULL || pObject->type != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                    pJoint->translation.x = x;
                    pJoint->translation.y = y;
                    pJoint->translation.z = z;
                    pJoint->doTransform = 1;
                }
            }
        }
    }
    return count;
}



// R449 additions to the note below, all measured this round:
// - The keyframe-pointer tie is the SAME mechanism that blocks LibGearApplyKeyframeFrame in
//   this unit: retail coalesces the cursor onto the pBlock parameter register
//   (in-place 'addiu s1,s1,0x18'), the compile always allocates a fresh
//   register (here s2) because the add's input is still live at its def. Four
//   spellings on LibGearApplyKeyframeFrame measured byte-identical (a fresh a2 there):
//   '(s16*)pBlock + 12', 'p = (s16*)pBlock; p += 12;' (copy-prop folds the two
//   back into one add of a new pseudo), 'pBlock = (KeyframeBlock*)((s16*)pBlock
//   + 12); pKeyframe = pBlock;', and pBlock->keyframes. So gcc 2.6 does not
//   produce the in-place add from any of them; a future round should attack it
//   once for BOTH functions (see levers.md n-a-symbol-plus-a-big-immediate /
//   the two-address addsi3 note in world_map/misc6_b for the tie's mechanism).
// - u16 'frame' instead of s32: 95.57% but 1148 bytes / 287 insns (one over
//   retail's 1144), so the local is s32 with a 16-bit read retail gets from a
//   HImode load of its stack slot ('lhu t0,16(sp)' against our 'lw'): that is
//   the one non-register delta left in the body.
// - try_flags gcc-2.7.2-psx: 95.19, so the unit's preset is not the question.
// - the (s8*) casts on the two LibGearFreeJointObject calls are gone (it takes
//   Temp3*); byte-identical.
// - R462: the entry 'move s1,a2' + in-place 'addiu s1,s1,0x18' is ONE pseudo in
//   retail - the four header loads read through it (lhu t0,12(s1) ...
//   lhu t0,4(s1)) and then it is incremented in place. gcc 2.6.0 cannot produce
//   it: it propagates the parameter copy into those loads and gives the add a
//   fresh pseudo, so the header stays on a2 and the cursor takes s2. Measured
//   byte-identical to the body below (95.40%, 168 differing lines):
//   'pKeyframe = (s16*)pBlock; pKeyframe += 12;', 'pBlock++; pKeyframe =
//   (s16*)pBlock;', and 'pHeader = pBlock;' with all four header loads through
//   pHeader then 'pHeader++; pKeyframe = (s16*)pHeader;'. See levers.md
//   a-parameter-home-register-is-abandoned-when-its-block-sets-it.
// objdiff 95.40%, 1144 bytes (retail's exact size, 286 instructions), every
// branch target and every slot at the same offset as the original. Both
// channels reproduce retail's own structure: the whole-word read of the
// rotation (lh x/y/z, compare, 0xFFF wrap) and of the translation (lw/lhu,
// plain difference), the release path shared by the guard-fail, unchanged and
// alloc-fail exits with the success path jumping over it, the opcode = flag + 3
// fill, and the `if (pObject != NULL) { type test } else { alloc }` spelling of
// the allocate-or-reuse step (with `else if` in the rotation arm instead it is
// 1140 bytes / 92.27%, and in both arms 1128 / 88.26%).
// What is left is ONE allocator tie that cascades: the original has pKeyframe in
// s1 with pBlock coalesced onto it (hence the entry `move s1,a2` and the in-place
// `addiu s1,s1,0x18`), x/y/z in s2/s3/s4, and pObject in a0 (hence the extra
// `addu a0,v0,zero`); here x wins s1, so pKeyframe takes s2 and the whole
// cascade shifts. Declaration order (pKeyframe first, x/y/z first, pObject
// first), s16 instead of int x/y/z, and reusing `i` for blockType (which the
// permuter proposed) all measure 95.40%. Three permuter runs (base 3748 -> 3274
// -> 2776 -> 2514 on its own word metric) produced the two arm spellings above
// and nothing further; the register swap is the remaining 4.6% (14 instructions
// of 286).
// The arguments are s32 on the evidence of the original's in-place `sw` of
// `unk6 & 1`; it then reads both (lbu 0x8C(sp), lbu 0x90(sp)) a byte at a time,
// which s32 cannot reproduce (it emits `lw`), while u8 grows the frame to 0x80
// for `type` alone and 0x88 for both by spilling them into new slots.
// R475: re-measured 95.40%, 1144 bytes (retail exact), 286 insns, 168 differing
// lines; body unchanged. Closed the frame slot access widths (the one non
// register delta): retail stores numFrames slot 0x10(sp) with `sw` twice and
// reads it with `lhu` twice at `endFrame = frame`. s32 `frame` (this body) =
// sw + lw; `u16 frame` + the test on the parameter (`if (numFrames == 0)
// frame = 1;`) = sh + lhu at 95.40 / 1144 / 286 (retail reads, wrong stores);
// `u16 frame` + test on frame = sh + lhu 95.57 / 1148 / 287 (one insn over, so
// unlinkable); `u16 numFrames` in the signature = 93.67 / 1164 / 291, frame
// 0x84. No spelling gives word stores with halfword reads, so the local stays
// s32 and the register tie of the note above is the whole residual.
// R562: re-measured from the park 95.40%, 1144 bytes / 286 insns = retail's
// exact size, 168 differing lines - unchanged. The residual is the same closed
// class as LibGearApplyKeyframeFrame (levers.md
// a-parameter-home-register-is-abandoned-when-its-block-sets-it): retail's
// move s1,a2 plus in-place addiu s1,s1,0x18 is one pseudo; every body emits
// addiu s2,a2,24 and the whole saved set rotates (x takes s1).
// New this round: x/y/z declared per-arm (block scope, so each arm has its own
// allocnos) measures WORSE at 94.98% / 1144 bytes / 286 insns, 194 lines -
// shortening their live ranges does not promote the cursor. Below 99%, so no
// permuter run; park and do not re-spell.
// R616 (this round): 97.33%, 1144 bytes = retail's exact size, 286 insns, 108 differing lines (was 95.40 / 168).
// TWO CLOSED LEVERS FOUND, both worth applying to the battle twin func_800A1CF4:
// 1. Assign the keyframe cursor FIRST, at the top of the function, and read the
//    four block-header fields THROUGH it ((KeyframeBlock*)pKeyframe), then
//    'pKeyframe += 12;'. That is what puts the cursor in s1 with x/y/z in
//    s2/s3/s4 as retail has it (95.40 -> 96.94). Every prior spelling assigned
//    the cursor after the header reads and lost s1 to x; the difference is the
//    cursor's live range starting in the entry block. Body with the parameter
//    retyped 's16* pBlock': byte-identical, so the parameter type is not it.
// 2. Carry the block type test in the LOOP COUNTER 'i' ('i = (s16)type;
//    skipFirst = i == 0;', the idiom already matched in LibGearApplyKeyframeFrame)
//    instead of its own blockType local: that is what gives retail's 'lh s6,6(s1)'
//    (blockType in a callee-saved register, reused as the counter) and removes the
//    'nop' load-delay slot the separate local cost (96.94 -> 97.33, 1148 -> 1144
//    bytes). Order matters too: the type load goes BEFORE numRotFrames or gcc puts
//    'sh t0,24(sp)' in the delay slot and the function is one instruction long.
// Residual (three constructs, all register/width): (a) 'lh s6,6(s1)' - retail reads
// the type with a SIGNED halfword, our KeyframeBlock field is u16 so we get 'lhu';
// (b) pObject in the create arm is a0 in retail ('lw v0,-4(s0); beqz; move a0,v0')
// and a1 in ours (so 100 of the 108 lines are the a0/a1 rename); (c) 'lhu t0,16(sp)'
// at endFrame against our 'lw'. try_flags: cdk 89.28, -O3 fails to compile; unit
// preset is not the question. Not at 99%, so no permuter run.
// BEST 98.74% - 1144 bytes / 286 insns = retail's EXACT size (round 652; the R616
// park was 97.33 / 108 differing lines). Frame, saved set, branch targets, all
// four call sites and every store are retail's. The ONLY residual is the WIDTH of
// three narrow loads from WORD stack slots (retail narrows, we reload wide, same
// slot and same surrounding instructions):
//   (a) 'lbu t0,0x8C(sp)' for 'pObject->loops = unk6', x2. Retail masks that slot
//       in place with 'lw/andi/sw', so the parameter is s32 in memory.
//   (b) 'lbu t0,0x90(sp)' for 'pObject->type = type', x2.
//   (c) 'lhu t0,0x10(sp)' for 'pObject->endFrame = numFrames' (a3's home slot), x2.
// Levers j-a-narrow-stack-argument-is and h-statement-order-between-a-wide-reload-
// and-its-store-kills-the-nop cover the class: the fold needs a QImode/HImode RTL
// operand, and gcc 2.6.0 only narrows a subreg of a MEM whose own mode is narrow,
// which a word arg slot is not. Measured dead this round: 'u8 type' in the
// signature (assign_parms reads it in the prologue: 'lw s5,0x90(sp)', 288 insns /
// 1152 bytes / 97.60), '(u8)' casts on the loops and type stores (byte-identical
// to no cast), 'u16 frame' with the test on the parameter (correct lbu/lhu reads
// but 'sh' stores, R475), and the same three residuals are all that is left of the
// battle twin func_800A1CF4.
// TWO LEVERS CLOSED THIS ROUND - port them to that twin (battle/main/misc21):
// 1. SPLIT THE OBJECT PSEUDO. The release path's 'pObject = pJoint->pRotationObject'
//    re-read must be its OWN local (pStaleObject here). Sharing one variable puts
//    the create path's object in a1, because its only other use is as
//    LibGearFreeJointObject's second argument; two locals put it in a0 as retail
//    has it ('lw v0,-4(s0)' + 'move a0,v0'). 97.33 -> 98.25, 108 -> 24 diff lines.
// 2. NULL-TEST THE FIELD, NOT THE COPY: 'if (pJoint->pRotationObject != NULL) {
//    pObject = pJoint->pRotationObject; if (pObject->type == 0xFF) goto ...; } else
//    { pObject = LibGearAllocJointObject(pList); }'. The redundant read is CSEd
//    into retail's 'lw v0' and the assignment becomes the 'move a0,v0' in the
//    branch delay slot. 98.25 -> 98.74 (both arms, 24 -> 12 diff lines).
// Closed earlier and still in the body: the keyframe cursor is assigned FIRST and
// the block header read THROUGH it, with the block type read signed ('(s16)') into
// the LOOP COUNTER - that is what puts the cursor in s1 with x/y/z in s2/s3/s4 and
// gives 'lh s6,6(s1)'; the init block's field order; and 'if (numFrames == 0)
// numFrames = 1;' assigning the parameter in place, which is what retail's
// 'sw a3,0x10(sp)' home store shows (a separate 'frame' local is byte-identical).
// try_flags: cdk 89.28, -O3 does not compile. Below 99%, so no permuter run.
// R655: re-measured 98.74% / 1144 bytes / 286 insns (retail exact), 12 differing lines at the
// same SIX sites - lbu 0x8C x2, lbu 0x90 x2, lhu 0x10 x2 against our lw. NEW this round: the
// MECHANISM is measured. Retail's narrow read is a MEM operand at the store, so taking the
// values' address reaches the exact widths - "pObject->loops = *(u8*)&unk6;", type likewise,
// "pObject->endFrame = *(u16*)&numFrames;" gives retail's lbu 0x8C / lbu 0x90 / lhu 0x10 -
// but gcc 2.6.0 then gives every addressable parm its own home slot (0x132/0x136, frame 0x70,
// "lw v0,132(sp) / andi / sw v0,132(sp)" for the mask), 1136 bytes / 284 insns / 94.59%. So the
// residual is the PROMOTION of these three values (they are spilled pseudos whose home happens
// to be the arg slot), not the width spelling, and every spelling that narrows the load also
// re-lays the frame: do not re-spell, this is levers.md j-a-byte-store-of-a-spilled-parameter-
// reloads-wide and e-a-slot-written-word-and-read-halfword (unreachable from source).
// Probe (cc1_probe.sh, this unit's cc1): a 7-arg body of this shape promotes the stack parms
// into s-regs and reads them "lw", and a u8/aggregate parm type moves the load to the PROLOGUE,
// so no signature edit narrows a use either. Sibling battle/main/misc21 func_800A1CF4 is the
// same body with the same three residuals - nothing new measured there.
// objdiff 98.74%, re-measured round 664: 1144 bytes / 286 insns = retail's exact size and count, 12 differing
// lines at SIX sites and every one is a LOAD WIDTH: retail lbu 0x8C(sp) x2 (loops = unk6), lbu 0x90(sp) x2
// (type = type), lhu 0x10(sp) x2 (endFrame = numFrames); our body has lw at all six. Stores already match.
// NAMED CAUSES, both levers carry measurements taken ON THIS FUNCTION:
// - levers.md j-a-byte-store-of-a-spilled-parameter-reloads-wide: a byte store of a spilled s32 parm reloads the
//   arg home slot WIDE (lw + load-delay nop) where retail has one lbu; retail's reload carried a
//   (subreg:QI (reg:SI)) and narrowed it, and no cast/local/address-taken spelling puts that back.
// - levers.md e-a-slot-written-word-and-read-halfword: retail's 0x10 slot is written sw and read lhu, i.e. two
//   views of one slot; s32 local gives sw+lw, u16 local gives sh+lhu (retail's reads, wrong stores), u16 parm
//   gives 1164/291 - every variant 1144/286 or larger, none matches.
// Non-narrow residuals left: none (all six sites are the same width question). Below 99%, so no permuter run.
// Do not re-spell the loads; a later round must find the CONSTRUCT that makes a stack parm a QI MEM (nominal ==
// passed mode), not a type spelling.
// gcc 2.6.0 gives a byte parameter a pseudo it hoists into the entry block and
// spills; a 1-byte struct parameter stays in memory, so `type` is read in place.
typedef struct {
    u8 type;
} JointObjectTypeArg;

// objdiff 99.16%, round 664: 1144 bytes / 286 insns = retail's exact size and count, 8 differing lines.
// THE FIND: the 6th parameter is a 1-BYTE STRUCT (JointObjectTypeArg, the typedef this unit's matched
// LibGearSetupKeyframeObjects uses), NOT s32. gcc 2.6.0 gives a byte SCALAR parameter a pseudo it hoists and
// spills ('lw'), but a 1-byte struct parameter stays in memory, so retail's two 'lbu t0,0x90(sp)' come out
// exactly: 98.74 -> 99.16%, 12 -> 8 differing lines, no other change. Port the same edit to the battle twin
// battle/main/misc21 func_800A1CF4 (parked 98.74 on the same six sites).
// REMAINING 8 lines, two sites, both 'narrow read of a value that lives in memory wide':
// (a) lbu t0,0x8C(sp) x2 for 'pObject->loops = unk6' - the 5th parameter CANNOT be the same 1-byte struct,
//     because its own statement is a WORD read-modify-write of the arg slot ('lw t0,0x8C(sp)' / 'andi 0x1' /
//     'sw t0,0x8C(sp)'), i.e. it is an s32 MEM; the QI view at the store is the residual (levers.md
//     j-a-byte-store-of-a-spilled-parameter-reloads-wide). Untried: a QI local per arm ('u8 loops = unk6;').
// (b) lhu t0,0x10(sp) x2 for 'pObject->endFrame = numFrames' - 0x10 is a spill slot written 'sw' twice and
//     read 'lhu' (levers.md e-a-slot-written-word-and-read-halfword: s32 local -> sw+lw, u16 local -> sh+lhu,
//     u16 parm -> 1164/291). Untried: a u16 local per arm assigned from the spilled s32.
// 
// objdiff 99.16%, round 673 re-measured: 1144 bytes / 286 insns = retail's EXACT size and count, 8 differing lines at TWO sites, both a NARROW RELOAD of a word stack slot at a narrow store: lbu t0,0x8C(sp) x2 for 'pObject->loops = unk6' and lhu t0,0x10(sp) x2 for 'pObject->endFrame = numFrames' against our lw at all four.
// Both slots are SImode MEM in retail too: 0x8C is written by retail's own word read-modify-write ('lw t0,0x8C(sp)' / 'andi 0x1' / 'sw t0,0x8C(sp)') and 0x10 is written 'sw' twice, so the 1-byte-aggregate trick that closed the third site (typeArg, 98.74 -> 99.16) cannot apply to either - a QI param would make the mask a byte RMW and a HImode param gives 'sh' stores (1164/291).
// Round 673 measured dead: a 'u8 loops' local assigned from unk6 in each create arm (byte-identical to no local, 99.16 / 1144 / 286 - cse1 folds it back into the store's subreg), and a per-arm 'u16 frame = numFrames;' local used for endFrame (96.89 / 1140 / 285: the copy survives as 'move a1,t0', the load is still 'lw t0,0x10(sp)', and the store degrades to 'sh a1,18(a0)').
// NAMED CAUSE, unchanged and now measured on both sites: levers.md j-a-byte-store-of-a-spilled-parameter-reloads-wide (a narrow store of a spilled s32 parm reloads the slot WIDE; only nominal_mode == passed_mode - i.e. a 1-byte aggregate - keeps a MEM whose use reloads narrow) plus e-a-slot-written-word-and-read-halfword for 0x10. The 4-byte-aggregate variant of the trick would narrow by (subreg:QI (mem:SI)) at offset 0, which on big-endian is the MSB, i.e. not the value; not attempted (wrong code).
// No permuter run: this unit owns its .rodata ('[.., .rodata, ... main]' present in config/lib_gear.yaml) and levers.md records the permuter asserting on R_MIPS_PC16 there. Not at 100, so re-parked.
// R778: 99.16% / 1144 bytes / 286 insns = retail's EXACT size and count, 8 differing lines at TWO sites, all four a NARROW RELOAD of a word stack slot at a narrow store (levers.md j-a + e-a):
//   (a) lbu t0,0x8C(sp) x2 for 'pObject->loops = unk6' (6th param, word RMW at its own slot at entry);
//   (b) lhu t0,0x10(sp) x2 for 'pObject->endFrame = numFrames' (slot written 'sw' twice).
// Newly measured dead this round (on top of rounds 655/664/673/689): a union local 'union {s32 word; u16 half;} frame' whose .half is the endFrame source reads WIDE ('lw 64(sp)') and adds a slot, shifting every other stack slot by 8 (99.08 / 1144 / 286, 52 lines); '*(u16*)&numFrames' does emit the equivalent width but makes the parm addressable - frame 0x70, 1136 bytes / 284 insns, 96.14%. Two try_flags: 2.7.2 98.74, cdk 89.28. One 3-minute permuter run (1375 iterations, base 800) NONE.
// Both sites need (subreg:QI/HI (mem:SI)) at byte 0 of a slot whose own stream is SImode - unreachable from source (the front end only ever asks for the lowpart, which reads offset 3/2, and retail reads offset 0, i.e. the MSB end). Do not re-spell.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/lib_gear/nonmatchings/main/main", func_801DF0B4);
#else
s32 func_801DF0B4(Temp4* pList, ModelJoint* pSkeleton, KeyframeBlock* pBlock, s32 numFrames,
                  s32 absolute, s32 unk6, JointObjectTypeArg typeArg) {
    Temp3* pObject;
    Temp3* pStaleObject;
    u16 numRotFrames;
    u16 rotFrame;
    u16 numTransFrames;
    u16 transFrame;
    u16 count;
    u16 blockFlags;
    s32 skipFirst;
    s16* pKeyframe;
    ModelJoint* pJoint;
    int i;
    int x;
    int y;
    int z;

    pKeyframe = (s16*)pBlock;
    if (numFrames == 0) {
        numFrames = 1;
    }
    rotFrame = 0;
    transFrame = 0;

    unk6 &= 0x1;

    i = (s16)((KeyframeBlock*)pKeyframe)->type;
    skipFirst = i == 0;
    numRotFrames = ((KeyframeBlock*)pKeyframe)->numRotFrames;
    numTransFrames = ((KeyframeBlock*)pKeyframe)->numTransFrames;
    absolute &= 0x1;
    blockFlags = ((KeyframeBlock*)pKeyframe)->flags;
    pKeyframe += 12;

    if (skipFirst) {
        pKeyframe += (numRotFrames + 1) * 3;
    }

    count = pSkeleton->numChildren - 1;

    pJoint = pSkeleton;
    for (i = 0; i < count; i++) {
        pJoint++;

        if (!(blockFlags & 0x1) && rotFrame < numRotFrames) {
            x = *pKeyframe++;
            y = *pKeyframe++;
            z = *pKeyframe++;
            rotFrame++;

            if (pJoint->rotation.vx != x || pJoint->rotation.vy != y || pJoint->rotation.vz != z) {
                if (pJoint->pRotationObject != NULL) {
                    pObject = pJoint->pRotationObject;
                    if (pObject->type == 0xFF) {
                        goto skipRotation;
                    }
                } else {
                    pObject = LibGearAllocJointObject(pList);
                }

                if (pObject != NULL) {
                    pObject->inUse = 1;
                    pObject->loops = unk6;
                    pObject->opcode = absolute + 3;
                    pObject->type = typeArg.type;

                    pObject->startX = pJoint->rotation.vx;
                    pObject->startY = pJoint->rotation.vy;
                    pObject->startZ = pJoint->rotation.vz;

                    x = (x - pJoint->rotation.vx) & 0xFFF;
                    if (x >= 0x800) {
                        x -= 0x1000;
                    }
                    pObject->targetX = x;

                    y = (y - pJoint->rotation.vy) & 0xFFF;
                    if (y >= 0x800) {
                        y -= 0x1000;
                    }
                    pObject->targetY = y;

                    z = (z - pJoint->rotation.vz) & 0xFFF;
                    if (z >= 0x800) {
                        z -= 0x1000;
                    }
                    pObject->targetZ = z;

                    if (absolute) {
                        pObject->targetX += pJoint->rotation.vx;
                        pObject->targetY += pJoint->rotation.vy;
                        pObject->targetZ += pJoint->rotation.vz;
                    }

                    pObject->curFrame = 0;
                    pObject->endFrame = numFrames;
                    pJoint->pRotationObject = pObject;
                    goto skipRotation;
                }
            }
        }

        pStaleObject = pJoint->pRotationObject;
        if (pStaleObject != NULL && pStaleObject->type != 0xFF) {
            LibGearFreeJointObject(pList, pStaleObject);
            pJoint->pRotationObject = NULL;
        }

    skipRotation:

        if (!(blockFlags & 0x2) && transFrame < numTransFrames) {
            x = *pKeyframe++;
            y = *pKeyframe++;
            z = *pKeyframe++;
            transFrame++;

            if (pJoint->translation.x != x || pJoint->translation.y != y || pJoint->translation.z != z) {
                if (pJoint->pTranslationObject != NULL) {
                    pObject = pJoint->pTranslationObject;
                    if (pObject->type == 0xFF) {
                        goto skipTranslation;
                    }
                } else {
                    pObject = LibGearAllocJointObject(pList);
                }

                if (pObject != NULL) {
                    pObject->inUse = 1;
                    pObject->loops = unk6;
                    pObject->opcode = absolute + 3;
                    pObject->type = typeArg.type;

                    pObject->startX = pJoint->translation.x;
                    pObject->startY = pJoint->translation.y;
                    pObject->startZ = pJoint->translation.z;

                    if (absolute) {
                        pObject->targetX = x;
                        pObject->targetY = y;
                        pObject->targetZ = z;
                    } else {
                        pObject->targetX = x - pJoint->translation.x;
                        pObject->targetY = y - pJoint->translation.y;
                        pObject->targetZ = z - pJoint->translation.z;
                    }

                    pObject->curFrame = 0;
                    pObject->endFrame = numFrames;
                    pJoint->pTranslationObject = pObject;
                    goto skipTranslation;
                }
            }
        }

        pStaleObject = pJoint->pTranslationObject;
        if (pStaleObject != NULL && pStaleObject->type != 0xFF) {
            LibGearFreeJointObject(pList, pStaleObject);
            pJoint->pTranslationObject = NULL;
        }

    skipTranslation:;
    }

    return count;
}
#endif
















void LibGearReleaseJointObjects(Temp4* pList, ModelJoint* pSkeleton, s32 index, s32 flags) {
    if (index < pSkeleton->numChildren) {
        pSkeleton += index;

        if (pSkeleton->pRotationObject != NULL && (flags & LIBGEAR_JOINT_RELEASE_ROTATION)) {
            LibGearFreeJointObject(pList, pSkeleton->pRotationObject);
            pSkeleton->pRotationObject = 0;
        }

        if (pSkeleton->pTranslationObject != NULL && (flags & LIBGEAR_JOINT_RELEASE_TRANSLATION)) {
            LibGearFreeJointObject(pList, pSkeleton->pTranslationObject);
            pSkeleton->pTranslationObject = 0;
        }

        if (pSkeleton->pScaleObject != NULL && (flags & LIBGEAR_JOINT_RELEASE_SCALE)) {
            LibGearFreeJointObject(pList, pSkeleton->pScaleObject);
            pSkeleton->pScaleObject = 0;
        }
    }
}

void* LibGearInitializeJointObjectPool(Temp4* pUnk, int numObjects) {
    if (numObjects <= 0) {
        return NULL;
    }

    pUnk->numObjects = numObjects;
    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);
    pUnk->pObjects = HeapAlloc(numObjects * sizeof(Temp3), 0x0);
    if (pUnk->pObjects) {
        LibGearResetJointObjectPool(pUnk);
        return pUnk;
    }
    
    return NULL;
}

void LibGearFreeJointObjectPool(Temp4* pUnk) {
    pUnk->freeIndex = 0;
    if (pUnk->pObjects != NULL) {
        HeapFree(pUnk->pObjects);
    }
    pUnk->pObjects = NULL;
}

void LibGearResetJointObjectPool(Temp4* pUnk) {
    int i;
    Temp3* pCurObject;

    if (pUnk->pObjects == NULL) {
        return;
    }

    pCurObject = pUnk->pObjects;
    pUnk->freeIndex = 0;

    for (i = 0; i < pUnk->numObjects; i++) {
        pCurObject->inUse = 0;
        pCurObject++;
    }
}

Temp3* LibGearAllocJointObject(Temp4* pList) {
    Temp3* pObject;

    if (pList->freeIndex < pList->numObjects) {
        pObject = &pList->pObjects[pList->freeIndex];
        if (pObject->inUse == 0) {
            for (
                pList->freeIndex++;
                pList->freeIndex < pList->numObjects;
                pList->freeIndex++
            ) {
                if (pList->pObjects[pList->freeIndex].inUse == 0) {
                    break;
                }
            }
            return pObject;
        }
    }

    return NULL;
}

int LibGearFreeJointObject(Temp4* pList, Temp3* pObject) {
    int index;

    if (pObject == NULL) {
        return -1;
    }

    index = ((mem_addr)pObject - (mem_addr)pList->pObjects) / sizeof(Temp3);
    if (index < pList->freeIndex) {
        pList->freeIndex = index;
    }
    pObject->inUse = 0;
    return index;
}

// objdiff 74.39%, 720 bytes and 180 instructions: retail's exact size and count.
// Every instruction of the loop is present; what is left is a callee-saved
// permutation: retail keeps pSkeleton in $s0 (advanced as the joint cursor) and
// pBlock/$s1 (advanced to the keyframe cursor), ours gives pBlock $s0 and
// pSkeleton $s5, with frame/flag1 mirrored between $s6/$s8.
// Shapes that got here and that the next attempt should keep: `s32 type` (a u8
// parameter makes gcc copy it to a fresh 0x10(sp) slot and the frame grows to
// 0x50; s32 keeps retail's 0x48 frame and count at 0x10(sp)), no pJoint local
// (advance pSkeleton itself), a pOpcode local = (u8*)&pKeyframe[2] live across
// both calls (this is what takes a callee-saved register in retail), and
// JointObject::value.step.pScript/pCursor as two statements for retail's
// sw 0x4 / sw 0x8 order.
// Tried: u8 type (frame 0x50, 73.57), a separate pJoint cursor (74.31), 0xFFFF
// and 0xFF compared against rematerialised constants, declaration-order and
// (u16)/s16 cast variations on endFrame/numRotFrames.
// objdiff 74.39%, 720 bytes and 180 instructions: retail's exact size and count.
// Every instruction of the loop is present; what is left is a callee-saved
// permutation: retail keeps pSkeleton in $s0 (advanced as the joint cursor) and
// pBlock in $s1 (advanced to the keyframe cursor), ours gives pBlock $s0 and
// pSkeleton $s5, and flag1/0xFF/frame rotate (retail s6/s7/fp, ours 0xFF=s6,
// frame=s7, flag1=fp). Four live ranges agree: s2=i, s3=pVertexData, s4=pList,
// s1=pKeyframe.
// Shapes that got here and that the next attempt should keep: `s32 type` (a u8
// parameter makes gcc copy it to a fresh slot and the frame grows; s32 keeps
// retail's 0x48 frame and count at 0x10(sp)), no pJoint local (advance pSkeleton
// itself), a pOpcode local = (u8*)&pKeyframe[2] live across both calls (this is
// what takes the fifth callee-saved register in retail), and
// JointObject::value.step.pScript/pCursor as two statements for retail's
// sw 0x4 / sw 0x8 order.
// Tried: u8 type (frame 0x50, 73.57), a separate pJoint cursor (74.31), 0xFFFF
// and 0xFF compared against rematerialised constants, declaration-order and
// (u16)/s16 cast variations on endFrame/numRotFrames.
// Round 552 (redo) re-measured 74.39 and re-tried with the twin's numbers:
//   s32 flag1              -> 74.11% / 716 bytes / 179 insns: one instruction
//     SHORT, so flag1 has to stay u8 even though retail shows no `andi 0xff`
//     (retail instead spends two nops around the type-0xFF test that the u8
//     narrowing pays for; the sizes only balance with the andi in place).
//   u8 type                -> 73.65% / 724 / 181 (the frame grows, as the battle
//     twin recorded, even though retail really does `lbu 0x58(sp)`).
//   two-pseudo pObject (a pLoaded local copied in, which is the
//     `addu $v1,$v0,$zero` retail has in the beqz delay slot)
//                          -> 74.42% / 720 / 180, i.e. the copy is NOT the pivot.
// The battle twin func_800A2434 (identical asm, same 2.6.0+expand-div preset)
// stalls at 75.10%, so this is a two-binary dead end, not a missing lever.
// objdiff 91.86%, 724 bytes / 181 insns against retail's 720 / 180 (+4 bytes).
// The whole instruction sequence matches retail's apart from two allocator
// choices; every arm, both 6-byte walkers, the 0xFFFF merge and the prologue
// save set are retail's.
// What produced it (all measured, keep them):
// - `flags &= 0x1` ON THE PARAMETER instead of a `flag1` local. That single
//   change turned `move s6,a3` at entry plus `andi s6,s6,0x1` in place and the
//   whole {s6,s7,fp} rotation (flag1=s6, 0xFF=s7, endFrame=fp) into retail's
//   (87.24 -> 91.86). A separate flag1 local makes flag1 the LOWEST priority
//   of the three and puts it in $fp with a fresh andi.
// - the two-pseudo object pointer (pLoaded tested, pObject filled) reproduces
//   retail's `addu v1,v0,$zero` in the beqz delay slot (85.01 -> 87.24). The
//   NULL test must be INVERTED (`if (pLoaded != NULL) ... else alloc`), which
//   is worth 75 -> 85 on its own and matches the battle twin.
// - `pObject->opcode = pBytes[0];` BEFORE `pObject->type = type;` is what makes
//   the two loads adjacent (`lbu v0,0(s5)` / `lbu t0,0x58(sp)` then one nop),
//   which is retail's nop count in the fill block.
// Residual, in order of what it costs:
// a. `type`'s width. retail does `lbu t0,0x58(sp)` - a byte parameter read
//    straight from its incoming home with no copy. `s32 type` gives `lw
//    88(sp)`; `u8 type` makes gcc 2.6.0 copy it to a byte slot at 16(sp) (one
//    extra sb in the prologue, 728/182) and ALSO pushes `limit` from 16(sp) to
//    24(sp). This is the +4 bytes and the extra nop in the fill.
// b. the fill's store order: retail emits `lhu pKeyframe[0]` and then
//    curFrame/endFrame; ours emits the two `sh` first, which loses the nop it
//    fills in retail.
// c. pBlock and pSkeleton swap s0/s1 (retail copies a1 to s0 and a2 to s1, and
//    advances s1 itself: `addiu s1,s1,0x18`; ours `addiu s1,s0,0x18`), same
//    instruction count but it is the same swapped-tie this unit's func_801DDBF8
//    records.
// Tried on the way here (all worse): u8 flag1 (81.63), s32/u8 type x statement
// orders, `flag1 = flags & 1` before the early-return block (82.35), the
// non-inverted NULL test, a pJoint cursor local.
// The battle twin func_800A2434 is this function byte for byte (same 2.6.0
// preset) and parks at 85.01% with the older body - port these three changes
// there too.
// objdiff 92.88%, 720 bytes / 180 insns == retail's exact size and count (the
// previous park read 91.86% / 724 / 181). What produced it: `pVertex =
// pVertexBase + pKeyframe[0];` moved BEFORE `curFrame`/`endFrame` in BOTH fills,
// so the two `sh` stores fill the load delay of `lhu pKeyframe[0]` instead of a
// nop appearing after it, i.e. retail's `lhu v0,0(s1) / sh zero,0x10 / sh
// s8,0x12` sequence with no nop at all. Keep every other shape from the older
// notes above (flags &= 0x1 ON the parameter, inverted NULL test with the
// two-pseudo pLoaded/pObject, opcode store before type store).
// Residual, and why it is one allocator tie plus its fallout:
// a. pSkeleton lands in $s5 and pBlock in $s0; retail has pSkeleton in $s0,
//    advances it IN PLACE (`addiu s0,s0,0x74`) and keeps pBlock in $s1 where it
//    becomes the keyframe cursor (`addiu s1,s1,0x18`). gcc 2.6.0 never coalesces
//    `pKeyframe = pBlock->keyframes` with pBlock: pBlock is live across a block
//    (the type != 0 early return) so global-alloc, not local-alloc, owns it, and
//    it hands the copy a second register. That extra live value is what pushes
//    pSkeleton to $s5 and also answers (b).
// b. the preheader emits `addiu s1,s0,0x18` in the `bnez $s6` delay slot where
//    retail has `sll v0,v1,0x1` and puts the copy AFTER `lhu a1,0x4(s1)`. This
//    is (a) again: with the coalesce the copy could not be hoisted above the
//    flags load, because it would clobber pBlock.
// c. pObject fills through $a1 where retail uses $v1 (caller-saved tie, no size
//    cost).
// Measured this round, all with the current body as the base:
//  - reorder so `pKeyframe = pBlock->keyframes` is the last pBlock use (flags
//    load before it): 86.01% / 728 / 182, the schedule gets worse, no coalesce.
//  - `u8 type` parameter: 90.40% / 728 / 182 (gcc copies the parameter to a
//    fresh slot, `lbu 0x60(sp)` + `sb 0x10(sp)`, and the frame grows to 0x80).
//  - `pObject->type = *(u8*)&type;` alone (answers the byte-read question):
//    91.04% / 728 / 182. It DOES make retail's fill schedule exact (`lhu / sh /
//    sh` with no nop), but both fills then load through $v0 back to back and pay
//    two load-delay nops, so the body is +8 bytes; with it plus type/opcode
//    reordered the score reads 93.84-93.89% / 728 / 182, which is worse than
//    this park because it is two instructions over retail.
//  - type-store first and pVertex last, and opcode-first with pVertex first:
//    93.30% and 91.01%, both 728 / 182.
//  - declaration-order permutations of all twelve locals (pKeyframe first, i
//    first, pointers first, pLoaded before pObject, pVertex first): the emitted
//    code is identical every time.
//  - permuter, 3 minutes / 1182 iterations: base 997, best 997, nothing.
// objdiff 96.84%, 720 bytes / 180 insns == retail's exact size and count (park it replaces read 92.88). Three changes got there, all ported from the byte-identical battle twin func_800A2434 / levers.md: (1) the 5th parameter is a 1-BYTE STRUCT (JointObjectTypeArg), which is the only spelling that gives retail's 'lbu t0,0x58(sp)' at retail's own frame 0x48 - 's32 type' gives 'lw' and a plain 'u8 type' makes cc1 hoist a pseudo and grow the frame; (2) the 3rd parameter is the keyframe CURSOR ('u16* pFrame', header read through '(KeyframeBlock*)pFrame'), which produces retail's in-place 'addiu s1,s1,0x18' and frees pBlock's register so pSkeleton lands in s0 as retail has it; (3) the cursor must be u16*, not s16* - with s16* the test 'pFrame[0] != 0xFFFF' is always true, gcc deletes both else arms and the body reads 143 insns / 572 bytes. Residual is ONE class, both fills: the two opcode/type loads and the fill arm's register ($a1 here, retail $v1). Measured, all with the parked body as the base: both fills opcode-then-type 97.92% / 712 / 178 (every fill 4 insns, 8 bytes SHORT of retail, unlinkable); both type-then-opcode 96.81 / 720 / 180; 'u8 opcode = pBytes[n]; pObject->type = typeArg.type; pObject->opcode = opcode;' folds back to the 97.92 shape / 712 / 178; the parked body mixes the two orders (fill 1 opcode-then-type, fill 2 type-then-opcode) and is the only combination that keeps 720/180. Retail's two fills are IDENTICAL, 5 insns each ('lbu opcode; lbu type; nop; sb type; sb opcode'), while gcc 2.6.0 emits 4 (loads hoisted, type load first) or 8 (sequential, two nops) for every statement order tried, so an identical pair cannot total retail's 10 - the hoisted-plus-nop shape is the missing construct. battle/main/misc21 func_800A2434 is the same function byte for byte and is parked at 97.81 / 712 / 178 on the same residual, so this is one shared blocker.
// ROUND 661: re-measured live, still 96.84% / 720 / 180 (retail's exact size). The residual mechanism is now exact, read off the diff: retail's fill is gcc's own shape (the two loads sunk adjacent, then the two stores in reverse source order) PLUS one ASSEMBLER-INSERTED nop, i.e. retail emitted 'lbu v0,0(s5); lbu t0,88(sp); sb t0,3(v1); sb v0,2(v1)' and maspsx filled the type load's delay slot, while this body emits the SAME four instructions with the load PAIR in the other order ('lbu t0,88(sp); lbu v0,0(s5); sb t0; sb v0'), so each fill is 5 vs 4 and no nop appears. Retail's 10 = 5+5 needs store order type-then-opcode with the load pair opcode-then-type, and every source order that puts the opcode store last sinks its load below the type load (a local for it folds back). Nothing new measured this round; the twin battle/main/misc21 func_800A2434 is byte-identical and parked on the same residual.
// ROUND 645: re-measured, still 96.84% / 720 / 180 (best linkable). Fixed two stale numbers in the note above: 'both type-then-opcode' is 728 / 182 / 95.82 (NOT 720/180 - gcc emits both fills sequentially with two nops each), and the 'u8 opcode = pBytes[n]' local re-measures 712 / 178 / 97.92 (folds back, 8 bytes short). New evidence for the blocker: the two already-matched siblings in this repo that DO get retail's 5-insn fill (battle/main/misc21 BattleSetupSpriteKeyframeObjects and this unit's LibGearSetupKeyframeObjects) both have pBytes SPILLED to 0x18(sp), so their opcode load is anchored by 'lw t0,0x18(sp); nop; lbu v0,0(t0)' and the type/tag load then falls after it, giving retail's load order; retail's func_801DF7F4 keeps pBytes in $s5 (addiu s5,s1,4 in the beq delay slot, no reload), so the two free-standing loads come out type-first (4 insns) or sequential (6). The missing construct is therefore 'opcode load first with the opcode store last' on a body whose pBytes is in a register; every statement order and an opcode local were measured and none produces it. Both fills also differ in the object-pointer register ($a1 here, retail $v1), the same caller-saved tie as the rest of this unit.
// ROUND 693: re-measured live, still 96.84% / 720 / 180, and the fill's load-pair order is now PROVED to be sched2's choice rather than the statement order. Read cc1's own output instead of the objdiff diff (build/src/lib_gear/main/main.c.s, confirmed by re-running cc1 by hand on the .i): with this unit's real flags fill 1 is emitted as 'lbu $8,88($sp) [type]; lbu $2,0($21) [opcode]; sb $8,3($5); sb $2,2($5)', i.e. sched2 hoists both loads and puts the STACK load first. Re-compiling the same body with -fno-schedule-insns2 (sched1 still on) makes cc1 emit retail's exact 5-insn fill 'lbu $2,0($21); lbu $8,88($sp); #nop; sb $8,3($5); sb $2,2($5)' - so retail's order is the pre-sched2 order and NO source spelling can reach it, which is why every statement order the earlier notes list measured the same two shapes. Why retail's own sched2 did not move it: in both matched siblings that do get retail's fill (this unit's LibGearSetupKeyframeObjects, battle/main/misc21 BattleSetupSpriteKeyframeObjects) the type load OVERWRITES pBytes' register ('lw $8,24($sp); nop; lbu $2,0($8); lbu $8,136($sp)'), so the opcode load is pinned above it by a dependency; retail's func_801DF7F4 keeps pBytes in $s5 with no reload, so that dependency does not exist here. Do NOT chase this as a preset: -fno-schedule-insns2 drops 49 of this unit's 69 functions (already-matched ones fall to 59.09-86.51), so sched2 is load-bearing for the unit and retail clearly ran with it. Residual unchanged: the load pair in both fills, plus pObject's caller-saved tie ($a1 here, retail $v1 - retail's else arm needs $a1 as FreeJointObject's 2nd argument, so its fill arm's $v1 is a second pseudo; both arms here take $a1).
// ROUND 733: re-measured live, still 96.84% / 720 / 180 (best linkable, retail's exact size and count). Ran the two re-ranking knobs from the round-459 nosched lever that no earlier round had tried on this park, all on the parked body: (1) empty do { } while (0) barrier AFTER the inUse/loops sb pair in fill 1 - output BYTE-IDENTICAL, gcc 2.6.0 drops the block boundary here, so the barrier is not a knob in this unit's fill; (2) same barrier BETWEEN the opcode and type stores - BYTE-IDENTICAL again; (3) the unrelated-store knob, pObject->curFrame = 0 moved BETWEEN the opcode and type stores - WORSE, 96.53% / 724 / 181, the sh zero,16 hoists above the load pair and breaks the matched tail. So all three levers of the nosched-probe family are measured dead on this body and the round-693 conclusion stands: retail's 5-insn fill is the pre-sched2 order, our sched2 swaps the load pair (stack load first, no nop), and no source spelling reaches it. Residual unchanged: load-pair order in both fills plus pObject's caller-saved tie (a1 here, retail v1). Twin battle/main/misc21 func_800A2434 shares the blocker.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/lib_gear/nonmatchings/main/main", func_801DF7F4);
#else
s32 func_801DF7F4(Temp4* pList, ModelJoint* pSkeleton, u16* pFrame, s32 flags, JointObjectTypeArg typeArg) {
    KeyframeBlock* pKeyframes;
    u16 count;
    u16 limit;
    u16 numTransFrames;
    u16 endFrame;
    u16 blockFlags;
    u8* pVertexBase;
    u8* pBytes;
    JointObject* pObject;
    JointObject* pLoaded;
    u8* pVertex;
    s32 i;

    pKeyframes = (KeyframeBlock*)pFrame;
    if (pKeyframes->type != 0) {
        LibGearReleaseSkeletonObjects(pList, pSkeleton);
        LibGearApplyKeyframeFrame(pSkeleton, (s16*)pFrame);
        return 1;
    }

    flags &= 0x1;
    count = pKeyframes->numRotFrames;
    limit = pSkeleton->numChildren;
    numTransFrames = pKeyframes->numTransFrames;
    if (count + 1 < limit) {
        limit = count + 1;
    }
    endFrame = pKeyframes->endFrame;
    if (flags == 0) {
        endFrame--;
    }
    blockFlags = pKeyframes->flags;

    pFrame += sizeof(KeyframeBlock) / sizeof(*pFrame);
    pVertexBase = (u8*)pFrame + (count + 1) * 6;
    if (!(blockFlags & LIBGEAR_KEYFRAME_NO_ROTATION)) {
        pVertexBase += count * 6;
    }
    if (!(blockFlags & LIBGEAR_KEYFRAME_NO_TRANSLATION)) {
        pVertexBase += numTransFrames * 6;
    }

    for (i = 0; i < limit; i++) {
        pBytes = (u8*)pFrame + 4;
        if (pFrame[0] != LIBGEAR_JOINT_INDEX_NONE) {
            pLoaded = (JointObject*)pSkeleton->pRotationObject;
            if (pLoaded != NULL) {
                pObject = pLoaded;
                if (pObject->type == LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                    goto nextRotation;
                }
            } else {
                pObject = (JointObject*)LibGearAllocJointObject(pList);
            }
            if (pObject != NULL) {
                pObject->inUse = 1;
                pObject->loops = flags;
                pObject->opcode = pBytes[0];
                pObject->type = typeArg.type;
                pVertex = pVertexBase + pFrame[0];
                pObject->curFrame = 0;
                pObject->endFrame = endFrame;
                pObject->value.step.pScript = pVertex;
                pObject->value.step.pCursor = pVertex;
                pSkeleton->pRotationObject = (Temp3*)pObject;
            }
        } else {
            pObject = (JointObject*)pSkeleton->pRotationObject;
            if (pObject != NULL && i != 0 && pObject->type != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                LibGearFreeJointObject(pList, (Temp3*)pObject);
                pSkeleton->pRotationObject = NULL;
            }
        }
    nextRotation:
        pFrame++;
        if (pFrame[0] != LIBGEAR_JOINT_INDEX_NONE) {
            pLoaded = (JointObject*)pSkeleton->pTranslationObject;
            if (pLoaded != NULL) {
                pObject = pLoaded;
                if (pObject->type == LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                    goto nextTranslation;
                }
            } else {
                pObject = (JointObject*)LibGearAllocJointObject(pList);
            }
            if (pObject != NULL) {
                pObject->inUse = 1;
                pObject->loops = flags;
                pObject->type = typeArg.type;
                pObject->opcode = pBytes[1];
                pVertex = pVertexBase + pFrame[0];
                pObject->curFrame = 0;
                pObject->endFrame = endFrame;
                pObject->value.step.pScript = pVertex;
                pObject->value.step.pCursor = pVertex;
                pSkeleton->pTranslationObject = (Temp3*)pObject;
            }
        } else {
            pObject = (JointObject*)pSkeleton->pTranslationObject;
            if (pObject != NULL && i != 0 && pObject->type != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                LibGearFreeJointObject(pList, (Temp3*)pObject);
                pSkeleton->pTranslationObject = NULL;
            }
        }
    nextTranslation:
        pFrame += 2;
        pSkeleton++;
    }

    return 0;
}
#endif





s32 LibGearSetupKeyframeObjects(Temp4* pList, ModelJoint* pSkeleton, u16* pFrame, s32 flags, JointObjectTypeArg typeArg) {
    u8* pBytes;
    u16 numRotFrames;
    u16 numTransFrames;
    u16 count;
    u16 endFrame;
    KeyframeBlock* pKeyframes;
    u16 rotFrame;
    u16 transFrame;
    u16 blockFlags;
    u16* pData;
    u8* pVertexBase;
    u8* pVertex;
    JointObject* pObject;
    JointObject* pLoaded;
    s32 i;

    pKeyframes = (KeyframeBlock*)pFrame;
    if (pKeyframes->type != 0) {
        LibGearReleaseSkeletonObjects(pList, pSkeleton);
        LibGearApplyKeyframeFrame(pSkeleton, (s16*)pFrame);
        return 1;
    }

    flags &= 0x1;
    numRotFrames = pKeyframes->numRotFrames;
    rotFrame = 0;
    count = pSkeleton->numChildren;
    numTransFrames = pKeyframes->numTransFrames;
    transFrame = 0;
    if (numRotFrames + 1 < count) {
        count = numRotFrames + 1;
    }
    endFrame = pKeyframes->endFrame;
    if (flags == 0) {
        endFrame--;
    }
    blockFlags = pKeyframes->flags;

    pFrame += sizeof(KeyframeBlock) / sizeof(*pFrame);
    pData = pFrame + (numRotFrames + 1) * 3;
    pVertexBase = (u8*)pData;
    if (!(blockFlags & LIBGEAR_KEYFRAME_NO_ROTATION)) {
        pVertexBase += numRotFrames * 6;
    }
    if (!(blockFlags & LIBGEAR_KEYFRAME_NO_TRANSLATION)) {
        pVertexBase += numTransFrames * 6;
    }

    for (i = 0; i < count; i++) {
        pBytes = (u8*)pFrame + 4;
        if (pFrame[0] != LIBGEAR_JOINT_INDEX_NONE) {
            pLoaded = (JointObject*)pSkeleton->pRotationObject;
            if (pLoaded != NULL) {
                pObject = pLoaded;
                if (pObject->type == LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                    goto skipRotation;
                }
            } else {
                pObject = (JointObject*)LibGearAllocJointObject(pList);
            }

            if (!(blockFlags & LIBGEAR_KEYFRAME_NO_ROTATION) && i != 0 && rotFrame < numRotFrames) {
                pSkeleton->rotation.vx = *pData++;
                pSkeleton->rotation.vy = *pData++;
                pSkeleton->rotation.vz = *pData++;
                rotFrame++;
                pSkeleton->doTransform = 1;
                pSkeleton->doRotate = 1;
            }

            if (pObject != NULL) {
                pObject->inUse = 1;
                pObject->loops = flags;
                pObject->opcode = pBytes[0];
                pObject->type = typeArg.type;
                pVertex = pVertexBase + pFrame[0];
                pObject->curFrame = 0;
                pObject->endFrame = endFrame;
                pObject->value.step.pScript = pVertex;
                pObject->value.step.pCursor = pVertex;
                pSkeleton->pRotationObject = (Temp3*)pObject;
            }
        } else {
        skipRotation:
            if (!(blockFlags & LIBGEAR_KEYFRAME_NO_ROTATION) && i != 0 && rotFrame < numRotFrames) {
                pData += 3;
                rotFrame++;
            }
        }

        pFrame++;
        if (pFrame[0] != LIBGEAR_JOINT_INDEX_NONE) {
            pLoaded = (JointObject*)pSkeleton->pTranslationObject;
            if (pLoaded != NULL) {
                pObject = pLoaded;
                if (pObject->type == LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                    goto skipTranslation;
                }
            } else {
                pObject = (JointObject*)LibGearAllocJointObject(pList);
            }

            if (!(blockFlags & LIBGEAR_KEYFRAME_NO_TRANSLATION) && i != 0 && transFrame < numTransFrames) {
                pSkeleton->translation.x = *(s16*)pData++;
                pSkeleton->translation.y = *(s16*)pData++;
                pSkeleton->translation.z = *(s16*)pData++;
                transFrame++;
                pSkeleton->doTransform = 1;
            }

            if (pObject != NULL) {
                pObject->inUse = 1;
                pObject->loops = flags;
                pObject->opcode = pBytes[1];
                pObject->type = typeArg.type;
                pVertex = pVertexBase + pFrame[0];
                pObject->curFrame = 0;
                pObject->endFrame = endFrame;
                pObject->value.step.pScript = pVertex;
                pObject->value.step.pCursor = pVertex;
                pSkeleton->pTranslationObject = (Temp3*)pObject;
            }
        } else {
        skipTranslation:
            if (!(blockFlags & LIBGEAR_KEYFRAME_NO_TRANSLATION) && i != 0 && transFrame < numTransFrames) {
                pData += 3;
                transFrame++;
            }
        }

        pFrame += 2;
        pSkeleton++;
    }

    return 0;
}


void LibGearReleaseSkeletonObjects(Temp4* pList, ModelJoint* pSkeleton) {
    int i;
    u16 numChildren = pSkeleton->numChildren;

    for (i = 0; i < numChildren; i++) {
        if (pSkeleton->pRotationObject != 0 && pSkeleton->pRotationObject->type != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
            LibGearFreeJointObject(pList, pSkeleton->pRotationObject);
            pSkeleton->pRotationObject = 0;
        }

        if (pSkeleton->pTranslationObject != 0 && pSkeleton->pTranslationObject->type != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
            LibGearFreeJointObject(pList, pSkeleton->pTranslationObject);
            pSkeleton->pTranslationObject = 0;
        }

        if (pSkeleton->pScaleObject != 0 && pSkeleton->pScaleObject->type != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
            LibGearFreeJointObject(pList, pSkeleton->pScaleObject);
            pSkeleton->pScaleObject = 0;
        }

        pSkeleton++;
    }
}

void LibGearReleaseSkeletonObjectsByType(Temp4* pList, ModelJoint* pSkeleton, u8 type) {
    int i;
    u16 numChildren = pSkeleton->numChildren;

    for (i = 0; i < numChildren; i++) {
        if (pSkeleton->pRotationObject != 0 && pSkeleton->pRotationObject->type == type) {
            LibGearFreeJointObject(pList, pSkeleton->pRotationObject);
            pSkeleton->pRotationObject = 0;
        }

        if (pSkeleton->pTranslationObject != 0 && pSkeleton->pTranslationObject->type == type) {
            LibGearFreeJointObject(pList, pSkeleton->pTranslationObject);
            pSkeleton->pTranslationObject = 0;
        }

        if (pSkeleton->pScaleObject != 0 && pSkeleton->pScaleObject->type == type) {
            LibGearFreeJointObject(pList, pSkeleton->pScaleObject);
            pSkeleton->pScaleObject = 0;
        }

        pSkeleton++;
    }
}

void* LibGearInitializeVertexBuffer(VertexBuffer* pVertexBuffer, u32 capacity) {
    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);
    pVertexBuffer->capacity = capacity;
    pVertexBuffer->curIndex = 0;
    pVertexBuffer->pVertices = HeapAlloc((capacity + 1) * sizeof(Vertex), 0x0);
    
    if (pVertexBuffer->pVertices) {
        LibGearInitializeVertices(pVertexBuffer);
        return pVertexBuffer;
    }
    
    return NULL;
}

void LibGearFreeVertexBuffer(VertexBuffer* pVertexBuffer) {
    pVertexBuffer->capacity = 0;
    pVertexBuffer->curIndex = 0;
    if (pVertexBuffer->pVertices != NULL) {
        HeapFree(pVertexBuffer->pVertices);
    }
    pVertexBuffer->pVertices = NULL;
}

void LibGearInitializeVertices(VertexBuffer* pVertexBuffer) {
    int i;
    int j;
    Vertex* pVertex;

    pVertex = pVertexBuffer->pVertices;
    for (i = 0; i < pVertexBuffer->capacity + 1; i++) {
        pVertex->age = LIBGEAR_VERTEX_AGE_FREE;
        pVertex->lifetime = 0;
        
        for (j = 0; j < 2; j++) {
            SetPolyFT4(&pVertex->polys[j]);
            SetSemiTrans(&pVertex->polys[j], 1);
            
            pVertex->polys[j].clut = GetClut(0, 0x1CD);
            pVertex->polys[j].tpage = GetTPage(0, 1, 0x340, 0x100);

            setUV4(
                &pVertex->polys[j],
                0x0, 0xBD,
                0x0, 0xBD,
                0xF, 0xBD,
                0xF, 0xBD
            );
        }

        pVertex++;
    }
}

void* LibGearAllocVertex(VertexBuffer* pVertexBuffer, short isSemiTrans) {
    Vertex* pVertex;
    
    if (pVertexBuffer->curIndex < pVertexBuffer->capacity) {
        pVertex = &pVertexBuffer->pVertices[pVertexBuffer->curIndex];
        if (pVertex->age == LIBGEAR_VERTEX_AGE_FREE) {
            for (
                pVertexBuffer->curIndex++; 
                pVertexBuffer->curIndex < pVertexBuffer->capacity; 
                pVertexBuffer->curIndex++
            ) {
                if (pVertexBuffer->pVertices[pVertexBuffer->curIndex].age == LIBGEAR_VERTEX_AGE_FREE) {
                    break;
                }
            }
            
            SetSemiTrans(&pVertex->polys[0], isSemiTrans);
            SetSemiTrans(&pVertex->polys[1], isSemiTrans);
            return pVertex;
        }
    }
    
    return &pVertexBuffer->pVertices[pVertexBuffer->capacity];
}

int LibGearFreeVertex(VertexBuffer* pVertexBuffer, Vertex* pObject) {
    int index;

    index = ((mem_addr)pObject - (mem_addr)pVertexBuffer->pVertices) / sizeof(Vertex);
    if (pVertexBuffer->curIndex >= index) {
        pVertexBuffer->curIndex = index;
    }
    
    pObject->age = LIBGEAR_VERTEX_AGE_FREE;
    return index;
}

void LibGearRenderVertices(VertexBuffer* pVertexBuffer, MATRIX* pMatrix, s32 arg2, s32* pOT, s32 renderCtx) {
    long otz;
    int i;
    Vertex* pVertex;

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    
    pVertex = pVertexBuffer->pVertices;
    for (i = 0; i < pVertexBuffer->capacity; i++, pVertex++) {
        if (pVertex->age == LIBGEAR_VERTEX_AGE_FREE) {
            continue;
        }
        
        if (pVertex->age >= pVertex->lifetime) {
            LibGearFreeVertex(pVertexBuffer, pVertex);
            continue;
        }

        // Does not match w/ setRGB0 macro
        pVertex->polys[renderCtx].r0 = pVertex->red >> 6;
        pVertex->polys[renderCtx].g0 = pVertex->green >> 6;
        pVertex->polys[renderCtx].b0 = pVertex->blue >> 6;
        
        if (pVertex->is3D == 0) {
            setXY4(
                &pVertex->polys[renderCtx],
                pVertex->x0, pVertex->y0,
                pVertex->x1, pVertex->y1,
                pVertex->x2, pVertex->y2,
                pVertex->x3, pVertex->y3
            );
            addPrim(pOT, &pVertex->polys[renderCtx]);
        } else {
            // RotTransPers3
            gte_ldv3(
                (SVECTOR*) &pVertex->x0,
                (SVECTOR*) &pVertex->x1,
                (SVECTOR*) &pVertex->x2
            );
            gte_rtpt();
            gte_stsxy3(
                (long*) &pVertex->polys[renderCtx].x0,
                (long*) &pVertex->polys[renderCtx].x1,
                (long*) &pVertex->polys[renderCtx].x2
            );
            gte_stszotz(&otz);
            otz >>= g_GfxOTDepthShift;

            // RotTransPers
            gte_ldv0((SVECTOR*) &pVertex->x3);
            gte_rtps();
            gte_stsxy((long*) &pVertex->polys[renderCtx].x3);

            addPrim(&pOT[otz], &pVertex->polys[renderCtx]);
        }
        
        pVertex->age += arg2;
        pVertex->red -= pVertex->redDelta * arg2;
        pVertex->green -= pVertex->greenDelta * arg2;
        pVertex->blue -= pVertex->blueDelta * arg2;
    }
}

s32 LibGearInitializeColorEntry(UnkInner1* pEntry, u32 arg1, u16 arg2, u8 arg3, s16 numFrames, u16 divisor, u8 arg6, u8 arg7, u8 arg8, u8 arg9, u8 arg10, u8 arg11, u16 arg12, u16 arg13, u16 arg14, u16 arg15, u16 arg16, u16 arg17, u16 arg18) {
    s16 div;

    if (pEntry != NULL) {
        pEntry->isSemiTrans = arg18;
        pEntry->age = -1;
        pEntry->jointIndex = arg2;
        pEntry->is3D = arg3;
        pEntry->pVertexBuffer = arg1;
        pEntry->sourceA.vx = arg12;
        pEntry->sourceA.vy = arg13;
        pEntry->sourceA.vz = arg14;
        pEntry->sourceB.vx = arg15;
        pEntry->sourceB.vy = arg16;
        pEntry->sourceB.vz = arg17;
        pEntry->slot = 0;
        if (numFrames < LIBGEAR_COLOR_ENTRY_FRAME_MAX) {
            pEntry->numFrames = numFrames;
        } else {
            pEntry->numFrames = LIBGEAR_COLOR_ENTRY_FRAME_MAX;
        }

        pEntry->red = arg6 << 6;
        pEntry->green = arg7 << 6;
        pEntry->blue = arg8 << 6;
        div = (s16)divisor;
        pEntry->redDelta = (pEntry->red - (arg9 << 6)) / div;
        pEntry->greenDelta = (pEntry->green - (arg10 << 6)) / div;
        pEntry->blueDelta = (pEntry->blue - (arg11 << 6)) / div;

        pEntry->divisor = divisor;
        pEntry->pVertex = 0;

        return 0;
    }
}

void LibGearClearColorEntry(short* pValue, s32 arg1) {
    *pValue = LIBGEAR_COLOR_ENTRY_JOINT_NONE;
}

s16 LibGearInterpolateSine(s16 angle, s16 divisor, s16 offset) {
    return offset + (rsin(angle) + 0x1000) / divisor;
}

s16 LibGearInterpolateRise(s16 a, s16 b, s16 c) {
    s16 result = c + a / b;

    if (result > LIBGEAR_INTERPOLATE_FRAME_MAX) {
        return -1;
    } else {
        return result;
    }
}

s16 LibGearInterpolateFall(s16 a, s16 b, s16 c) {
    return c - a / b;
}

s16 LibGearInterpolateFallClamped(s16 a, s16 b, s16 c) {
    s16 result = LIBGEAR_INTERPOLATE_FRAME_MAX - a / b;

    if (result < c) {
        result = c;
    }

    return result;
}

// objdiff 87.43%, 2120 bytes / 530 insns against retail's 2136 (0x858) / 534. Every
// block below is decoded from the .s and reproduced; the whole residual is register
// pressure plus the frame, and the frame is now pinned to ONE cause.
// THE FRAME, measured (round 493): retail is 0x108 (vars 0xD0), this body 0xF8
// (vars 0xC0), and the 16 bytes are EXACTLY the WIDTH and HEIGHT word spills. Both
// sides spill the same low area at the same offsets - 0x10 RECT, 0x18 pSource,
// 0x20 mode (sh), 0x28 flags, 0x30 pRows, 0x38..0x70 the eight u16 area args, then
// retail's pInterpolate at 0x88; this body has pInterpolate at 0x78 because retail
// puts `sw 0x78(sp)` = width and `sw 0x80(sp)` = height in front of it (0x84 unused).
// So no dummy local can close it: everything below 0x78 already matches offset for
// offset, and adding 16 bytes of dead locals at the top only pushes the spills.
// WHY RETAIL SPILLS THEM AND WE DO NOT (the actual blocker): the wide width/height
// have exactly ONE wide use each - the `== 0` default tests, which retail does with
// `lw 0x78(sp)` + `sll 16` + `bnez` (a NARROW test of the word) - and every other use
// is narrow, so gcc 2.6 has a free choice: retail kept the NARROW values in $s3/$s2
// and left the words in memory, this body keeps the WIDE values in $s2/$s3 and
// re-forms the narrow with `sll 16`/`sra 16` at every use. That is the entire 534 vs
// 530 delta and most of the 394 differing rows: retail's `mult s3,s2` and its three
// HeapAlloc size multiplications have no sll/sra pair, ours all do.
// Also allocation-only, not structure: retail reads the mask narrow in its prologue
// (`sw a3,0x28(sp)` + `lhu s5,0x28(sp)`) and stores `pTexture->mode` with
// `lbu 0x20(sp)`, where this body does `lw 0x28(sp)` + `move s5,t6` and
// `lhu 0x20(sp)`+`sb` (2 instructions); retail keeps the flat fill colour in $a0
// while this body keeps it in $s1 ($s1 holds the DITHER colour in retail too, so the
// flat colour there is a block-local that dies with the loop); in both copy loops
// retail re-loads pRows from 0x30(sp) inside the row prologue (`lw t6,0x30(sp)` then
// `addu t0,v0,t6` last) where this body hoists it into $t3 and adds it early.
// Measured this round, all worse or byte-identical: `if ((u16)width == 0)` for the
// two default tests (87.23, 2120); a block-local `u16 flat` inside each flat-fill
// case instead of the function-scope `colour` (BYTE-IDENTICAL - the colour stays in
// $s1, so it is not the live range that puts it there); gcc 2.7.2 (84.42) and
// 2.7.2-cdk (80.00) via try_flags.sh. Not tried, and the next thing worth a lane:
// explicit narrow locals (`s16 w = width; h = height;` refreshed after
// `width = half * 2`) so the VALUES IN $s2/$s3 are narrow the way retail's are and
// the wide ones are left live only to the two tests, which is the shape that makes
// gcc spill them (lever j-a-spilled-scalar-slot-width-names-its-type, inverse).
// WHAT THE CODE DOES (for the next round): fills a Temp8's three buffers from the
// flags mask - 0x100 allocates pResultPixels, 0x200 pStartPixels, 0x400 pPixels, each
// (memoWidth * memoHeight * 2) bytes - then per 4-bit op nibble either uploads the
// buffer with StoreImage at the triple's (x,y) or fills it (flat 15-bit colour, or
// a 3-colour stripe picked by `(y + row) % 3`), or copies rows out of pRows.
// Mode 0/1 rounds the width up to even ((width + 1) / 2 * 2); mode 4/5 uses it raw
// and also handles the second buffer.
// SOLVED, DO NOT RE-DERIVE:
// - the mode dispatch: a `switch (mode)` with `case 0: case 1:` and
//   `case 4: case 5:` grouped plus `default: return pTexture;` and a trailing
//   `return pTexture;` reproduces retail's `bltz / slti 2 / slti 6 / slti 4` tree
//   AND its two separate routes to the epilogue (an empty case group for 2/3 does
//   not).
// - the mask adjustments are `if ((mode & 1) == 0) mask &= 0xFD0F;` but
//   `if (mode & 4) mask &= 0xFEFF;` - the second one's polarity is retail's
//   (the AND is in the fall-through).
// - the flat colour is `(((b & 0x3F) << 10) + ((g & 0x1F) << 5)) | (r & 0x1F)`:
//   `+` for the first two fields then `|` (all `|` gives or/or, all `+` differs).
// - `half` must be an int: `half = ((s16)width + 1) / 2;` gives retail's real
//   signed /2 (srl 31 / addu / sra 1); an `s16 half` gives sll 15 / sra 16.
// - the copy loop index needs the cast: `pPixels[row * (s16)width + col]` keeps the
//   `sra / mult / mflo` inside the inner loop as retail has it, while
//   `row * width + col` makes gcc hoist the product into the row preheader.
// - pRows is read as `pRows[3 * ((s16)y0 + row) + (s16)x0 + col]` (the casts are
//   hoisted to one sra each, retail's t4/t2), and the pattern fill is
//   `switch (((s16)y + row) % 3)` with the modulo hoisted once per row (retail's
//   `lui/ori 0x55555556` magic-multiply).
// - each buffer's three parameters serve as its region (x, y), its StoreImage rect
//   origin AND its 15-bit fill colour (r = x, g = y, b = the third) - that is what
//   retail does, not a transcription slip.
// - the prototype is 19 parameters (the caller pushes 15 words at 0x10..0x48) and
//   width/height are the two 32-bit stack args at words 9/10: retail reads them with
//   `lw`, so they are NOT u16 parameters.
// Tried and worse: `s16` loop counters (sign-extends every iteration), an
// `int count` local for the fill loops (the permuter's 4-minute run, base 6619 ->
// 6159, found ONLY that the product belongs inline in the loop condition, which is
// in the body below).
// objdiff 87.62%, 2120 bytes / 530 insns against retail's 2136 (0x858) / 534. Round 525
// (redo lane) re-derived the body from scratch as the wide/narrow split the round-493 note asked
// for and MEASURED the shape: 'u16 w = width; u16 h = height;' declarations (narrow working
// copies of the two u32 stack args) with every narrow use going through w/h is the ONLY body that
// ever reproduced retail's narrow-value structure - it lands on retail's EXACT 534 insns / 2136
// bytes with w in $s3 and h in $s2 as retail has them. Instruction-diff count (registers
// normalised) 129 differing of 534, against 160 for the previous park. WHAT IS STILL MISSING and
// why: retail keeps the WIDE width/height live to the two '== 0' default tests, which is what
// spills them (sw/lw 0x78, 0x80) and gives retail its 0x108 frame and its 'lw t6,0x78 / sll 16 /
// bnez' 16-bit test; our body narrows them at entry and tests the narrow copy ('andi s3,0xffff /
// bne'), so it has no 0x78/0x80 home, a 0xF8 frame and 4 insns less. Measured dead this round:
// 'if (width == 0) w = 0x100;' (the wide tested, the narrow set - the realistic spelling of that
// shape) 546 / 2184; 'u32 w/h then w = width; h = height;' after the tests 535 / 2140 (width
// lands in $s5); 'half = ((s16)width + 1) / 2;' with the narrow copies kept 536 / 2144; inlining
// the flat 15-bit colour at the store instead of the shared 'colour' local (retail builds it in
// $a0 while $s1 holds the pattern-fill colour) 528 / 2112 - it costs the 'i' loop bound's
// product. KEPT IMPROVEMENT: 'pixel += (s16)w;' / 'pixelB += (s16)w;' (retail's row advance is
// the SAME (s16)w expression as the inner loop bound, so gcc CSEs the sign-extended value and
// stores it in the 'bnez' delay slot: 'addu a1,a1,t0' where 'pixel += w' gave 'andi 0xffff /
// addu'), 87.43 -> 87.62 and it is what flips w/h onto retail's $s3/$s2. Remaining after that:
// the two pattern-fill loop prologues interleave their (s16)y/(s16)w sign-extends one slot
// differently, and the flat-fill colour sits in $s1 where retail has $a0. All earlier
// findings (mode dispatch, mask polarities, colour construction, half as int, the (s16) casts in
// the copy loops) are still solved and are in the body below.
// Round 535 (park lane): re-measured the parked body unchanged at 87.62% / 2120 bytes / 530 insns
// against retail's 2136 (0x858) / 534 - the note below is current.
// Measured this round on this body, both worse: 'if ((u16)width == 0) { w = 0x100; }' /
// 'if ((u16)height == 0)' is BYTE-IDENTICAL to the parked 'if (w == 0)' (87.62 / 2120 / 530, same
// 348 differing lines) because gcc CSEs the narrow test onto the w/h register copies.
// 'if (width == 0) { w = 0x100; }' / 'if (height == 0)' DOES buy retail's width/height spill
// (frame 0x108 = retail's, 'sw 0x78/0x80' homes, the 'lw 0x78 / sll 16 / bnez' narrow test) but
// at 542 insns / 2168 bytes / 86.83%, 292 differing lines - gcc promotes w/h to the wide word
// ('lw t6,0x78 / move s3,t6'), so the narrow copies are lost and +8 instructions appear. That
// pair is the shape to attack next: the spill and the narrow copy are reachable separately, never
// together, from the two tests.
// Round 634 (park lane): un-parked, whole first diff read, re-measured 87.62% / 2120 bytes / 530 insns (retail 2136 / 534). Five shapes scored this round, none a new best.
// 1. no width/height locals at all (u16 w = argWidth; u16 h = argHeight;) with 'if ((u16)argWidth == 0) { w = 0x100; }' - BYTE-IDENTICAL to the parked body (87.62 / 2120 / 530, same 348 differing lines): gcc folds the narrow test onto the register copy again.
// 2. narrow test on the wide local with the narrow copies AFTER the tests - 87.34% / 2124 / 531.
// 3. wide test with the narrow copies after - 87.54% / 2124 / 531.
// 4. NEW, worth a lane: 'if ((u16)width == 0) { w = 0x100; } else { w = width; }' (same for h, narrow copies not initialised at the top) is the ONLY spelling measured in ANY round that lands on retail's EXACT 534 instructions / 2136 bytes - at 87.53%, 351 differing lines. It does NOT create the 0x78/0x80 word homes (frame still 0xF8 = 248, not retail's 0x108), so the round-493 claim that the 16-byte frame gap IS exactly the two width/height word spills is WRONG: there gcc reloads the wide values straight from the incoming arg slots (lw 300 / 304(sp) with retail's own sll 16 / bnez narrow test) instead of giving the locals a home. Size is reachable without the frame, so the two residuals are independent; that body is 0 instructions from retail and is the one to give a permuter or a lane.
// LEVER CHECKED (lever.py): j-a-word-spilled-narrow-used-local-is-the-frame-and-the-narrow-value-choice and e-a-narrow-copy-of-a-wide-parameter-needs-its-initialiser-at-the-top. The second lever's rule - a narrow copy live across the first call gets a stack home - is already satisfied by the parked body (retail's lhu of w and h IS in the prologue, before the HeapChangeCurrentUser call), so retail's homes come from the WIDE value being live across that call, and no spelling tested makes gcc keep the wide word in memory AND the narrow copy in s3/s2.
// Round 669 (park lane): ported the battle/main/misc22 func_800A3640 sibling body (identical retail .s,
// instruction for instruction - diff of the two .s files is empty bar the glabel/.size): its 90.22% does
// NOT transfer, because the modeSel-first / narrow-direct ('u16 w = argWidth') declarations measure
// BYTE-IDENTICAL here to the round-634 body (87.62 / 2120 / 530). One real find this round, kept below:
// the copy loops' source row must be its own typed pointer local ('s16* pSrcRow = pRows + 3 * ((s16)y0 + row);'
// then 'pSrcRow[(s16)x0 + col]'), which reproduces retail's per-row 'lw t6,0x30(sp)' + 'addu t0,v0,t6' base and
// takes the body to retail's EXACT 534 insns / 2136 bytes (86.40%, 310 differing lines, down from 348).
// The percentage fell while the structure got closer: objdiff's fuzzy number is not monotone, judge by size+diff.
// Re-measured on the NEW loops (all three lose the new best):
// - 'u16 mask = flags;' initialised at the top - 86.74 / 2140 / 535 / 353 lines. No 'lhu': gcc keeps the word
//   and emits 'lw 0x28(sp)' + 'move s5', so the round-618 modeSel trick does not transfer to mask.
// - wide locals + 'if ((s16)width == 0) { w = 0x100; }' - 85.97 / 2192 / 548 / 294 lines: frame 0x108 = retail's
//   and the 0x78/0x80 word homes appear, but the narrow copies widen to 'lw 0x78 / move s3', +14 insns.
// - wide locals + plain word test - 85.61 / 2184 / 546 / 296. Same trade, so frame-vs-narrow-copy remains
//   mutually exclusive exactly as rounds 634/665 found; nothing new is reachable by sourcing the clamps.
// Still open, named: (i) the flat-fill 'colour' lives in s1 where retail has a0 (both fill arms);
// (ii) the case-2/5 arms materialise '(s16)w' twice (preheader t1 + in-loop t0) where retail hoists once;
// (iii) the prologue's 8 'lhu arg / sh home' pairs each carry a 'nop' mine that retail fills.
// Round 680 (park lane, un-parked, whole first diff read, re-measured): 86.40% / 2136 bytes / 534 insns
// against retail's 2136 (0x858) / 534, 310 differing instruction lines. THIS is the best body this unit
// has: the previously recorded 87.62% body is 2120 bytes / 530 insns (four instructions SHORT, so it can
// never link) with 348 differing lines, and the round-634 'else { w = width; }' body (exact 534 / 2136)
// had 351. So keep measuring by (size, differing lines), not by objdiff's fuzzy number.
// Three shapes scored this round, none a new best:
// 1. wide locals + separate narrow copies ('u32 width = argWidth; u32 height = argHeight; u16 w = width;
//    u16 h = height;' with the two '== 0' clamps testing width/height) IS the shape rounds 634/669 said
//    was unreachable - and it still is: gcc does not home the wide word, it WIDENS the narrow copies
//    instead ('lw t6,0x78(sp)' + 'move s3,t6'), 85.61% / 2184 / 546, though only 296 differing lines
//    (the lowest count measured) - the extra 12 instructions are the widening.
// 2. 'u16 mask = flags;' at the top (retail narrows flags in the prologue, 'sw a3,40(sp)' then
//    'lhu s5,40(sp)'): 86.74% but 535 / 2140 / 353 lines - re-confirms round 634's number on this body.
// 3. the parked body itself, un-parked and re-measured: 86.40 / 2136 / 534 / 310 lines, so the note is
//    live, not stale.
// WHAT IS LEFT, and why it is not source-reachable: the residual is now ~all caller-saved rotation in the
// two copy loops (retail t1 = w<<16, t2 = (s16)x0, t4 = (s16)y0, t5 = (s16)w, t0 = pRows+6*(y0+row);
// this body t0 = w<<16, t2 = (s16)x0, t5 = (s16)y0, t4 = (s16)w, t1 = pRows+6*(y0+row)) plus the two
// invariant hoists coming out in the other order ('sll t3,s3,16' before 'lhu 64(sp)' in retail). Both
// loops are the SAME 25-instruction multiset as retail; only the hand-out differs, and the hand-out is
// what drags 'mflo' and the two address chains with it. Frame gap 0xF8 vs retail 0x108 is the two wide
// width/height homes (0x78/0x80), which shape 1 above shows gcc will only produce by widening the
// narrow copies - the spill and the narrow copy stay mutually exclusive. No lever.py entry covers a
// multiset-identical caller-saved rotation; a permuter run was already spent (round 508 note) and found
// nothing but a semantics change. New lead worth a lane: shape 1's 296 differing lines is the lowest
// measured, so if the widening can be blocked (an explicit '(u16)' on the narrow copy read from the
// wide local) the 534-instruction body might come in under 310.
// Round 698 (park lane): re-measured the body unchanged at 86.40% / 2136 bytes / 534 insns (retail's exact
// size), 310 differing lines - the note is live, and the lead at the end of it is now CLOSED:
// 'u32 width = argWidth; u32 height = argHeight; u16 w = width; u16 h = height;' with the clamps written
// 'if ((u16)width == 0)' is BYTE-IDENTICAL to the parked body (86.40 / 2136 / 534 / 310), because gcc
// proves (u16)width == w and folds the wide local, its 0x78/0x80 home and the word test away together, so
// the explicit cast cannot block the widening. Round 634's exact-size shape 4 ('if ((u16)width == 0) {
// w = 0x100; } else { w = width; }', narrow copies not initialised at the top) also does NOT transfer to
// the pSrcRow loops round 669 added: 84.29 / 2168 / 542 / 473 lines. So the residual stays the two copy
// loops' caller-saved rotation - in the case-2 arms it is a 3-way (retail magic 0x5556 $t1 / (s16)w $t0 /
// (s16)y $t2, this body $t2 / $t1 / $t3) and retail keeps 'w<<16' live in $t3 across the pattern-fill loop
// where this body re-forms 'sll v0,s3,16' in-loop - i.e. the 2.6.0 allocno order of
// a-whole-caller-saved-rotation-in-a-counting-loop, not a spelling. 86% is below the permuter's 99% gate.
// Round 718 (park lane): re-measured live at 86.40% / 2136 bytes / 534 insns = retail's EXACT size, 310
// differing instructions - the round-680 body, note still current. Three shapes scored, none a new best:
// 1. the unit's own offset-first addu lever (func_801E1258's 'dstX*2 + (u32)base') applied to the copy
//    loops' row source, 'pSrcRow = (s16*)(3 * ((s16)y0 + row) * 2 + (u32)pRows);' DOES print retail's
//    offset-first 'addu v0,t6' (dest register only differs), but it is 86.44 / 2136 / 534 with the SAME
//    310 differing lines: the 'lw t6,48(sp)' hoist above the 'sll' and the inner-entry 'blez' sinking
//    below the row base in that block are unchanged, so the percentage move is fuzzy noise. Reverted.
// 2. hoisting the pattern-fill bound into one shared 's16 cols' ('cols = w;' per arm, used by both the
//    inner 'col < cols' and 'pixel += cols') does NOT unify retail's single hoisted (s16)w with the
//    in-loop test: 85.59 / 2144 / 536 / 356 lines - two instructions MORE, not four fewer. Reverted.
// 3. preset screen: gcc-2.7.2 is 81.95 for this function AND breaks already-matched neighbours in the
//    unit (LibGearComputeJointMatrices 99.81, LibGearRenderModel 97.62, LibGearAllocJointObject 70.74),
//    so the unit's 2.6.0 XenoLibraryDiv preset is right and a switch is not available.
// Round 739 (park lane): un-parked, whole first diff read, re-measured LIVE at 86.40% / 2136 bytes /
// 534 insns = retail's EXACT size (retail 0x858 / 534), 310 differing instruction lines. The round-680
// body below is still the best; every lever note above stands (the residual is the caller-saved hand-out
// of the two copy loops and the two pattern-fill loops, a multiset-identical rotation).
// NEW observation this round, from the copy loop's outer head, worth recording because it names a
// residual the notes above describe only as 'rotation': retail's COL-LOOP ENTRY GUARD PRECEDES the row
// base chain ('blez t5,<inner exit>' with 'move t1,t3' in its delay slot, THEN 'addu v1,t4,a3' / 'sll' /
// 'addu' / 'lw t6,0x30(sp)' / 'addu t0,v0,t6'), while this body computes the whole chain first and sinks
// the guard below it ('addu v1,t5,a3' ... 'lw t6,48(sp)' / 'move t0,t3' / 'blez t4,<inner exit>' before
// 'addu t1,t6,v0'). Both are 2 instructions for the w<<16 copy plus the (s16)w extension; only the block
// order differs, so this is sched2 inside the outer head block, not a spelling: a do{ }while(0) barrier
// can only PIN the chain where it already is, so it cannot produce retail's guard-first order.
// Not attempted further (function is at 86%, far below the 99% permuter gate); re-parked.
// ROUND 757 (redo lane): un-parked the round-680 body, read the whole first diff, re-measured LIVE at 86.40% / 2136 bytes / 534 insns = retail's EXACT size, 310 differing instruction lines - the note above is still current, not stale. No new shape attempted (the lane spent its budget closing func_801E1258's loop 1; see that function's ROUND 757 note for the one lever that worked there: a SINGLE shared 's32 x2 = x * 2;' local consumed by both address chains, which stops cc1 reassociating x*2 away and lets it fill the load-delay slot). That is the first thing to try on this body's two copy loops (.L801E0EEC / .L801E1098): retail keeps 'sll t3,s3,0x10' (w<<16) live ACROSS the pattern-fill loop and hands the two (s16) narrow copies t5/t4 out of the same 3-way rotation this note calls unreachable, i.e. the same 'one pseudo needed by two chains' shape. Everything else in the round-739 note stands: the residual is the caller-saved hand-out of the two copy loops and the two pattern-fill loops, a multiset-identical rotation at retail's exact byte count, and the unit's 2.6.0 XenoLibraryDiv preset is right (2.7.2 breaks already-matched neighbours).
// ROUND 769 (park lane): un-parked, read the whole first diff, re-measured LIVE at 86.40% / 2136 bytes / 534 insns = retail's EXACT size, 310 differing instruction lines. The round-680/739 body below is still the best this unit has and every note above stands.
// Two shapes measured this round, neither a new best:
// 1. a shared narrow loop bound ('s16 cols; cols = w;' consumed by BOTH the inner test and 'row * cols' in the two case-4/5 copy loops - the round-757 'one pseudo needed by two chains' lever from func_801E1258) is BYTE-IDENTICAL to the parked body (86.40 / 2136 / 534 / 310): cc1 folds '(s16)w' back into both chains, so the in-loop 'sll/sra' re-form is not a sharing problem. (Round 718 shape 2 measured the same fold on the pattern-fill arms, where it cost 2 insns.)
// 2. splitting the flat-fill colour into its own 'u16 fillColour' local (retail keeps the packed value in $a0 in both FLAT-fill arms and in $s1 only in the case-4/5 PATTERN arms, which reads as two source variables) is WORSE: 86.36 / 2136 / 534 / 314 lines - the extra pseudo loses the a0 hand-out instead of winning it.
// WHY THIS IS A WALL, stated precisely: retail's frame is 0x108 and holds FOUR word homes (width 0x78, height 0x80, pRows 0x30, pInterpolate 0x88). The frame size is emitted bytes ('addiu sp,sp,-264'), so a match REQUIRES the 0x108 frame, i.e. requires the SImode width/height pseudos that only appear when the clamps test the WIDE parameter ('if ((s16)argWidth == 0)', round 680 shape 1) - and that same shape widens the narrow copies to 'lw home' + 'move' (2168 / 542). Every shape that keeps retail's 'lhu' narrow copies reads them straight from the CALLER's arg slot and leaves the frame 16 bytes short (0xF8 against 0x108). So the frame and a 534-instruction body are mutually exclusive from source under cc1 2.6.0; this is below the permuter's 99% gate and was permuted once already (round 508, found only a semantics change). Re-parked under the STOP RULE.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/lib_gear/nonmatchings/main/main", func_801E0A00);
#else
Temp8* func_801E0A00(Temp8* pTexture, Temp8* pSource, u16 mode, u32 flags, s16* pRows, s16 x0, s16 y0,
                     s16 colour0, s16 x1, s16 y1, s16 colour1, s16 x, s16 y, u32 argWidth, u32 argHeight,
                     s16 angleStep, s16 divisor, s16 offset, s16 (*pInterpolate)(u_short, s16, s16)) {
    RECT rect;
    u16 modeSel = mode;
    u16 w = argWidth;
    u16 h = argHeight;
    u16 colour;
    u16 mask;
    int half;
    int row;
    int col;
    int pixel;
    int pixelB;
    int i;

    if (pTexture->isLoaded != 0) {
        return NULL;
    }

    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);

    pTexture->isLoaded = 1;
    pTexture->unk11 = 0;
    pTexture->mode = modeSel;
    pTexture->pSource = pSource;
    pTexture->angle = 0;
    pTexture->prevFrame = 0xFFFF;
    pTexture->angleStep = angleStep;
    pTexture->divisor = divisor;
    pTexture->offset = offset;
    pTexture->pInterpolate = pInterpolate;
    pTexture->pRows = pRows;

    mask = flags;
    if ((mode & 1) == 0) {
        mask &= 0xFD0F;
    }
    if (mode & 4) {
        mask &= 0xFEFF;
    }
    if (w == 0) {
        w = 0x100;
    }
    if (h == 0) {
        h = 0x100;
    }

    switch (modeSel) {
        case 0:
        case 1:
            half = ((s16)w + 1) / 2;
            w = half * 2;
            pTexture->rect.x = x;
            pTexture->rect.y = y;
            pTexture->rect.w = w;
            pTexture->rect.h = h;
            pTexture->pixelCount = w * h;
            if (mask & 0x100) {
                pTexture->pResultPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            if (mask & 0x200) {
                pTexture->pStartPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            if (mask & 0x400) {
                pTexture->pPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            switch (mask & 0xF) {
                case 1:
                    rect.x = x0;
                    rect.y = y0;
                    rect.w = w;
                    rect.h = h;
                    StoreImage(&rect, pTexture->pPixels);
                    DrawSync(0);
                    break;
                case 2:
                    colour = (((colour0 & 0x3F) << 10) + ((y0 & 0x1F) << 5)) | (x0 & 0x1F);
                    for (i = 0; i < (s16)w * (s16)h; i++) {
                        pTexture->pPixels[i] = colour;
                    }
                    break;
            }
            switch ((mask >> 4) & 0xF) {
                case 1:
                    rect.x = x1;
                    rect.y = y1;
                    rect.w = w;
                    rect.h = h;
                    StoreImage(&rect, pTexture->pStartPixels);
                    DrawSync(0);
                    break;
                case 2:
                    colour = (((colour1 & 0x3F) << 10) + ((y1 & 0x1F) << 5)) | (x1 & 0x1F);
                    for (i = 0; i < (s16)w * (s16)h; i++) {
                        ((u16*)pTexture->pStartPixels)[i] = colour;
                    }
                    break;
            }
            break;
        case 4:
        case 5:
            pTexture->rect.x = x;
            pTexture->rect.y = y;
            pTexture->rect.w = w;
            pTexture->rect.h = h;
            pTexture->pixelCount = w * h;
            if (mask & 0x100) {
                pTexture->pResultPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            if (mask & 0x200) {
                pTexture->pStartPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            if (mask & 0x400) {
                pTexture->pPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            switch (mask & 0xF) {
                case 1:
                    for (row = 0; row < (s16)h; row++) {
                        s16* pSrcRow = pRows + 3 * ((s16)y0 + row);
                        for (col = 0; col < (s16)w; col++) {
                            pTexture->pPixels[row * (s16)w + col] = pSrcRow[(s16)x0 + col];
                        }
                    }
                    break;
                case 2:
                    pixel = 0;
                    for (row = 0; row < (s16)h; row++) {
                        for (col = 0; col < (s16)w; col++) {
                            switch (((s16)y + row) % 3) {
                                case 0:
                                    colour = x0;
                                    break;
                                case 1:
                                    colour = y0;
                                    break;
                                case 2:
                                    colour = colour0;
                                    break;
                            }
                            pTexture->pPixels[pixel + col] = colour;
                        }
                        pixel += (s16)w;
                    }
                    break;
            }
            switch ((mask >> 4) & 0xF) {
                case 1:
                    for (row = 0; row < (s16)h; row++) {
                        s16* pSrcRow = pRows + 3 * ((s16)y1 + row);
                        for (col = 0; col < (s16)w; col++) {
                            ((u16*)pTexture->pStartPixels)[row * (s16)w + col] = pSrcRow[(s16)x1 + col];
                        }
                    }
                    break;
                case 2:
                    pixelB = 0;
                    for (row = 0; row < (s16)h; row++) {
                        for (col = 0; col < (s16)w; col++) {
                            switch (((s16)y + row) % 3) {
                                case 0:
                                    colour = x1;
                                    break;
                                case 1:
                                    colour = y1;
                                    break;
                                case 2:
                                    colour = colour1;
                                    break;
                            }
                            ((u16*)pTexture->pStartPixels)[pixelB + col] = colour;
                        }
                        pixelB += (s16)w;
                    }
                    break;
            }
            break;
    }

    return pTexture;
}
#endif


















// objdiff 88.98%, 1048 bytes against retail's 1028. The whole structure is
// reproduced: the unk14/angleStep advance with the pInterpolate callback, the
// flush-on-negative path, the prevFrame latch, the four-way unk10 dispatch (0,1,4,5
// as a compare tree - matches a switch), the shared LoadImage tail of cases 0/1,
// the clipped copy rectangle (retail really does keep it in two RECT locals -
// that is what makes the sh/lh off sp 0x18..0x26 and the oversized 0x78 frame
// match exactly), the unk11=1 flag, the unk10<4 two-loop split and the 6-byte
// row pitch of the pUnk1C path. pDstBase/pSrcBase locals cost the two hoisted
// `lw 4(t1)` / `lw 12(s0)`.
// FINDINGS from this round:
// 1. The old body's second loop was WRONG: retail applies the destination row
//    product there too (`lh v0,0x22(sp); lh v1,0x2c(t1); mult`), so both loops
//    store to pDstBase + (dstY+y)*pSource->rect.w + dstX + x.
// 2. The addu operand order IS controllable, in the mirror direction of the
//    documented embedded-assignment lever: `dstX*2 + (u32)base` keeps
//    retail's offset-first `addu a0,a0,t3`, while every pointer expression
//    (`base + x`, `x + base`, `p[i]`, `((u8*)base + i)`) collapses to the
//    same base-first `addu v1,t3,dstX<<1` however it is spelled. The pointer
//    form also has to be a per-term scaled sum plus the row product last, so
//    the u32 locals below are what reproduces retail's five addu sites.
// WHAT IS LEFT: the prevFrame early-exit costs 3 instructions more than retail's
// single `beq s1,v0,.epilogue` (ours: `bne` + `j` + `addu v0,s1,zero`), and
// retail's tail return truncates the raw callback result (`sll v0,s2,16` /
// `sra`) at four exits while its negative exit is a plain `addu v0,s1,zero` -
// so the returned expression at those sites is NOT the s16 local. Retail also
// sign-extends the callback result explicitly, i.e. Temp8::pInterpolate returns
// something wider than the s16 the header declares. Register allocation after
// that (t1/t2 vs retail's t2/t3) is what is left of the loops.
// Tried: `base + row*w + dstX + x` (row first, 85.01), the col-pointer +
// `pDst[(dstY+y)*w]` pointer/subscript forms (85.5-87.9), s16 loop counters
// (much worse - the counters must be int), a nested `if (frame != prevFrame)`
// single-exit body (85.5).
// A 3-minute permuter run on the previous body (676 iterations, base 2411)
// reached 2131 only by deleting the `return frame` of the prevFrame early-exit,
// which is not a fix.
// Round 165 (park repair): this body did NOT compile against the current headers
// -- it compared pSource->unk10, renamed to mode -- so its recorded 88.98% came
// from an older variant. Fixed to pSource->mode, un-parked and re-measured:
// 88.98%, 1048 bytes against retail's 1028 (retail 0x404, ours 0x418). The
// deltas above are unchanged, so the note stands; re-parked.
// Round 479: best 89.35% / 1036 bytes (retail 1028 = 257 insns; ours 259). Ported the battle twin's SOLVED shape (misc22 func_800A3E98) into this body: u16 prevFrame local, all the work inside 'if (frame != prevFrame)', the two pSource checks returning 'level' early, and 'return prevFrame;' after the block. That buys retail's prevFrame BRANCH SHAPE for free (beq s1,v0,<epilogue>, no move/j) - 1048 -> 1036 bytes, 88.98 -> 89.35. Also measured this round: return type s32 gives the same 1036 bytes but 88.32 (its equal path folds to a move v0,s1), and 'return level;' under an s16 return type is byte-identical to 'return (s16)level;'. WHAT IS LEFT, +2 instructions: (1) the entry - retail keeps the RAW callback result in s2 and the s16 in s1 ('move s2,v0 / sll v0,s2,16 / sra s1,v0,16', so the 0x18 store is a free 'sh s2,0x18'), ours truncates into s2 and copies to s1 and then needs 'move v1,s2' for the store; every spelling of the s32 'level' local coalesces into the truncated value because all its uses (halfword store, s16 returns) truncate. (2) the equal path goes through one truncating exit (+1) - the record_jump_equiv fold the battle note says does not go away. Loop register/interleave deltas (retail t3/t2 vs ours t2/a1) unchanged.
// Round 479: 'pTexture->prevFrame = frame;' measures IDENTICAL to '= level;' (1036 bytes / 259 insns, 89.35), so the store's source is not where the surplus sits.
// Round 492: the header's Temp8.pInterpolate was declared s16-returning, which is why the
// entry could not match: with it the call result is truncated in place ('sll v0,v0,16 / sra
// s2,v0,16 / move s1,s2') where retail copies the raw result first ('move s2,v0 / sll v0,s2,16
// / sra s1,v0,16'). include/libgear/main.h now declares it s32 (the battle twin misc22 declares
// its own struct that way), and 89.35 -> 92.35 / 1032 bytes / 258 insns (retail 1028 / 257):
// the entry, the four tail exits ('sll v0,s2,0x10' in the branch delay slots) and 'sh s2,0x18'
// now match retail. WHAT IS LEFT, one instruction plus the two loops: (1) the equal-path exit
// 'return prevFrame;' (u16 local -> s16 return) emits 'sll v0,v0,16' in the first beq's delay
// slot, where retail leaves a nop and returns the raw lhu value - 's32 prevFrame' frees the
// COMPARE ('beq s1,v0' with no extension, retail's shape) but costs three at that exit (261
// insns / 88.89), 's16 prevFrame' is 261 / 89.75, '(u16)frame != prevFrame' 260 / 90.00, so the
// u16 local is the best of the four; the store also lands one slot early ('sh v1,0x18' after the
// first beq instead of in the mode-dispatch beq's delay slot). (2) the two copy loops: retail
// keeps pSource->pPixels in t3 and pTexture->pResultPixels in t2 (ours t2 / a1) and hoists
// 'sll a2,a3,0x1' into the loop-2 'bnez' delay slot, so ours recomputes the x index (+1) - the
// same allocation residual the battle twin records. Not permuted below 99%.
// Round 508: best 93.34% / 1032 bytes / 258 insns (retail 1028 / 257). Two changes from
// the round-492 body, both measured: (1) 'return frame;' at ALL THREE in-block exits
// instead of 'return level;' removes the store's truncation copy - gcc rematerialises the
// 'sll v0,s2,0x10' in each exit's branch delay slot (retail's exact shape, free) and the
// 0x18 store becomes retail's bare 'sh s2,24(s0)' in the mode-dispatch beq's delay slot,
// so 'move v1,s2' is GONE: 92.35 -> 93.34, same 258/1032. The value is identical (frame is
// (s16)level), so this is a spelling, not a behaviour change. (2) THE +1 THAT REMAINS IS IN
// LOOP 2, and it is the load-delay nop after 'lh v0,32(sp)' (dstRect.x) - retail fills that
// slot with the 'lw a0,28(s0)' pRows load, the embedded '*(pSrcRow = ...)' form leaves it
// empty. Splitting the source expression out ('pSrcRow = (u16*)pTexture->pRows + 3 * ...;'
// as its own statement before the store, or as u32 'srcAddr = (u32)pTexture->pRows + 6 *
// (srcRect.y + y) + (srcRect.x + x) * 2;') gives RETAIL'S EXACT 1028 bytes / 257 insns at
// 91.31 / 91.91% - so the linkable body exists and the choice is 1.4% of score against the
// exact size; the higher-score body is parked here because that is the recorded number.
// WHAT IS LEFT in both forms is pure scheduling, no structure: (a) the caller-saved hand-out
// is rotated one slot - retail t1=pSource, t2=pResultPixels, t3=pSource->pPixels, t0=y, a3=x;
// this body t0=pSource, t1=pResultPixels, t2=pPixels, a3=y, a2=x (our t0 is retail's t0
// counter); (b) loop 1's two address chains interleave differently while being the SAME 25
// instructions (retail runs dst chain, then src chain, then 'mflo v1'; ours interleaves and
// takes 'mflo a0' right after the second mult); (c) loop 2 has the same 24-instruction
// multiset with retail's 'mflo'->dst-add last and ours first. Measured dead this round, all
// at or below the park: s32 return + 'return (s16)level;' (the battle twin's shape) 261 /
// 88.89, both because the equal path then folds to 'move v0,s1' + a 'j'; s32 return + 'return
// pTexture->prevFrame;' at the equal path 261 / 88.89 (avoids the fold but reloads with a
// second 'lhu v0,24(s0)'); a u16 'newFrame' local assigned at entry from level, and
// 'pTexture->prevFrame = (u16)level;' - both byte-identical to the parked body; the pointer
// form of loop 2 ('pSrcRow = ... ; dstAddr = ...; *(u16*)(...) = *pSrcRow;') 257 / 91.31.
// Round 629 re-measured: 93.34% / 1032 bytes / 258 insns stays the best score (retail 1028 / 257), and the exact-size alternative below is confirmed at 91.31% / 1028 / 257 / 138 differing lines by splitting the loop-2 source expression into its own statement ('pSrcRow = (u16*)pTexture->pRows + 3 * (srcRect.y + y) + (srcRect.x + x); *(u16*)(...) = *pSrcRow;'). Its residuals, read off the diff: (i) the equal-path exit, retail's 'beq s1,v0 / nop' against our 'beq s1,v0 / sll v0,v0,0x10' (the same one-instruction fold the notes above measure dead three ways); (ii) 'lw t1,0(s0)' against our 'lw t0,0(s0)', i.e. the caller-saved hand-out rotated one slot (retail t1=pSource, t2=pResultPixels, t3=pSource->pPixels, t0=y, a3=x); (iii) the entry's 'sll v0,s2,0x10' against our 'sll v0,v0,0x10', a copy-propagation difference with no size cost. Nothing new measured this round; keep the 93.34 body because it is the recorded score and the exact-size body scores 2 points lower for the same blocker set.
// ROUND 661: re-measured live, still 93.34% / 1032 / 258 (retail 1028 / 257, so this body is ONE instruction OVER; the exact-size alternative is the 91.31 body above). Read off the whole diff this round: the two inner copy loops differ only in the caller-saved hand-out. Retail gives the three loop-invariant pointers t1=pSource, t2=pTexture->pResultPixels, t3=pSource->pPixels; this body gets t1=pSource, t2=pPixels, a1=pResultPixels, i.e. the third invariant is handed DOWN to a1 instead of UP to t3, and that one-slot shift is what drags 'mflo a2' to a0, 'mflo v1' to v0 and the interleaving of the two address chains with it (retail also keeps 'sll a2,a3,0x1', the dst row offset, in the loop head). Both loads already sit in retail's order ('lw 4(t1)' then 'lw 12(s0)'), so this is not a statement order. Nothing else measured this round.
// Round 585 (park repair + one new measurement): un-parked the round-508 body and re-measured it as-is, so the note's number is live, not stale. Preset screened with try_flags --sweep: gcc-2.6.0 -O2 (the unit's own preset) 93.34 is the best cell of the whole sweep - 2.7.2 91.16, 2.7.2-cdk 88.21, -O1 62.4, -G4/-G8 and -mcpu=3000/r8000 all identical - so the preset is right and this residual is source shaping only. Measured: 's32 func_801E1258' return type is 261 / 1044 / 89.89 and WORSE - it does free the equal path's nop (retail's shape) but folds that exit to 'move v0,s1' + a 'j' and pushes the two frame exits through 'move v0,s1', +3 net. So the equal-path nop cannot be bought from the return type; retail's '.L801E163C' sign-extension pair is reached only by the frame exits, and its beq goes straight to the epilogue.
// Round 684: re-measured live at 93.34% / 1032 bytes / 258 insns (retail 1028 / 257, so this body is ONE instruction over and cannot link). The exact-size alternative (loop 2's pSrcRow split into its own statement) re-measures 91.31% / 1028 / 257 / 138 differing lines, so the two bodies trade a link-legal size for 2 points of register agreement. NEW this round, measured dead: swapping the pDstBase/pSrcBase DECLARATION order is byte-identical (93.34 / 1032 / 258) - the caller-saved hand-out (retail t3=pSource->pPixels, t2=pTexture->pResultPixels; ours t2=pPixels, a1=pResultPixels sunk) is not a pseudo-order question either. Residual enumerated from the whole diff: (a) the two inner loops' caller-saved hand-out (retail t1=pSource t2=pResultPixels t3=pPixels a3=x t0=y), (b) loop 2 recomputes x*2 in the bnez delay slot in retail and in the body here (that recompute is the extra nop's counterpart), (c) loop 2's dstRect.x load followed by a load-hazard nop where retail interleaves 'lw a0,0x1C(s0)'. Same wall as the battle twin func_800A3E98.
// ROUND 724: un-parked and re-measured live at 93.34% / 1032 bytes / 258 insns (retail 1028 / 257, so this body is ONE instruction OVER and cannot link; the exact-size alternative is the 91.31 body). One new measurement, dead: hoisting the 'pSrcBase = (u16*)pTexture->pResultPixels;' load ABOVE the 'if (pSource->mode < 4)' (so both invariants sit in the entry block, retail's 'lw 4(t1)' / 'lw 12(s0)' order) is 91.55% / 1040 / 260 - the load becomes unconditional and the whole tail re-bases, so retail loaded it inside the branch. The residual remains the caller-saved hand-out (retail t1=pSource t2=pResultPixels t3=pPixels; here t2=pPixels and pResultPixels sinks to a1), which also costs the loop-2 bnez delay slot its 'sll a2,a3,0x1' (a 'nop' here). Same wall as the battle twin func_800A3E98 (92.69).
// ROUND 744: NEW exact-size best. Writing loop 2's dst address as ONE store expression - '*(u16*)((dstRect.y + y) * pSource->rect.w * 2 + (x * 2 + dstRect.x * 2 + (u32)pDstBase))' - gives 93.17% / 1028 bytes / 257 insns = RETAIL'S EXACT SIZE with every branch offset matching (was 91.31 / 1028 / 257 for the pSrcRow-split form and 93.34 / 1032 / 258 for the two-statement form kept in the older notes). Named residual: cc1 FOLDS 'x * 2 + dstRect.x * 2' into ONE '(x + dstRect.x) * 2' ('lh a1,32(sp); addu a1,a3,a1; sll a1,a1,0x1'), which kills retail's live 2*x value, so retail's 'sll a1,a3,0x1' / 'sll a2,a3,0x1' rows become a load-delay nop after 'lh a0,32(sp)' in loop 1 and the nop in loop 2's bnez delay slot. Everything else - the caller-saved hand-out (retail t1=pSource t2=pResultPixels t3=pPixels; here t1=pSource t2=pPixels a2=pResultPixels) - is the same wall as before.
// ROUND 757 (redo lane) NEW BEST: 94.57% / 1028 bytes / 257 insns = retail's EXACT size, 44 differing instruction lines (was 93.17 / 1028 / 257 with 78-114 lines, and 93.34 / 1032 / 258 before that). The edit that bought it: ONE shared loop-body local 's32 x2; x2 = x * 2;' used by BOTH the dst and the src address expressions in loop 1, with the additions written in retail's association order - '(dstRect.y + y) * pSource->rect.w * 2 + (dstRect.x * 2 + (u32)pDstBase + x2)' and the same for the src side off pSrcBase. That single pseudo is why retail materialises 'sll a1,a3,0x1' (2 refs) and fills the 'lh a0,0x20(sp)' load-delay slot with it: x*2 is needed by both chains, so gcc cannot reassociate it away. Loop 1 is now instruction-identical to retail with x2 and the row product MIRRORED in $a1/$a2 (retail x2=$a1, rowA=$a2; ours x2=$a2, rowA=$a1) plus the destination base add ordered x2-last ('addu a0,a2,a0' vs retail 'addu a0,a1,a0'). Loop 2 keeps the two-statement dst ('dstAddr = dstRect.x * 2 + (u32)pDstBase;' then '+ x * 2') because writing x2 there makes cc1 FOLD it into '(x + dstRect.x) * 2' (the round-744 residual) - loop 2's x*2 has a single use, so nothing stops the fold; with the two-statement form loop 2 reproduces retail's live 'sll a2,a3,0x1' in the loop preheader AND in the bnez delay slot. Measured dead this round, all at retail's exact 1028/257: x2 in loop 2 too (94.61 / 114 lines - the fold), 'do { } while (0);' between the x2 def and the store in loop 1 (byte-identical, 94.57 / 44 lines). WHAT IS LEFT is 44 rows in three groups: (1) the entry 'sll v0,v0,0x10' vs retail 'sll v0,s2,0x10' (copy-prop, no size cost); (2) the equal-path exit 'beq s1,v0' delay slot - retail nop, ours the truncating 'sll v0,v0,0x10'; (3) the loop-1 $a1/$a2 mirror + the loop-2 src-row term order ('lh a0,26(sp); addu a0,a0,t0' before 'mult' in retail, after it here).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/lib_gear/nonmatchings/main/main", func_801E1258);
#else
s16 func_801E1258(Temp8* pTexture, s32 frameStep) {
    Temp8* pSource;
    RECT srcRect;
    RECT dstRect;
    s32 level;
    s16 frame;
    s16 pixelCount;
    u16 prevFrame;
    int x;
    int y;
    u32 dstAddr;
    u32 srcAddr;
    u16* pDstBase;
    u16* pSrcBase;
    u16* pSrcRow;
    s32 x2;

    if (pTexture->isLoaded == 0) {
        return -1;
    }

    pTexture->angle += pTexture->angleStep * (frameStep + 1);
    level = pTexture->pInterpolate(pTexture->angle, pTexture->divisor, pTexture->offset);
    frame = level;
    if (frame < 0) {
        LibGearFlushTexture(pTexture);
        return frame;
    }

    prevFrame = pTexture->prevFrame;
    if (frame != prevFrame) {
        pTexture->prevFrame = frame;

        switch (pTexture->mode) {
            case 0:
                func_80026F44(pTexture->pixelCount, frame, pTexture->pResultPixels, pTexture->pPixels);
                if (pTexture->pSource == NULL) {
                    LoadImage(&pTexture->rect, (u_long*)pTexture->pResultPixels);
                }
                break;
            case 1:
                pixelCount = pTexture->pixelCount;
                func_80026FE8(pixelCount, frame, pTexture->pResultPixels, pTexture->pStartPixels, pTexture->pPixels);
                if (pTexture->pSource == NULL) {
                    LoadImage(&pTexture->rect, (u_long*)pTexture->pResultPixels);
                }
                break;
            case 4:
                LibGearFadeTexturePixels(pTexture, frame);
                break;
            case 5:
                LibGearBlendTexturePixels(pTexture, frame);
                break;
        }

        pSource = pTexture->pSource;
        if (pSource == NULL) {
            return frame;
        }
        if (pSource->isLoaded == 0) {
            return frame;
        }

        // Clip the copy to the overlap of the two regions
        if (pSource->rect.x < pTexture->rect.x) {
            dstRect.x = pTexture->rect.x - pSource->rect.x;
            srcRect.x = 0;
            dstRect.w = pSource->rect.x + pSource->rect.w - pTexture->rect.x;
        } else {
            dstRect.x = 0;
            srcRect.x = pSource->rect.x - pTexture->rect.x;
            dstRect.w = pTexture->rect.x + pTexture->rect.w - pSource->rect.x;
        }

        if (pSource->rect.y < pTexture->rect.y) {
            dstRect.y = pTexture->rect.y - pSource->rect.y;
            srcRect.y = 0;
            dstRect.h = pSource->rect.y + pSource->rect.h - pTexture->rect.y;
        } else {
            dstRect.y = 0;
            srcRect.y = pSource->rect.y - pTexture->rect.y;
            dstRect.h = pTexture->rect.y + pTexture->rect.h - pSource->rect.y;
        }

        if (dstRect.w > 0 && dstRect.h > 0) {
            pSource->unk11 = 1;
            pDstBase = pSource->pPixels;

            if (pSource->mode < 4) {
                pSrcBase = (u16*)pTexture->pResultPixels;
                for (y = 0; y < dstRect.h; y++) {
                    for (x = 0; x < dstRect.w; x++) {
                        x2 = x * 2;
                        *(u16*)((dstRect.y + y) * pSource->rect.w * 2 + (dstRect.x * 2 + (u32)pDstBase + x2)) =
                            *(u16*)((srcRect.y + y) * pTexture->rect.w * 2 + (srcRect.x * 2 + (u32)pSrcBase + x2));
                    }
                }
            } else {
                for (y = 0; y < dstRect.h; y++) {
                    for (x = 0; x < dstRect.w; x++) {
                        dstAddr = dstRect.x * 2 + (u32)pDstBase;
                        *(u16*)((dstRect.y + y) * pSource->rect.w * 2 + (dstAddr + x * 2)) =
                            *(pSrcRow = (u16*)pTexture->pRows + 3 * (srcRect.y + y) + (srcRect.x + x));
                    }
                }
            }
        }

        return frame;
    }

    return prevFrame;
}
#endif













void LibGearFlushTexture(Temp8* pTexture) {
    if (pTexture->isLoaded != 0) {
        if (pTexture->pPixels != NULL) {
            if (pTexture->mode < 4) {
                LoadImage(&pTexture->rect, (u_long*)pTexture->pPixels);
            }
            HeapFree(pTexture->pPixels);
            pTexture->pPixels = NULL;
        }

        if (pTexture->pStartPixels != NULL) {
            HeapFree(pTexture->pStartPixels);
            pTexture->pStartPixels = NULL;
        }

        if (pTexture->pResultPixels != NULL) {
            HeapFree(pTexture->pResultPixels);
            pTexture->pResultPixels = NULL;
        }

        pTexture->isLoaded = 0;
    }
}

void LibGearFadeTexturePixels(Temp8* pTexture, s16 scale) {
    u16* pSrc = pTexture->pPixels;
    s16* pDst;
    int y;
    int x;

    for (y = 0; y < pTexture->rect.h; y++) {
        for (x = 0; x < pTexture->rect.w; x++) {
            pDst = pTexture->pRows + 3 * (pTexture->rect.y + y);
            pDst[pTexture->rect.x + x] = (*pSrc * scale) / 0x20;
            pSrc++;
        }
    }
}

void LibGearBlendTexturePixels(Temp8* pTexture, s16 scale) {
    u16* pSrc = pTexture->pPixels;
    u16* pDelta = pTexture->pStartPixels;
    s16* pDst;
    int y;
    int x;

    for (y = 0; y < pTexture->rect.h; y++) {
        for (x = 0; x < pTexture->rect.w; x++) {
            pDst = pTexture->pRows + 3 * (pTexture->rect.y + y);
            pDst[pTexture->rect.x + x] = *pDelta + (*pSrc - *pDelta) * scale / 0x20;
            pSrc++;
            pDelta++;
        }
    }
}

// Rotates each entry's source position by the model's joint matrix
void LibGearRotateModelOffsets(Model** pModels) {
    MATRIX* pMatrix = (MATRIX*)PSX_SCRATCH;
    Model* pModel;
    u_short value[6];
    int i;

    for (i = 0; i < 2; i++) {
        if (g_LibGearModelOffsets[i].inUse != 0) {
            if (g_LibGearModelOffsets[i].modelIndex >= 0 && (pModel = pModels[g_LibGearModelOffsets[i].modelIndex]) != NULL) {
                CompMatrix(
                    &pModel->pSkeleton[0].localTransform,
                    &pModel->pSkeleton[g_LibGearModelOffsets[i].jointIndex + 1].globalTransform,
                    pMatrix
                );
                SetRotMatrix(pMatrix);
                SetTransMatrix(pMatrix);

                gte_ldv0((SVECTOR*)&g_LibGearModelOffsets[i].x1);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(value);

                g_LibGearModelOffsets[i].x0 = value[0];
                g_LibGearModelOffsets[i].y0 = value[2];
                g_LibGearModelOffsets[i].z0 = value[4];
            } else {
                g_LibGearModelOffsets[i].x0 = g_LibGearModelOffsets[i].x1;
                g_LibGearModelOffsets[i].y0 = g_LibGearModelOffsets[i].y1;
                g_LibGearModelOffsets[i].z0 = g_LibGearModelOffsets[i].z1;
            }
        }
    }
}


// One textured trail segment func_801E1A14 builds (stride 0x58): the texture rows the
// segment covers, then the two Gouraud triangles that span them.
typedef struct {
    /* 0x0 */ s16 unk0;
    /* 0x2 */ s16 unk2;
    /* 0x4 */ s16 unk4;
    /* 0x6 */ s16 unk6;
    /* 0x8 */ POLY_GT3 polys[2];
} LibGearTrailSegment; // Size: 0x58

// objdiff 71.13% (2260 bytes against retail's 2276; 565 of 569 instructions; frame 0x130
// == retail's). This body is battle/main/misc23's func_800A7064 park ported 1:1
// (twin_for 1.000; per that park this function is the same body: texX/texY/texZ are
// 32-BIT parameters narrowed once with sll/sra in the vector loop, and the eight texture
// expressions written inline in the store statements), plus one fix found this round.
// THE FIX: nSegs is a 16-bit UNSIGNED local (u16), not s32. That is what produces
// retail's nSegs pick `sltu v0,v1,a3` (0x1F40) while rowStep stays a signed `div
// zero,v0,a3` (0x1F60): with s32 nSegs the pick compiles to `slt`, and the body loses
// four instructions (561 of 569). Measured chain this round, worst to best:
//   543 insns / 2172 bytes - the previous park here (objdiff 76.11%)
//   562 / 2248 - sibling body ported (objdiff 14.61%)
//   549 / 2196 - point loop read pEntry->pVectors[i]: gcc reloads the field per j
//   561 / 2244 - per-i SVECTOR* pVector = &pVectors[i] local in the point loop
//   565 / 2260 - this body (s32 nSegs -> u16), objdiff 71.13%
//   565 / 2260 - pVector = &pEntry->pVectors[i] per i, objdiff 70.91%
// objdiff's fuzzy percentage is NOT a guide here (the sibling park reads 13.46% at a
// better instruction count than the 76.11% one): judge by insn count, byte count, frame.
// REMAINING 4 instructions / 16 bytes, allocation only, each read off the .s:
// - retail keeps rowBase in s6 and texX/texY/texZ in s0/s2/s3 from the narrowing at
//   0x5B38 to the end of the segment loops; this compile homes rowBase at 0x18 and
//   re-reads texX/texY from their incoming 0x140/0x144 slots for the narrowing.
// - retail re-reads pEntry->pVectors (lw a3,0x14(t5), 0x5CCC) once per i in the point
//   loop and walks it with addiu a3,a3,8; both spellings tried give the same size.
// - retail keeps the pCount cursor in a call-clobbered t1 with sw t1,0xF8(sp) / lw
//   t1,0xF8(sp) around each HeapAlloc/HeapFree; this compile promotes it to s8.
// Everything else agrees instruction for instruction: the five HeapAllocs and their
// sizes, the four failure tails with their exact frees, the part-stream count re-reads,
// the four k-loop store orders (u0 u1 u2 per the two loops), both div expansions, the
// sltu pick, and the tail's eight section clears.
// Permuter not run: 71% is below the STOP RULE exception and the gap is spill and
// address-forming code, not a statement or operand shape.
// Round 554 re-measured from the un-parked body (565 / 2260 / frame 0x138, objdiff 71.13,
// 326 verbatim lines) and closed three more axes. The residual is one question - which
// values get a callee-saved register. Retail's ten saves hold texX s0, pCur s1, texY s2,
// texZ s3, pPoints s4, scale s5, rowBase s6, pPointData s7, pPoint fp and ra, and it
// spills only pEntry (0x10) and numSections (0x18), re-forming pEntry->pVectors into a
// scratch register once per loop; this body spills pEntry AND rowBase (0x18), re-reads
// texX/texY from their incoming slots at each use (lw+nop+sll where retail has sll of a
// live s0), and spends the freed register keeping a pVectors local live across calls.
// Measured (retail 569 / 2276 / 0x130):
//   565 / 2260 / 0x138 - this body, 71.13%.
//   565 / 2260 / 0x138 - s16 numSections, 70.38%: no frame and no allocation change, and
//                        retail homes it with a WORD copy (lw from the incoming slot, sw to
//                        0x18), so the parameter is 32-bit - the misc23 park's untested
//                        s16 lead is dead.
//   576 / 2304 / 0x138 - pEntry->pVectors[i] in both loops instead of the local, 60.55%:
//                        gcc reloads the field per inner iteration.
//   567 / 2268 / 0x138 - rowStep = vSpan / (s16)nSegs, objdiff 12.72 and 350 verbatim
//                        lines: DEAD END, checked against the .s - it buys its 2 extra
//                        instructions by narrowing the divisor (sll/sra), and retail's
//                        divisor is the raw zero-extended lhu with no mask and no
//                        narrowing (0x5F60 div zero,v0,a3). What this body really has to
//                        lose is its own 'andi v0,t4,0xffff' on that same divisor, i.e.
//                        the misc23 park's leftover, and no spelling of that mask has
//                        closed the last four instructions yet.
// Not a preset question: the div-guard shape is this unit's own (2.6.0 + --expand-div)
// and both checked divisions (break 7, li -1/bne/lui 0x8000/bne/break 6) are present in
// the 565 body already; the same body stalls identically in battle/main/misc23.
// Round 603 re-measured this park from the un-parked body under the unit preset: 565 of
// retail's 569 instructions, 2260 bytes against 2276, frame 0x138 against 0x130, objdiff
// 71.13% - identical to the round-554 numbers, so the note above still describes the best
// body. Nothing this round beat it.
// SIGNATURE IS NOT THE PROBLEM (checked and closed): retail's incoming-argument base is
// frame_size + 0x10 (its .frame args=16), so its word reads at 0x140/0x144/0x148/0x14C
// are texX/texY/texZ/numSections = args 5-8, its six u16 reads at 0x150-0x164 are
// tileX/tileY/uSpan/vSpan/clutX/clutY = args 9-14, and its six u8 reads at 0x168-0x17C
// are the colour args 15-20: exactly the prototype this body has. The apparent 'four
// unused arguments' (nothing reads 0x130-0x13C) is that 0x10 offset, not a wider
// signature - do not widen the prototype.
// numSections is 32-bit: retail copies its incoming slot to the home slot with lw/sw
// (0x14C -> 0x18), not lhu/sh, so the sibling battle/main/misc23 park's 's16 numSections'
// gain (565 -> 567 there) does not reproduce here (measured 70.38% with no frame or
// allocation change, see above).
// The residual stays what the note above names: which values get the ten saved registers.
// Round 638 re-measured from the un-parked body under the unit preset: 565 of retail's 569
// instructions, 2260 bytes against 2276, frame 0x138 against 0x130, objdiff 71.13 - identical
// to rounds 554/603, so the note above still holds. Two more axes closed this round:
//   564 / 2256 / objdiff 71.26 - the section-clearing tail written as `i = 0; do {...} while
//                        (i < pEntry->numSections);`: WORSE by one instruction. Retail's tail
//                        keeps the for-loop shape, so the `if (numSections > 0) { for }` fold
//                        it got is not reproduced by spelling the loop as a do-while.
//   565 / 2260 / objdiff 71.13 - `nRaw` declared u16 instead of s32: NEUTRAL, no instruction
//                        moves. This kills the last named lead on the missing `andi 0xffff`
//                        (retail 0x5C64 masks nRaw before `sll v1,v0,1` for pIndex): the mask
//                        is not reachable through the local's type, so it must come from a
//                        wider expression the body has not found.
// Opcode-level diff against the .s (registers stripped) shows the residual is NOT four
// instructions: the section tail has THREE compare/branch guards in this body where retail
// has two (an extra `blez v0,<end>` right after the inner `if (pEntry->numSections > 0)`
// guard, with only `i = 0` between them), the first vector loop keeps pVectors in a
// callee-saved register and copies it to a scratch per store where retail addresses the
// array through `a3`/`a3 + 4`, and the point loop re-loads the `rowBase` home slot per
// iteration where retail holds it in s6. Those, plus the wholesale saved-register map
// (retail texX s0, pCur s1, texY s2, texZ s3, pPoints s4, scale s5, rowBase s6,
// pPointData s7, pPoint fp; this body pCur s2, texZ s0, scale s4, tileX in s0 in the
// segments loop, rowBase homed at 0x18), are one allocator decision taken differently - but see
// the round-660 correction below: the allocator difference is a CONSEQUENCE, not the cause.
// THE RESIDUAL IS *NOT* ALLOCATION - IT IS loop.c DELETING FOUR MULTIPLIES. Retail emits EIGHT
// `mult`/`mflo` pairs: three in the vector loop, one in the point loop, and FOUR in the two
// segment k-loops (`mult a1,s0` = rowStep*j and `mult a1,v0` = rowStep*(j+1) at 0x5FB0/0x6028,
// then `mult s4,s0`/`mult s4,v1` at 0x60F4/0x610C - one of each per k iteration, i.e. recomputed
// after every SetPolyGT3 call). This body has FOUR (vector + point loops only): its j-loop latch
// carries two extra `addu $sN,$sN,rowStep` accumulators, so loop.c's combine_givs turned
// `rowStep*j` and `rowStep*(j+1)` into mult givs and both k-loops emit no multiply at all.
// That is why the 4-instruction gap is 8 missing mult instructions plus 4 extra ones elsewhere,
// and why the saved-register maps and the 11-vs-8 call-spill slots differ: retail recomputes
// texX+uEnd (`addu v1,t2,t3`) and texY+rowStep*(j+1) (`mflo`+`addu v0,a2`) AFTER each call,
// this body keeps both products live across it. Retail's own register map (texX s0, pCur s1,
// texY s2, texZ s3, pPoints s4, scale s5, rowBase s6, pSegments s7, pPointData fp; homes 0x10
// pEntry, 0x18 numSections, 0x20-0x48 tileX..clutY, 0x50-0x78 the six colours, 0x88 tpage,
// 0x90 rowStep, 0xA0 (s16)uStep, 0xA8 a uStart copy, 0xE0 uStart, 0xE8-0x104 eight call spills)
// follows from that. A body that keeps retail's four multiplies would very likely land the rest.
// Round 660 re-measured the parked body at 71.13% (565 of 569 insns, 2260 of 2276 bytes, frame
// 0x138 vs 0x130) and measured these, all worse or neutral:
//   564 / 2256 / 70.68 - pCount split into two locals (point loop / segments loop). The shared
//                        pseudo is NOT the s8 the note above complains about; the long range
//                        stays because both loops re-derive it from pCur. Dead end.
//   552 / 2208 / 15.83 - the j-loop written as a backward `goto` (no NOTE_INSN_LOOP_BEG, so
//                        loop.c skips it): kills the givs, but also every hoist retail has
//                        (uStart/uEnd/nRow/tpage/clut), 17 instructions short. Too destructive;
//                        the contradiction is that retail HAS the hoists and NOT the givs.
// Preset screened on this body: gcc-2.7.2 70.58, gcc-2.7.2-cdk 68.48, -O3 compile-failed
// against the unit preset's 71.13 - not a preset question.
// NOT a statement shape: the source this body needs is not yet found.
// Round 681 re-measured from the un-parked body under the unit preset: 565 of retail's 569
// instructions, 2260 of 2276 bytes, objdiff 71.13 - identical to rounds 554/603/638/660/668,
// so nothing above needs re-checking. What this round added is the compiled .s read against
// retail's, which names the residual exactly rather than as 'four instructions':
// - this body's j-loop latch is
//     addiu v1,v1,1 / addiu s6,s6,1 / addu a2,a2,t3 / addiu s7,s7,1 / slt / bnez /
//     addu a1,a1,t3   (t3 = rowStep after `andi t3,a0,0xffff`)
//   i.e. exactly the two strength-reduced givs (`rowStep*j` -> a2, `rowStep*(j+1)` -> a1;
//   a1 is `texY + rowStep*(j+1)` and a2 `texY + rowStep*j`, offset by texY in the preheader).
//   Retail's latch has no addu with rowStep at all, only `addu s0,v1,zero` (j = j+1) and
//   `addiu s6,s6,1`, and all four segment-loop mult/mflo pairs are present (`mult a1,s0` and
//   `mult a1,v0` in the first k loop, `mult s4,s0` and `mult s4,v1` in the second, each with its
//   mflo). So the 4-instruction gap is not allocation: it is loop.c strength-reducing a loop
//   retail did not reduce, at the cost of two adds, and the register maps above follow from it.
// - Also visible: retail's second k loop reuses `addiu v1,s0,1` (the `j + 1` of that loop's
//   stores) AS the loop increment (`addu s0,v1,zero`), which confirms both that the source has
//   `j + 1` in the second group of stores and that the increment is a plain j++.
// Round 753 (redo lane) re-measured the body first (565 of 569 insns, 2260 of 2276 bytes, frame 0x138,
// objdiff 71.13 - identical to rounds 554/603/638/660/668/681) and closed the COMPILER axis the
// mult-giv note above left as the only mechanism lead: with `-O2 -fno-strength-reduce` on this unit's
// cc edge (throwaway build.ninja edit, not a shippable preset) the identical body reproduces retail's
// frame EXACTLY (0x130 against 0x138) and all EIGHT mult/mflo pairs, the four segment-loop ones
// included - 560 insns / 2240 bytes - but the entry allocation moves further from retail's (pCur s2,
// texZ s0, rowBase homed at 0x18, where retail has texX s0, pCur s1, rowBase s6) and it scores 65.23,
// so the flag is not a direction: it CONFIRMS that the four missing multiplies and the +8 frame are
// one loop.c decision (the mult givs the j-loop latch accumulates) and not two residuals.
// LEAD FOR THE NEXT ATTEMPT (untested, and the first mechanism-level lead that fits both halves
// of the contradiction): loop.c's move_movables AND strength_reduce both consult per-loop
// register availability before moving or reducing a giv. Retail's j loop has all ten call-saved
// registers spoken for (s0 j, s1/s4 poly cursors, s2 k, s3 texY+rowStep*j, s5 pSeg+4, s6 u,
// s7 pSeg, fp texX+uStart) plus a1/a2/a3/t0..t6 spilled around every SetPolyGT3, so there is no
// free saved register for a reduced giv - while this body spills pEntry and rowBase and dedicates
// two saved registers to the givs. Increasing the j loop's live values (or keeping pEntry and
// rowBase in saved registers the way retail does) is the one source-side lever left that could
// make loop.c decline the reduction while keeping the hoists retail does have. The goto-loop
// experiment below fails because it removes the hoists, not because the idea is wrong.
// Nothing else was tried this round: no spelling of the mults themselves is left (u16 j,
// s16/s32 rowStep and a named product local all contradict retail's `slt` test, `sh` home and
// `mult a1,s0` operand order), and the function is far below the 99% permuter exception.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/lib_gear/nonmatchings/main/main", func_801E1A14);
#else
void func_801E1A14(Temp9* pEntry, u16* pCur, s32 rowBase, s32 scale, s32 texX, s32 texY, s32 texZ,
    s32 numSections, s16 tileX, s16 tileY, s16 uSpan, s16 vSpan, s16 clutX, s16 clutY, u8 red0, u8 green0,
    u8 blue0, u8 red1, u8 green1, u8 blue1) {
    SVECTOR* pVectors;
    Temp9Point** pPoints;
    Temp9Point* pPointData;
    Temp9Point* pPoint;
    LibGearTrailSegment* pSegments;
    LibGearTrailSegment* pSeg;
    POLY_GT3* pPoly;
    u16* pCount;
    u16* pData;
    u8* pIndex;
    s16 pageX;
    s16 pageY;
    u16 tpage;
    u16 clut;
    u16 rowStep;
    s16 uStep;
    u16 nSegs;
    s32 nRaw;
    s32 uStart;
    s32 uEnd;
    s32 uRow;
    s32 nRow;
    s32 i;
    s32 j;
    s32 k;
    Temp9Section* pSection;

    pEntry->numVectors = *pCur++;
    pEntry->numSegments = *pCur++ << 1;
    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);

    pVectors = HeapAlloc(pEntry->numVectors * sizeof(SVECTOR), 0x0);
    if (pVectors == NULL) {
        pEntry->pVectors = NULL;
        return;
    }
    pEntry->pVectors = pVectors;

    for (i = 0; i < pEntry->numVectors; i++) {
        pVectors[i].vx = (*pCur++ + (s16)texX) * scale / 4096;
        pVectors[i].vy = (*pCur++ + (s16)texY) * scale / 4096;
        pVectors[i].vz = (*pCur++ + (s16)texZ) * scale / 4096;
    }

    nRaw = pCur[pEntry->numVectors];
    pEntry->numPoints = nRaw + pEntry->numVectors;

    pPoints = HeapAlloc(pEntry->numVectors * sizeof(Temp9Point*), 0x0);
    if (pPoints == NULL) {
        pEntry->pVectors = NULL;
        HeapFree(NULL);
        return;
    }
    pEntry->pPoints = pPoints;

    pData = pCur + pEntry->numVectors + 1;
    pIndex = (u8*)(pData + nRaw);
    pPointData = HeapAlloc(pEntry->numPoints * sizeof(Temp9Point), 0x0);
    if (pPointData == NULL) {
        HeapFree(NULL);
        pEntry->pVectors = NULL;
        HeapFree(pEntry->pPoints);
        HeapFree(pPointData);
        return;
    }

    pPoint = pPointData;
    pCount = pCur;
    for (i = 0; i < pEntry->numVectors; i++) {
        pPoints[i] = pPoint;
        for (j = 0; j < *pCount; j++) {
            pPoint->swingWeight = *pData++ * scale / 4096;
            pPoint->yOffset = *pIndex++ + rowBase;
            pPoint->x = pVectors[i].vx;
            pPoint->y = pVectors[i].vy;
            pPoint->z = pVectors[i].vz;
            pPoint++;
        }
        pPoint->swingWeight = 0;
        pPoint->yOffset = 0;
        pPoint->x = pVectors[i].vx;
        pPoint->y = pVectors[i].vy;
        pPoint->z = pVectors[i].vz;
        pPoint++;
        pCount++;
    }

    pSegments = HeapAlloc(pEntry->numSegments * sizeof(LibGearTrailSegment), 0x0);
    if (pSegments == NULL) {
        HeapFree(NULL);
        pEntry->pVectors = NULL;
        HeapFree(pEntry->pPoints);
        HeapFree(pPointData);
        return;
    }
    pEntry->pSegments = pSegments;

    pageX = tileX / 64 * 64;
    pageY = tileY / 256 * 256;
    tpage = GetTPage(0, 1, pageX, pageY);
    clut = GetClut(clutX, clutY);
    texX = (tileX - pageX) * 4;
    texY = tileY - pageY;
    uStep = uSpan / (pEntry->numVectors - 1);
    uStart = 0;
    uEnd = uStep;
    uRow = 0;
    pCount = pCur;
    pSeg = pSegments;
    for (i = 0; i < pEntry->numVectors - 1; i++) {
        nSegs = pCount[1];
        if (pCount[0] < nSegs) {
            nSegs = pCount[0];
        }
        rowStep = vSpan / nSegs;
        nRow = uRow;
        for (j = 0; j < nSegs; j++) {
            pSeg->unk0 = nRow;
            pSeg->unk4 = nRow + 1;
            pSeg->unk2 = nRow + *pCount + 1;
            for (k = 0; k < 2; k++) {
                pPoly = &pSeg->polys[k];
                SetPolyGT3(pPoly);
                pPoly->tpage = tpage;
                pPoly->u0 = texX + uStart;
                pPoly->v0 = texY + rowStep * j;
                pPoly->clut = clut;
                pPoly->v1 = texY + rowStep * j;
                pPoly->u2 = texX + uStart;
                pPoly->u1 = texX + uEnd;
                pPoly->v2 = texY + rowStep * (j + 1);
            }
            pSeg++;
            pSeg->unk0 = nRow + *pCount + 1;
            pSeg->unk4 = nRow + 1;
            pSeg->unk2 = nRow + *pCount + 2;
            for (k = 0; k < 2; k++) {
                pPoly = &pSeg->polys[k];
                SetPolyGT3(pPoly);
                pPoly->tpage = tpage;
                pPoly->u0 = texX + uEnd;
                pPoly->u1 = texX + uEnd;
                pPoly->clut = clut;
                pPoly->u2 = texX + uStart;
                pPoly->v0 = texY + rowStep * j;
                pPoly->v1 = texY + rowStep * (j + 1);
                pPoly->v2 = texY + rowStep * (j + 1);
            }
            pSeg++;
            nRow++;
        }
        uStart += uStep;
        uEnd += uStep;
        uRow += pCount[0] + 1;
        pCount++;
    }

    pEntry->red0 = red0;
    pEntry->green0 = green0;
    pEntry->blue0 = blue0;
    pEntry->red1 = red1;
    pEntry->green1 = green1;
    pEntry->blue1 = blue1;
    pEntry->numSections = numSections;
    if (pEntry->numSections > 0) {
        pSection = HeapAlloc(pEntry->numSections * sizeof(Temp9Section), 0x0);

        if (pSection == NULL) {
            pEntry->numSections = 0;
        }
        if (pEntry->numSections > 0) {
            pEntry->pSections = pSection;
            for (i = 0; i < pEntry->numSections; i++) {
                pSection[i].vector.vx = 0;
                pSection[i].vector.vy = 0;
                pSection[i].vector.vz = 0;
                pSection[i].vector.pad = 0;
                pSection[i].x = 0;
                pSection[i].y = 0;
                pSection[i].z = 0;
                pSection[i].radius = 0;
            }
        }
    } else {
        pEntry->pSections = NULL;
    }
}
#endif






INCLUDE_ASM("asm/lib_gear/nonmatchings/main/main", func_801E22F8);

void LibGearFreeModelEntry(Temp9* pEntry) {
    if (pEntry->pVectors != NULL) {
        HeapFree(pEntry->pVectors);
        HeapFree(pEntry->pPoints[0]);
        HeapFree(pEntry->pPoints);
        HeapFree(pEntry->pSegments);

        if (pEntry->pSections != NULL) {
            HeapFree(pEntry->pSections);
        }

        pEntry->pVectors = NULL;
    }
}

s16 (*LibGearGetInterpolationFunc(s32 type))(s16, s16, s16) {
    switch (type) {
        case LIBGEAR_INTERPOLATE_RISE:
            return LibGearInterpolateRise;
        case LIBGEAR_INTERPOLATE_FALL:
            return LibGearInterpolateFall;
        case LIBGEAR_INTERPOLATE_FALL_CLAMPED:
            return LibGearInterpolateFallClamped;
        default:
            return LibGearInterpolateSine;
    }
}

// objdiff 94.87% (best), 39 insns / 156 bytes - retail length, instruction multiset and
// store order all exact. The ONE delta is the -1 constant's slot: retail has
// li v1,-1 at insn 0 and its first user sh v1,0x98 at insn 14. Store order
// equals source order in every measured shape, so with frame = negOne first the
// li is at 0 and the store sinks to 8 (this body, 94.87); with the store in
// retail's place (10th statement) the store is at 14 but the li is hoisted only
// to 6 (74.36). sched2 couples the constant load with the store's sink, so
// (li@0, store@14) is out of reach. Screened: 2.6.0 and 2.7.2-cdk identical -
// not a compiler question. Permuter: 783 iterations, NONE (round 62).
// Rounds 370/451: negOne = -1 as a statement, one = 1 moved to the 0x39 store
// position, three bare -1 literals, volatile barriers on objectType /
// parentModelSlot, 6th-statement position (5, 9) - all no better.
// Round 466: un-parked and re-measured. Retail's store order with the
// DECLARATION INITIALISER form re-measures at 74.36 (li@6): gcc folds the local
// into its first use, so the load is never emitted at the declaration.
// register s16 on both locals: byte-identical output. 94.87 stands as the best.
// objdiff 94.87%, confirmed round 479 re-measure: 156 bytes / 39 insns = retail's exact size with ONE displaced instruction (sh v1,152 at slot 8 vs retail 14); li v1,-1 is at slot 0 as retail. Levers h-no-way-to-home-a and h-constant-home-hoist-is-capped-at-nine-insns cover it: the -1 home's hoist is capped at ~9 insns, retail's own store slot gives li@5/74.36, the front slot sinks the store to 8/94.87, a duplicate early store is wrong code and still 97.44. Not a preset (2.6.0/2.7.2/cdk swept), permuter 783 iters NONE (round 62).
// Round 492 re-measured 94.87 from the parked body and added two negatives: swapping the
// negOne/one declaration order is byte-identical (94.87), and writing 'pModel->unk1E = negOne;'
// FIRST (so the -1 home is created ahead of the 0x3C/0x5C/0x39 triplet) gives li@0 but puts the
// 0x1E store at slot 8 as well - two displaced stores, and sched2 does not sink that store into
// the jr delay slot. Retail's (li@0, sh 0x98@14) stays out of reach.
// Round 556 re-measured 94.87% / 156 bytes / 39 insns (retail's exact size, ONE displaced store).
// Round 605 re-measure: unparked, full diff read - 94.87% / 156 bytes / 39 vs 39 insns, ONE displaced insn
// (sh v1,152 at slot 8 here, slot 14 in retail). Constant homes li v1,-1@0 and li v0,1@7 are already retail's
// slots; only the 0x98 store's sink differs. Sibling func_800AA898 (battle/main/misc24) is the same 39 insns on
// the same 94.87 wall from the other binary. Levers name it (h-no-way-to-home-a, h-constant-home-hoist capped at 9);
// not reparked differently - no new spelling attempted, the front position and the swept source positions 0..10 stand.
// Round 631 re-measured 94.87% / 156 bytes / 39 insns from the parked body (li v1,-1@0 already retail's slot, only
// sh v1,152 at 8 vs retail 14) and closed two more doors on the def/store coupling, both 74.36 with the store at
// retail's slot 14 and the li at 5: (a) a volatile destination cast - '*(volatile s16*)&pModel->frame = negOne;'
// written as the 10th statement - PINS the store at slot 14 (proving the store position is reachable and the
// residual is purely the def's home, not the store's source slot), and the load still stops at 5; (b) three
// single-use locals, one per -1 store (s16 stoppedFrame/stoppedMask/stoppedUnk1E = -1), are cse-merged into ONE
// def exactly like the shared local, so the 'one' single-use constant's 24-insn hoist (li v0,1@7, use@31) does not
// transfer to the -1: cse keeps one register for the three stores and sched2 homes it at ~9 below the first.
// objdiff 94.87%, re-measured round 664: 156 bytes / 39 insns = retail's exact size, ONE displaced store
// (sh v1,152 at slot 8 here, slot 14 in retail). Constant homes li v1,-1@0 and li v0,1@7 are already retail's
// slots (retail keeps the -1 store after the 12th statement, so its home is a block-head RTL position, not a
// hoist). Levers c-displaced-li-inside and h-constant-home-hoist-is-capped-at-nine-insns both name this exact
// function and conclude: a pure-initialiser's shared -1 home is not reachable from statement position - park.
// Prior rounds, all measured, do not repeat: 11 source slots for the 0x98 store (front 94.87 / retail's own 74.36 /
// best 97.44 for a duplicate early store, which is wrong code); declaration-initialiser form 74.36; s32 vs s16
// locals byte-identical; three single-use -1 locals cse-merged to one def; volatile destination cast pins the store
// at 14 but leaves the home at 5 (round 631); 4 presets (2.6.0, 2.7.2, 2.7.2-cdk, -O1 sweep) swept; permuter 783
// iters NONE (round 62).
// Round 684: re-measured live, 94.87% / 156 bytes / 39 insns and the WHOLE diff is 2 lines (our li v1,-1 at slot 0 is retail's; only sh v1,0x98 sits at 8 and retail has 14). THREE new measurements, the first is new evidence about the retail source: (a) with 'pModel->frame = negOne;' written as statement 11 (retail's store order) AND a probe duplicate 'pModel->animationBitMask = negOne;' as statement 1, the compile emits li v1,-1 at slot 0, sh v1,0x98 at slot 14 and sh v1,0x3A at slot 19 - retail's exact three -1 store slots AND its exact constant home - at 97.44% / 160 bytes / 40 insns, where the ONE residual is the extra statement-1 store. So the retail source really did have the frame store as its 11th statement and its -1 home is a BLOCK-HEAD constant materialisation that emits no store, which is the reason no honest source form reaches it (an honest form either sinks the def to its first use or needs a store retail does not have). (b) the retail-store-order body without the duplicate ('frame = negOne' 11th) is 74.36% / 156 / 39 with li v1,-1 at slot 6, interleaved between the 3rd and 4th li v0 - and the PRESET SCREEN IS NOW DONE ON THAT BODY TOO: gcc-2.7.2-cdk 74.36 (identical), gcc-2.7.2 74.36 (identical), gcc-2.7.2-cdk -O3 does not compile the unit. Prior screens were only on the frame-first body. (c) 's16 negOne;' plus a separate 'negOne = -1;' statement first, on the retail-order body, is byte-identical to the declaration-initialiser form (74.36, li at 6) - the assignment sinks to the first use like the initialiser does.
// ROUND 744: un-parked and re-measured live, 94.87% / 156 bytes / 39 insns, identical residual (sh v1,152 at slot 8 vs retail 14); the whole diff is that ONE row plus the line pairing it. Lever h-constant-home-hoist-is-capped-at-nine-insns names it and round 688 measured every surviving -1 store shape, so the park stands: retail's -1 home at slot 0 with a first use at slot 14 is an RTL block-head constant that no source position reaches (a first-written store homes it at 0 but lands itself at slot 8, where retail has 'sw a2,8(a0)').
// ROUND 724: un-parked and re-measured live at 94.87% / 156 bytes / 39 insns = retail's EXACT size, ONE displaced instruction: sh v1,152 is slot 8 here, slot 14 in retail; the constant homes li v1,-1@0 and li v0,1@7 are already retail's slots and the other two -1 stores (0x3A@19, 0x1E in the jr delay slot) match. Lever h-constant-home-hoist-is-capped-at-nine-insns and c-displaced-li-inside name this exact function and both conclude park; round 688's shape (c) reached retail's three -1 rows only by keeping a first-written store at slot 8, and (d) the honest four-slot body at 97.44 / 160 / 40 is 4 bytes over retail. No new spelling attempted this round; the wall stands.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/lib_gear/nonmatchings/main/main", func_801E3534);
#else
void func_801E3534(Model* pModel, s32 arg1, u32 arg2, u32 arg3) {
    s16 negOne = -1;
    s16 one = 1;

    pModel->frame = negOne;
    pModel->objectType = 0xFFFF;
    pModel->parentModelSlot = 0xFF;
    pModel->depthShade = 0x6B;
    pModel->pAnimTable = (u32*)arg2;
    pModel->pSecondaryWad = 0;
    pModel->animValue = 0;
    pModel->pEntryTableLow = (Temp7**)arg3;
    pModel->pEntryTableHigh = NULL;
    pModel->commandCount = 0;
    pModel->sourceModelSlot = 0;
    pModel->unk35 = 0;
    pModel->useScaledMatrices = 0;
    pModel->isBusy = 0;
    pModel->animationBitMask = negOne;
    pModel->rotOffset[0] = 0;
    pModel->rotOffset[1] = 0;
    pModel->rotOffset[2] = 0;
    pModel->rotStep[0] = 0;
    pModel->rotStep[1] = 0;
    pModel->rotStep[2] = 0;
    pModel->posOffset[0] = 0;
    pModel->posOffset[1] = 0;
    pModel->posOffset[2] = 0;
    pModel->posStep[0] = 0;
    pModel->posStep[1] = 0;
    pModel->posStep[2] = 0;
    pModel->posX = 0;
    pModel->posY = 0;
    pModel->posZ = 0;
    pModel->moveDistance = one;
    pModel->skipGroundSnap = 0;
    pModel->groundTriangleIndex = negOne;
}
#endif









void LibGearSetAnimation(Model* pModel, Model* pSource, s32 arg2, s32 arg3) {
    if ((pModel != NULL) && (pSource != NULL)) {
        if (pModel->commandCount != 0) {
            if (pModel->commandCount < LIBGEAR_MODEL_COMMAND_QUEUE_MAX) {
                pModel->commandCount++;
            }

            pModel->commands[pModel->commandCount] = pSource->modelSlot;
            pModel->commandArgs[pModel->commandCount] = arg3;
        } else {
            if (arg3 < LIBGEAR_ANIM_ID_WAD_BASE) {
                pModel->animValue = pSource->pAnimTable[arg3];
            } else {
                pModel->animValue = ((u32*)pSource->pSecondaryWad->pPixels)[arg3 - LIBGEAR_ANIM_WAD_INDEX_OFFSET];
            }

            pModel->repeatCount = 0;
            pModel->frameTimer = 0;
            pModel->pWaitScript = 0;
            pModel->pGroundScript = 0;
            pModel->pArrivalScript = 0;
            pModel->modelBitMask = g_LibGearModelBitMask;
            pModel->isModelLoading = 0;
            func_801E39F0(pModel, arg2, -1, 1, 0);
        }
    }
}

s32 LibGearStepModelAnimation(Model* pModel, s32 arg1, s32 count, s32 arg3, s32 arg4) {
    int i;
    s32 result;

    if (pModel->pMesh != NULL) {
        result = 0;

        if (pModel->doUpdate) {
            LibGearApplyGroundHeight(pModel);

            if (pModel->useScaledMatrices) {
                LibGearComputeScaledJointMatrices(pModel->pSkeleton, pModel->scale);
            } else {
                LibGearComputeJointMatrices(pModel->pSkeleton, pModel->scale);
            }

            for (i = 0; i < count; i++) {
                result |= func_801DDBF8(arg1, pModel->pSkeleton, pModel->objectType, pModel->scale);
                func_801E5D44(pModel, arg1, arg3);
            }
        }

        func_801E39F0(pModel, arg1, result, count, arg4);
    }

    return result;
}

void LibGearUpdateModelAttachment(Model* pModel) {
    MATRIX* pMatrix = (MATRIX*)PSX_SCRATCH;
    SVECTOR vec;

    if (g_LibGearModels[pModel->parentModelSlot] != NULL) {
        if (!(pModel->flags & LIBGEAR_MODEL_FLAG_OWN_UPDATE)) {
            pModel->doUpdate = g_LibGearModels[pModel->parentModelSlot]->doUpdate;
        }

        if (pModel->doUpdate == 0) {
            return;
        }

        if (pModel->isAttached != 0) {
            if (pModel->parentJointIndex != 0) {
                MulMatrix0(
                    &g_LibGearModels[pModel->parentModelSlot]->pSkeleton[0].globalTransform,
                    &g_LibGearModels[pModel->parentModelSlot]->pSkeleton[pModel->parentJointIndex].globalTransform,
                    (MATRIX*)PSX_SCRATCH
                );
            } else {
                pMatrix = &g_LibGearModels[pModel->parentModelSlot]->pSkeleton[0].globalTransform;
            }

            MulMatrix2(pMatrix, &pModel->pSkeleton[0].localTransform);
            MulMatrix2(pMatrix, &pModel->pSkeleton[0].globalTransform);
        }

        if (pModel->parentJointIndex != 0) {
            CompMatrix(
                &g_LibGearModels[pModel->parentModelSlot]->pSkeleton[0].localTransform,
                &g_LibGearModels[pModel->parentModelSlot]->pSkeleton[pModel->parentJointIndex].globalTransform,
                pMatrix
            );
        } else {
            pMatrix = &g_LibGearModels[pModel->parentModelSlot]->pSkeleton[0].localTransform;
        }

        SetRotMatrix(pMatrix);
        SetTransMatrix(pMatrix);

        vec.vx = pModel->attachOffsetX;
        vec.vy = pModel->attachOffsetY;
        vec.vz = pModel->attachOffsetZ;

        gte_ldv0(&vec);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(&pModel->pSkeleton[0].localTransform.t[0]);
        gte_stlvnl(&pModel->pSkeleton[0].translation.x);
    } else {
        pModel->parentModelSlot = LIBGEAR_MODEL_SLOT_NONE;
    }
}

int LibGearGetModelDistance(Model* pModel);
void func_801E63A8(Model* pModel);
void LibGearStopAnimationScript(Model* pModel);
void LibGearPlayAnimationScript(Model* pModel, Temp7* pEntry, s32 arg2);
int LibGearResolveModelSlot(Model* pModel, int type, s16* pMask);
void* LibGearGetAnimationEntry(Model* pModel, u8 index, s32* pFlags);
void LibGearAllocateColorEntries(Model* pModel);
void LibGearFreeJointAndChildren(Temp4* pList, s32 jointIndex, ModelJoint* pSkeleton, ModelJoint* pTargetSkeleton);
void LibGearTransferJointRenderFlags(ModelJoint* pSkeleton, ModelJoint* pTargetSkeleton);
void LibGearFreeModel(s32 modelIndex);
void LibGearQueueJointTransformCommand(Model* pModel, Temp4* pList, ModelJoint* pJoint, u8 flags,
                   u8 arg4, u8 arg5, u8 arg6, s16 posX, s16 posY, s16 posZ,
                   s16 offX, s16 offY, s16 offZ, s16 arg13);
void LibGearSetJointFlag(Model* pModel, ModelJoint* pJoint, s32 flags);
s16 LibGearComputeSignedAngle(VECTOR* pNormal, VECTOR* pVec0, VECTOR* pVec1, s32 divisor);
void LibGearMoveJointToPoint(Temp4* pList, ModelJoint* pJoint, s32 arg2, s32 arg3, s32 arg4, s32 arg5, s32 x, s32 y, s32 z);
s32 LibGearGetSoundBankId(Model* pModel, s32 type);
void LibGearSetJointRotation(Temp4* pList, ModelJoint* pJoint, s32 numFrames, s32 x, s32 y, s32 z);
int LibGearGetModelWidth(int modelIndex);
void LibGearSetJointTransform(Model* pModel, ModelJoint* pJoint, u8 flags, s16 x, s16 y, s16 z);

// The two keyframe starters take their last argument as a one-byte struct, which the
// call sites pass as a plain word: they are called through an unprototyped pointer.
s32 func_801DF0B4(Temp4* pList, ModelJoint* pSkeleton, KeyframeBlock* pBlock, s32 numFrames,
                  s32 absolute, s32 unk6, JointObjectTypeArg typeArg);
s32 func_801DF7F4(Temp4* pList, ModelJoint* pSkeleton, u16* pFrame, s32 flags, JointObjectTypeArg typeArg);

// The model animation script interpreter: resumes the script whose condition was met, then
// runs opcodes until one has to wait. A cut-down copy of battle's func_800AAD54; opcodes that
// only make sense there are kept as empty cases.
void func_801E39F0(Model* pModel, Temp4* pPool, s32 result, s32 frames, s32 steps) {
    VECTOR moved;
    SVECTOR offset;
    s32 i;
    s16 param;
    Model* pSelf;
    s32 isRunning;
    s32 tickState;
    s16* pScript;
    s16* pStart;
    Temp7* pEntry;
    u8 opcode;
    u8 arg;
    u8 low;
    u8 high;
    u8 low2;
    u8 high2;
    // Never used. Their count matters: gcc 2.6.0's cse hashes pseudo register numbers, and
    // with any other count case 0x5B extends `arg` twice.
    s32 unused0;
    s32 unused1;
    s32 unused2;
    s32 unused3;
    if (frames == 0 || pModel->animValue == 0) {
        return;
    }
    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);
    tickState = 0;
    pSelf = pModel;
    for (i = 0; i < frames; i++) {
        pModel->rotOffset[0] += pModel->rotStep[0];
        pModel->rotOffset[1] += pModel->rotStep[1];
        pModel->rotOffset[2] += pModel->rotStep[2];
        pModel->posOffset[0] += pModel->posStep[0];
        pModel->posOffset[1] += pModel->posStep[1];
        pModel->posOffset[2] += pModel->posStep[2];
        pModel->pSkeleton->rotation.vx += (s16)pModel->rotOffset[0] >> 3;
        pModel->pSkeleton->rotation.vy += (s16)pModel->rotOffset[1] >> 3;
        pModel->pSkeleton->rotation.vz += (s16)pModel->rotOffset[2] >> 3;
        offset.vx = pModel->posOffset[0] * pModel->pSkeleton->scale.vx >> 12;
        offset.vy = pModel->posOffset[1] * pModel->pSkeleton->scale.vy >> 12;
        offset.vz = pModel->posOffset[2] * pModel->pSkeleton->scale.vz >> 12;
        ApplyMatrix(&pModel->pSkeleton->globalTransform, &offset, &moved);
        pModel->pSkeleton->translation.x += pModel->scale * moved.vx >> 12;
        pModel->pSkeleton->translation.y += pModel->scale * moved.vy >> 12;
        pModel->pSkeleton->translation.z += pModel->scale * moved.vz >> 12;
    }
    isRunning = TRUE;
    pScript = (s16*)pModel->animValue;
    if (pModel->pArrivalScript != 0 && LibGearGetModelDistance(pModel) <= pModel->arrivalDistance) {
        pScript = (s16*)pModel->pArrivalScript;
        pModel->pArrivalScript = 0;
        goto resume;
    }
    if (pModel->pGroundScript != 0) {
        VECTOR groundHit;
        SVECTOR ground;

        ground.vx = pModel->pSkeleton->translation.x;
        ground.vy = 0;
        ground.vz = pModel->pSkeleton->translation.z;
        ground.vy = pModel->ground;
        if (ground.vy < pModel->pSkeleton->translation.y) {
            pModel->pSkeleton->translation.y = ground.vy;
            pScript = (s16*)pModel->pGroundScript;
            pModel->pGroundScript = 0;
            goto resume;
        }
    }
    if (pModel->pWaitScript != 0) {
        pModel->waitTimer += frames;
        if (pModel->waitTimer >= pModel->waitFrames) {
            pScript = (s16*)pModel->pWaitScript;
            pModel->pWaitScript = 0;
        }
    }
resume:
    if (pModel->sourceModelSlot != 0) {
        func_801E63A8(pModel);
    }
    while (isRunning) {
        pStart = pScript;
        param = *pScript++;
        opcode = param;
        arg = param >> 8;
        switch (opcode) {
        case 0x00:
            pScript = pStart;
            isRunning = FALSE;
            break;
        case 0x01:
            if (result != -1) {
                param = *pScript++;
                pModel->frameTimer += frames;
                if (pModel->frameTimer < param) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    pModel->frameTimer = 0;
                    frames = 0;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x02:
            tickState = 1;
            break;
        case 0x03:
            tickState = 1;
            break;
        case 0x04:
        case 0x05:
        case 0x06:
        case 0x07:
            break;
        case 0x08:
            LibGearReleaseSkeletonObjects(pPool, pModel->pSkeleton);
            LibGearStopAnimationScript(pModel);
            break;
        case 0x09:
            break;
        case 0x0A:
            LibGearReleaseJointObjects(pPool, pModel->pSkeleton, arg, 7);
            break;
        case 0x0B: {
            ModelJoint* pJoint = pModel->pSkeleton;
            s32 count;
            s32 n;

            LibGearReleaseSkeletonObjects(pPool, pJoint);
            count = pJoint->numChildren - 1;
            for (n = 0; n < count; n++) {
                pJoint++;
                pJoint->rotation.vx = 0;
                pJoint->rotation.vy = 0;
                pJoint->rotation.vz = 0;
                pJoint->translation.x = 0;
                pJoint->translation.y = 0;
                pJoint->translation.z = 0;
                pJoint->doTransform = 1;
                pJoint->doRotate = 1;
            }
            break;
        }
        case 0x0C:
            pModel->rotOffset[0] = 0;
            pModel->rotOffset[1] = 0;
            pModel->rotOffset[2] = 0;
            pModel->rotStep[0] = 0;
            pModel->rotStep[1] = 0;
            pModel->rotStep[2] = 0;
            pModel->posOffset[0] = 0;
            pModel->posOffset[1] = 0;
            pModel->posOffset[2] = 0;
            pModel->posStep[0] = 0;
            pModel->posStep[1] = 0;
            pModel->posStep[2] = 0;
            break;
        case 0x0D:
            LibGearReleaseJointObjects(pPool, pModel->pSkeleton, arg, 1);
            break;
        case 0x0E:
            LibGearReleaseJointObjects(pPool, pModel->pSkeleton, arg, 2);
            break;
        case 0x0F:
            break;
        case 0x10: {
            Temp7* pEntry = LibGearGetAnimationEntry(pModel, arg, &i);

            LibGearApplyKeyframeFrame(pModel->pSkeleton, pEntry);
            break;
        }
        case 0x11:
            pEntry = LibGearGetAnimationEntry(pModel, arg, &i);
            param = *pScript++;
            if (i == 0) {
                u8 flags = param >> 8;

                ((s32 (*)())func_801DF7F4)(pPool, pModel->pSkeleton, pEntry, flags, (u8)param);
                result = -1;
                pModel->moveDistance = abs(pEntry->moveDistance * (pModel->scale * pModel->pSkeleton->scale.vz >> 12) >> 12);
                LibGearPlayAnimationScript(pModel, pEntry, flags);
            }
            break;
        case 0x12:
            break;
        case 0x13:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            low2 = (u8)param;
            high2 = param >> 8;
            pEntry = LibGearGetAnimationEntry(pModel, low, &i);
            if (g_LibGearDirectKeyframes) {
                LibGearApplyKeyframeFrame(pModel->pSkeleton, pEntry);
            } else {
                ((s32 (*)())func_801DF0B4)(pPool, pModel->pSkeleton, pEntry, high2, arg, low2, high);
            }
            result = -1;
            LibGearStopAnimationScript(pModel);
            break;
        case 0x14: {
            u8 sourceId;

            param = *pScript++;
            sourceId = param;
            high = param >> 8;
            high2 = LibGearResolveModelSlot(pModel, sourceId, &param);
            LibGearResolveModelSlot(pModel, arg, &param);
            low2 = pModel->commandCount;
            if (arg == 0xFD) {
                pModel->commandCount = 0;
            }
            for (i = 0; i < 8; i++) {
                if ((param >> i) & 1) {
                    if (sourceId == 0xFF) {
                        LibGearSetAnimation(g_LibGearModels[i], g_LibGearModels[i], pPool, high);
                    } else {
                        LibGearSetAnimation(g_LibGearModels[i], g_LibGearModels[high2], pPool, high);
                    }
                }
            }
            pModel->commandCount = low2;
            if (arg == 0xFD) {
                return;
            }
            break;
        }
        case 0x15: {
            Model* pNew;
            ModelJoint* pNewSkeleton;

            param = *pScript++;
            for (i = 8; i < 10; i++) {
                if (g_LibGearModels[i] == NULL) {
                    pNew = HeapAlloc(sizeof(Model), 1);
                    break;
                }
            }
            *pNew = *pModel;
            g_LibGearModels[i] = pNew;
            pNew->frame = -1;
            pNew->objectType = 0xFFFF;
            pNew->parentModelSlot = LIBGEAR_MODEL_SLOT_NONE;
            pNew->frameTimer = 0;
            pNew->sourceModelSlot = 0;
            pNew->textureOffsetX = -1;
            pNew->hasSedsEntry = 0;
            pNew->pModelFile = 0;
            pNew->pModelSource = 0;
            pNew->depthShade = 0x6B;
            pNew->animValue = 0;
            pNew->linkedModelSlot = pModel->modelSlot;
            pNew->modelSlot = i;
            pNew->numModelListEntries = 0;
            pNew->numTextures = 0;
            LibGearAllocateColorEntries(pNew);
            pNewSkeleton = HeapAlloc(pModel->pSkeleton->numChildren * sizeof(ModelJoint), 1);
            pNew->pSkeleton = pNewSkeleton;
            for (i = 0; i < pModel->pSkeleton->numChildren; i++) {
                pNewSkeleton[i] = pModel->pSkeleton[i];
                if (pModel->pSkeleton[i].pParent != NULL) {
                    pNewSkeleton[i].pParent =
                        &pNewSkeleton[((u32)pModel->pSkeleton[i].pParent - (u32)pModel->pSkeleton) / sizeof(ModelJoint)];
                }
                pNewSkeleton[i].doRender = 0;
                pNewSkeleton[i].pRotationObject = NULL;
                pNewSkeleton[i].pTranslationObject = NULL;
            }
            LibGearFreeJointAndChildren(pPool, param, pModel->pSkeleton, pNewSkeleton);
            if (arg != 0xFF) {
                LibGearSetAnimation(pNew, pNew, pPool, arg);
            }
            break;
        }
        case 0x16:
            LibGearTransferJointRenderFlags(pModel->pSkeleton, g_LibGearModels[pModel->linkedModelSlot]->pSkeleton);
            LibGearFreeModel(pModel->modelSlot);
            if (arg != 0xFF) {
                LibGearSetAnimation(g_LibGearModels[pModel->linkedModelSlot],
                                    g_LibGearModels[pModel->linkedModelSlot], pPool, arg);
            }
            return;
        case 0x17:
            LibGearFreeModel(pModel->modelSlot);
            return;
        case 0x18: {
            Temp7* pEntry = LibGearGetAnimationEntry(pModel, arg, &i);

            LibGearPlayAnimationScript(pModel, pEntry, *pScript++);
            break;
        }
        case 0x19:
            LibGearStopAnimationScript(pModel);
            break;
        case 0x1A: {
            RECT rect;
            s16 x;
            s16 y;
            s16 width;

            rect.x = *pScript++;
            rect.y = *pScript++;
            x = *pScript++;
            y = *pScript++;
            width = *pScript++;
            rect.w = (width + 1) / 2 * 2;
            rect.h = *pScript++;
            if (arg & 1) {
                if (pModel->textureOffsetX < 0) {
                    break;
                }
                rect.x += pModel->textureOffsetX;
                rect.y += pModel->textureOffsetY;
                x += pModel->textureOffsetX;
                y += pModel->textureOffsetY;
            }
            MoveImage(&rect, x, y);
            break;
        }
        case 0x1B:
        case 0x1C:
            break;
        case 0x1D:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            LibGearQueueJointTransformCommand(pModel, pPool, &pModel->pSkeleton[arg], low, high, (u8)param, param >> 8,
                                              *pScript++, *pScript++, *pScript++, *pScript++, *pScript++, *pScript++,
                                              *pScript++);
            result = -1;
            break;
        case 0x1E:
            pModel->useScaledMatrices = arg;
            break;
        case 0x1F: {
            Model* pOther = g_LibGearModels[(u8)LibGearResolveModelSlot(pSelf, arg, &param)];

            if (pOther != NULL) {
                pModel = pOther;
            }
            break;
        }
        case 0x20:
            if (result != -1) {
                if (result & LIBGEAR_JOINT_UPDATE_ADVANCED_ANY) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x21:
            pModel->objectType = arg;
            if (result != -1) {
                if (result & LIBGEAR_JOINT_UPDATE_ADVANCED) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x22:
            if (result != -1) {
                param = *pScript++;
                if (arg == 0xFF) {
                    if (!(result & LIBGEAR_JOINT_UPDATE_LOOPED_ANY)) {
                        pScript = pStart;
                        isRunning = FALSE;
                    } else {
                        pModel->repeatCount++;
                        if (pModel->repeatCount < param) {
                            pScript = pStart;
                            isRunning = FALSE;
                        } else {
                            pModel->repeatCount = 0;
                        }
                    }
                } else {
                    pModel->objectType = arg;
                    if (!(result & LIBGEAR_JOINT_UPDATE_LOOPED)) {
                        pScript = pStart;
                        isRunning = FALSE;
                    } else {
                        pModel->repeatCount++;
                        if (pModel->repeatCount < param) {
                            pScript = pStart;
                            isRunning = FALSE;
                        } else {
                            pModel->repeatCount = 0;
                        }
                    }
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x23:
            LibGearSetJointFlag(pModel, &pModel->pSkeleton[*pScript++], arg);
            break;
        case 0x24:
            if (pModel != NULL) {
                pModel->doUpdate = arg & 1;
            }
            break;
        case 0x25: {
            VECTOR delta;
            MATRIX identity;
            VECTOR axisX;
            VECTOR axisY;
            VECTOR axisZ;
            s16 axis[3];

            u16 x;
            u16 y;
            u16 z;

            param = *pScript++;
            high = param >> 8;
            LibGearResolveModelSlot(pModel, (u8)param, &param);
            x = *pScript++;
            y = *pScript++;
            z = *pScript++;
            for (i = 0; i < 8; i++) {
                if (((param >> i) & 1) && g_LibGearModels[i] != NULL) {
                    g_LibGearModels[i]->parentJointIndex = high;
                    g_LibGearModels[i]->parentModelSlot = pModel->modelSlot;
                    g_LibGearModels[i]->isAttached = arg & 2;
                    g_LibGearModels[i]->skipGroundSnap = 1;
                    if (arg & 1) {
                        ModelJoint* pJoint = &pModel->pSkeleton[high];

                        SetRotMatrix(&pJoint->globalTransform);
                        identity.t[0] = 0;
                        identity.t[1] = 0;
                        identity.t[2] = 0;
                        SetTransMatrix(&identity);
                        axis[0] = 0x1000;
                        axis[1] = 0;
                        axis[2] = 0;
                        gte_ldv0(axis);
                        gte_mvmva(1, 0, 0, 0, 0);
                        gte_stlvnl(&axisX);
                        axis[0] = 0;
                        axis[1] = 0x1000;
                        gte_ldv0(axis);
                        gte_mvmva(1, 0, 0, 0, 0);
                        gte_stlvnl(&axisY);
                        axis[1] = 0;
                        axis[2] = 0x1000;
                        gte_ldv0(axis);
                        gte_mvmva(1, 0, 0, 0, 0);
                        gte_stlvnl(&axisZ);
                        delta.vx = g_LibGearModels[i]->pSkeleton->translation.x - pJoint->globalTransform.t[0];
                        delta.vy = g_LibGearModels[i]->pSkeleton->translation.y - pJoint->globalTransform.t[1];
                        delta.vz = g_LibGearModels[i]->pSkeleton->translation.z - pJoint->globalTransform.t[2];
                        g_LibGearModels[i]->attachOffsetX =
                            LibGearComputeSignedAngle(&delta, &axisY, &axisZ, pModel->scale);
                        g_LibGearModels[i]->attachOffsetY =
                            LibGearComputeSignedAngle(&delta, &axisZ, &axisX, pModel->scale);
                        g_LibGearModels[i]->attachOffsetZ =
                            LibGearComputeSignedAngle(&delta, &axisX, &axisY, pModel->scale);
                    } else {
                        g_LibGearModels[i]->attachOffsetX = x;
                        g_LibGearModels[i]->attachOffsetY = y;
                        g_LibGearModels[i]->attachOffsetZ = z;
                    }
                }
            }
            break;
        }
        case 0x26:
            LibGearResolveModelSlot(pModel, arg, &param);
            for (i = 0; i < 8; i++) {
                // No braces: their block note alone makes loop.c hoist the 0xFF out of the main loop
                if (((param >> i) & 1) && g_LibGearModels[i] != NULL)
                    g_LibGearModels[i]->parentModelSlot = LIBGEAR_MODEL_SLOT_NONE;
            }
            break;
        case 0x27:
            if (pModel->useScaledMatrices != 0) {
                LibGearComputeScaledJointMatrices(pModel->pSkeleton, pModel->scale);
            } else {
                LibGearComputeJointMatrices(pModel->pSkeleton, pModel->scale);
            }
            break;
        case 0x28:
        case 0x29: {
            s32 distance = LibGearGetModelDistance(pModel);
            s32 hasReached;
            ModelJoint* pJoint;

            if (pModel->moveDistance == 0) {
                pModel->moveDistance = 1;
            }
            distance /= pModel->moveDistance;
            param = *pScript++;
            high = param >> 8;
            hasReached = FALSE;
            pJoint = &pModel->pSkeleton[(u8)param];
            if (pJoint->pRotationObject != NULL) {
                if (pJoint->pRotationObject->curFrame == high) {
                    hasReached = TRUE;
                }
            } else if (pJoint->pTranslationObject != NULL && pJoint->pTranslationObject->curFrame == high) {
                hasReached = TRUE;
            }
            if (hasReached) {
                if (opcode == 0x28) {
                    if (distance >= arg) {
                        pScript = pStart;
                        isRunning = FALSE;
                    }
                } else if (distance < arg) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        }
        case 0x2A:
            if (LibGearGetModelDistance(pModel) >= pModel->moveDistance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x2B:
            if (LibGearGetModelDistance(pModel) <= pModel->moveDistance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x2C:
        case 0x2D:
            break;
        case 0x2E:
            pModel->arrivalDistance = pModel->moveDistance;
            param = *pScript++;
            if (arg != 0) {
                pModel->pArrivalScript = (s32)pStart + param;
            } else {
                pModel->pArrivalScript = 0;
            }
            break;
        case 0x2F:
            break;
        case 0x30:
            *pScript++ = 0;
            break;
        case 0x31: {
            s16* pLoop;

            param = *pScript++;
            pLoop = (s16*)((s32)pStart + param);
            param = *pLoop++;
            high = param >> 8;
            param = *pLoop + 1;
            *pLoop++ = param;
            if (param < high) {
                pScript = pLoop;
            }
            break;
        }
        case 0x32:
            param = *pScript;
            pScript = (s16*)((s32)pStart + param);
            break;
        case 0x35:
            param = *pScript++;
            if (rand() >= 0x4000) {
                pScript = (s16*)((s32)pStart + param);
            }
            break;
        case 0x36:
            pModel->waitTimer = 0;
            pModel->waitFrames = *pScript++;
            param = *pScript++;
            if (arg != 0) {
                pModel->pWaitScript = (s32)pStart + param;
            } else {
                pModel->pWaitScript = 0;
            }
            break;
        case 0x37:
            param = *pScript++;
            if (arg != 0) {
                pModel->pGroundScript = (s32)pStart + param;
            } else {
                pModel->pGroundScript = 0;
            }
            break;
        case 0x38:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            LibGearMoveJointToPoint(pPool, pModel->pSkeleton, 0, arg, low, high, pModel->posX,
                                    pModel->posY, pModel->posZ);
            break;
        case 0x39:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            LibGearMoveJointToPoint(pPool, pModel->pSkeleton, 1, arg, low, high, pModel->posX,
                                    pModel->posY, pModel->posZ);
            break;
        case 0x3A:
            break;
        case 0x33:
        case 0x34:
        case 0x3B:
            param = *pScript++;
            break;
        case 0x3C:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            SoundFadeElementVolumeById(low + LibGearGetSoundBankId(pModel, arg), 0, high);
            break;
        case 0x3D:
            param = pModel->commandCount;
            if (param >= 2) {
                for (i = 1; i < param; i++) {
                    if (pModel->commandArgs[i + 1] == arg) {
                        goto runQueuedCommands;
                    }
                }
            }
            break;
        case 0x3E:
        case 0x3F:
            break;
        case 0x40: {
            s16 x = *pScript++;
            s16 y = *pScript++;
            s16 z = *pScript++;

            LibGearSetJointRotation(pPool, pModel->pSkeleton, arg, x, y, z);
            result = -1;
            break;
        }
        case 0x41: {
            s16 x = pModel->pSkeleton->rotation.vx + *pScript++;
            s16 y = pModel->pSkeleton->rotation.vy + *pScript++;
            s16 z = pModel->pSkeleton->rotation.vz + *pScript++;

            LibGearSetJointRotation(pPool, pModel->pSkeleton, arg, x, y, z);
            result = -1;
            break;
        }
        case 0x42:
        case 0x43: {
            s32 dx = pModel->posX - pModel->pSkeleton->translation.x;
            s32 dy = pModel->posY - pModel->pSkeleton->translation.y;
            s32 dz = pModel->posZ - pModel->pSkeleton->translation.z;
            s16 pitch;
            s16 yaw;
            s16 roll;

            if (opcode == 0x43) {
                pitch = 0;
                dy = 0;
            } else {
                pitch = ratan2(dy, SquareRoot0(dx * dx + dz * dz));
            }
            yaw = ratan2(-dx, -dz);
            roll = 0;
            if (dx != 0 || dy != 0 || dz != 0) {
                LibGearSetJointRotation(pPool, pModel->pSkeleton, arg, pitch, yaw, roll);
                result = -1;
            }
            break;
        }
        case 0x44:
            pModel->rotOffset[0] = *pScript++;
            pModel->rotOffset[1] = *pScript++;
            pModel->rotOffset[2] = *pScript++;
            break;
        case 0x45:
            pModel->rotOffset[0] += *pScript++;
            pModel->rotOffset[1] += *pScript++;
            pModel->rotOffset[2] += *pScript++;
            break;
        case 0x46:
            pModel->rotStep[0] = *pScript++;
            pModel->rotStep[1] = *pScript++;
            pModel->rotStep[2] = *pScript++;
            break;
        case 0x47:
            pModel->rotStep[0] += *pScript++;
            pModel->rotStep[1] += *pScript++;
            pModel->rotStep[2] += *pScript++;
            break;
        case 0x48:
            pModel->skipGroundSnap = arg;
            break;
        case 0x49:
            pModel->pSkeleton->translation.x = *pScript++;
            pModel->pSkeleton->translation.y = *pScript++;
            pModel->pSkeleton->translation.z = *pScript++;
            break;
        case 0x4A:
            if (arg == 0xFB) {
                s32 dx = pModel->pSkeleton->translation.x - pModel->posX;
                s32 dy = pModel->pSkeleton->translation.y - pModel->posY;
                s32 dz = pModel->pSkeleton->translation.z - pModel->posZ;
                s32 distance = SquareRoot0(dx * dx + dy * dy + dz * dz) + 1;

                pModel->pSkeleton->translation.x = pModel->posX + dx * pModel->moveDistance / distance;
                pModel->pSkeleton->translation.y = pModel->posY + dy * pModel->moveDistance / distance;
                pModel->pSkeleton->translation.z = pModel->posZ + dz * pModel->moveDistance / distance;
            }
            break;
        case 0x4B:
            pModel->posOffset[0] = *pScript++;
            pModel->posOffset[1] = *pScript++;
            pModel->posOffset[2] = *pScript++;
            break;
        case 0x4C:
            pModel->posOffset[0] += *pScript++;
            pModel->posOffset[1] += *pScript++;
            pModel->posOffset[2] += *pScript++;
            break;
        case 0x4D:
            pModel->posStep[0] = *pScript++;
            pModel->posStep[1] = *pScript++;
            pModel->posStep[2] = *pScript++;
            break;
        case 0x4E:
            pModel->posStep[0] += *pScript++;
            pModel->posStep[1] += *pScript++;
            pModel->posStep[2] += *pScript++;
            break;
        case 0x4F: {
            s32 dx = pModel->posX - pModel->pSkeleton->translation.x;
            s32 dy = pModel->posY - pModel->pSkeleton->translation.y;
            s32 dz = pModel->posZ - pModel->pSkeleton->translation.z;

            if (arg == 0) {
                arg = 1;
            }
            pModel->posOffset[2] = (SquareRoot0(dx * dx + dy * dy + dz * dz) / arg << 12) /
                                   (pModel->scale * pModel->pSkeleton->scale.vz >> 12) / 2;
            if (((ratan2(-dx, -dz) - (u16)pModel->pSkeleton->rotation.vy + 0x400) & 0xFFF) < 0x800) {
                pModel->posOffset[2] = -pModel->posOffset[2];
            }
            break;
        }
        case 0x50:
            pModel->sourceModelSlot = 0;
            pModel->posX = *pScript++;
            pModel->posY = *pScript++;
            pModel->posZ = *pScript++;
            break;
        case 0x51:
        case 0x52:
        case 0x53:
            break;
        case 0x54:
            pModel->moveDistance = *pScript++ * (pModel->scale * pModel->pSkeleton->scale.vz >> 12) >> 12;
            break;
        case 0x55:
            pModel->moveDistance += *pScript++ * (pModel->scale * pModel->pSkeleton->scale.vz >> 12) >> 12;
            break;
        case 0x56:
            pModel->moveDistance += *pScript++;
            break;
        case 0x57:
            i = (u8)LibGearResolveModelSlot(pModel, arg, &param);
            pModel->moveDistance += LibGearGetModelWidth(i);
            break;
        case 0x58:
        case 0x59:
        case 0x5A:
            break;
        case 0x5B:
            param = pModel->commandCount;
            if (arg != 1 || param < 2) {
                pModel->commandCount = arg;
                if (arg == 2) {
                runQueuedCommands:
                    pModel->commandCount = 0;
                    if (param >= 2) {
                        for (i = 1; i < param; i++) {
                            LibGearSetAnimation(pModel, g_LibGearModels[pModel->commands[i + 1]], pPool,
                                                pModel->commandArgs[i + 1]);
                        }
                        return;
                    }
                }
            }
            break;
        case 0x5C:
            param = *pScript++;
            if (pModel->posX == pModel->pSkeleton->translation.x && pModel->posY == pModel->pSkeleton->translation.y &&
                pModel->posZ == pModel->pSkeleton->translation.z) {
                pScript = (s16*)((s32)pStart + param);
            }
            break;
        case 0x5D:
            param = *pScript++;
            pModel->pSkeleton[param].scale.pad = arg;
            break;
        case 0x5E:
            param = *pScript++;
            pModel->scale = param;
            break;
        case 0x5F:
            param = *pScript++;
            pModel->flags = param;
            break;
        case 0x60:
        case 0x61:
            break;
        case 0x62:
            LibGearSetJointTransform(pModel, &pModel->pSkeleton[*pScript++], arg, *pScript++, *pScript++, *pScript++);
            break;
        case 0x63:
            param = *pScript++;
            pModel->frame = 0;
            pModel->frameCount = -1;
            pModel->commandIndex = 0;
            pModel->numCommands = arg;
            pModel->pScriptCursor = (u8*)pScript;
            pScript = (s16*)((s32)pStart + param);
            break;
        case 0x64:
            pModel->swingOffsetY = *pScript++;
            break;
        case 0x65:
        case 0x66:
        case 0x67:
        case 0x68:
        case 0x69:
        case 0x6A:
            break;
        case 0x6B:
            param = *pScript++;
            pModel->pSkeleton[param].rotDirection = arg;
            break;
        case 0x6C:
            if (ArchiveDataSync() != 0) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x6D:
            pModel->isBusy = arg & 1;
            break;
        case 0x6E: {
            u8 slot = LibGearResolveModelSlot(pModel, arg, &param);

            param = *pScript++;
            if (g_LibGearModels[slot] != NULL && g_LibGearModels[slot]->isBusy == (param & 1)) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        }
        case 0x6F:
            if (arg != 0) {
                pModel->animationBitMask = g_LibGearModelBitMask;
            } else {
                pModel->animationBitMask = -1;
            }
            break;
        case 0x70:
            param = *pScript++;
            if (pModel->animationBitMask == g_LibGearModelBitMask) {
                pScript = (s16*)((s32)pStart + param);
                isRunning = FALSE;
            }
            break;
        default:
            pScript--;
            isRunning = FALSE;
            break;
        }
    }
    pModel->animValue = (u32)pScript;
    if (tickState != 0) {
        func_800796F4();
    }
}

void LibGearSetJointRotation(Temp4* pList, ModelJoint* pJoint, s32 numFrames, s32 x, s32 y, s32 z) {
    Temp3* pObject;

    if (numFrames < LIBGEAR_INTERPOLATE_MIN_FRAMES) {
        pJoint->rotation.vx = x;
        pJoint->rotation.vy = y;
        pJoint->rotation.vz = z;
        pJoint->doRotate = TRUE;
        return;
    }

    if (pJoint->rotation.vx == x && pJoint->rotation.vy == y && pJoint->rotation.vz == z) {
        return;
    }

    if (pJoint->pRotationObject == NULL) {
        pObject = LibGearAllocJointObject(pList);
    } else {
        pObject = pJoint->pRotationObject;
    }

    if (pObject != NULL) {
        pObject->inUse = 1;
        pObject->loops = 0;
        pObject->opcode = LIBGEAR_JOINT_OPCODE_INTERPOLATE;
        pObject->type = 0xFE;

        pObject->startX = pJoint->rotation.vx;
        pObject->startY = pJoint->rotation.vy;
        pObject->startZ = pJoint->rotation.vz;

        x = (x - pJoint->rotation.vx) & LIBGEAR_ANGLE_MASK;
        if (x >= LIBGEAR_ANGLE_HALF_TURN) {
            x -= LIBGEAR_ANGLE_FULL_TURN;
        }
        pObject->targetX = x;

        y = (y - pJoint->rotation.vy) & LIBGEAR_ANGLE_MASK;
        if (y >= LIBGEAR_ANGLE_HALF_TURN) {
            y -= LIBGEAR_ANGLE_FULL_TURN;
        }
        pObject->targetY = y;

        z = (z - pJoint->rotation.vz) & LIBGEAR_ANGLE_MASK;
        if (z >= LIBGEAR_ANGLE_HALF_TURN) {
            z -= LIBGEAR_ANGLE_FULL_TURN;
        }
        pObject->targetZ = z;

        pObject->curFrame = 0;
        pObject->endFrame = numFrames;
        pJoint->pRotationObject = pObject;
    }
}

void LibGearMoveJointToPoint(Temp4* pList, ModelJoint* pJoint, s32 arg2, s32 arg3, s32 arg4, s32 arg5, s32 x, s32 y, s32 z) {
    Temp3* pObject;
    int dx;
    int dy;
    int dz;

    if (pJoint->pRotationObject == NULL) {
        pObject = LibGearAllocJointObject(pList);
    } else {
        pObject = pJoint->pRotationObject;
    }

    if (pObject != NULL) {
        pObject->inUse = 1;
        pObject->loops = 0;
        pObject->opcode = arg2 + LIBGEAR_JOINT_OPCODE_MOVE_BASE;
        pObject->type = 0xFE;

        dx = x - pJoint->translation.x;
        dy = y - pJoint->translation.y;
        dz = z - pJoint->translation.z;

        pObject->startX = SquareRoot0(dx * dx + dy * dy + dz * dz) + 1;
        pObject->startY = arg3;
        pObject->startZ = arg4;
        pObject->targetX = x;
        pObject->targetY = y;
        pObject->targetZ = z;
        pObject->curFrame = 0;
        pObject->endFrame = arg5;

        pJoint->pRotationObject = pObject;
    }
}

void LibGearPlayAnimationScript(Model* pModel, Temp7* pEntry, s32 arg2) {
    if (pEntry->numCommands != 0) {
        pModel->frame = 0;
        if (arg2 != 0) {
            pModel->frameCount = pEntry->frameCount;
        } else {
            pModel->frameCount = -1;
        }
        pModel->commandIndex = 0;
        pModel->numCommands = pEntry->numCommands;
        pModel->pScriptCursor = (u8*)pEntry + pEntry->dataOffset;
        pModel->pScriptStart = pModel->pScriptCursor;
    } else {
        pModel->frame = LIBGEAR_SCRIPT_FRAME_STOPPED;
    }
}

// Returns the SEDS base id (record field 0x14) of the sound bank `type` selects, 0
// being the global main bank. There is NO default return: retail's `li v0,2` for the
// last compare is what an unknown type returns, and adding `return 2;` both shifts
// this arm order (the type == 1 arm must be the else, so its body is emitted last)
// and lets cc1 fill the unknown-type branch's delay slot with arm 2's pointer load.
s32 LibGearGetSoundBankId(Model* pModel, s32 type) {
    Temp8* pBank;

    if (type == 0) {
        return g_BattleSoundBankMain->angle << 16;
    } else if (type != 1) {
        if (type == 2) {
            pBank = ((Temp8*)pModel->pSoundBank2)->pStartPixels;
            return pBank->angle << 16;
        }
    } else {
        pBank = ((Temp8*)pModel->pSoundBank1)->pStartPixels;
        return pBank->angle << 16;
    }
}

// One command of the per-frame animation script that Model::pScriptCursor walks.
// The frame index at 0x0 is compared against Model::frame, the id at 0x2 selects the
// handler and also decides the command's length (0x14, 0x12, 0x1C, 0xA, 8, 6, 4).
typedef struct {
    /* 0x0  */ s16 frame;
    /* 0x2  */ u8 type;
    /* 0x3  */ u8 index;
    /* 0x4  */ u8 unk4;
    /* 0x5  */ u8 unk5;
    /* 0x6  */ u8 flags;
    /* 0x7  */ u8 unk7; // id 2: scale factor, id 9: interpolation type
    union {
        // id 2: the two byte scale factors that follow unk7
        struct {
            /* 0x8 */ u8 unk8;
            /* 0x9 */ u8 unk9;
        } joint;
        // id 9: x component of the texture blend, over the last two scale factors
        /* 0x8 */ u16 x;
    } payload;
    /* 0xA  */ u16 unkA;
    /* 0xC  */ u16 unkC;
    /* 0xE  */ u16 unkE;
    /* 0x10 */ u16 unk10;
    /* 0x12 */ u8 unk12;
    /* 0x13 */ u8 unk13;
    /* 0x14 */ u8 unk14;
    /* 0x15 */ u8 unk15;
    /* 0x16 */ s16 unk16;
    /* 0x18 */ s16 unk18;
    /* 0x1A */ s16 unk1A;
} ModelScriptCommand; // Size: 0x1C


Temp8* func_801E0A00(Temp8* pTexture, Temp8* pSource, u16 mode, u32 flags, s16* pRows, s16 x0, s16 y0,
                     s16 colour0, s16 x1, s16 y1, s16 colour1, s16 x, s16 y, u32 argWidth, u32 argHeight,
                     s16 angleStep, s16 divisor, s16 offset, s16 (*pInterpolate)(u_short, s16, s16));
void func_801E5D44(Model* pModel, s32 arg1, s32 arg2) {
    ModelScriptCommand* pCmd;
    ModelScriptCommand* pCommand;
    ModelScriptCommand* pJointCommand;
    Temp8* pSource;
    s16* pColorMatrix;
    s16 (*pInterpolate)(s16, s16, s16);
    s16 x;
    s16 y;
    s16 z;
    s16 w;
    s16 colour1;
    s16 isFrom; // never written: retail reads the uninitialised spill slot too

    if (pModel->frame < 0) {
        return;
    }

    while (pModel->commandIndex < pModel->numCommands) {
        pCmd = (ModelScriptCommand*)pModel->pScriptCursor;
        if (pModel->frame != pCmd->frame) {
            break;
        }

        switch (pCmd->type) {
            case 1:
                pModel->pScriptCursor += 0x14;
                break;
            case 2:
                if (pCmd->unk4 != 0) {
                    u32 index = pCmd->index;
                    if (index < 2) {
                        pJointCommand = pCmd;
                        if (pCmd->unk5 != 0) {
                            g_LibGearModelOffsets[index].modelIndex = -1;
                        } else {
                            g_LibGearModelOffsets[index].modelIndex = pModel->modelSlot;
                        }
                        g_LibGearModelOffsets[pJointCommand->index].jointIndex = pJointCommand->flags;
                        ((MATRIX*)D_801E8644)->m[0][pJointCommand->index + 1] = pJointCommand->unk7 * 16;
                        ((MATRIX*)D_801E8644)->m[1][pJointCommand->index + 1] = pJointCommand->payload.joint.unk8 * 16;
                        ((MATRIX*)D_801E8644)->m[2][pJointCommand->index + 1] = pJointCommand->payload.joint.unk9 * 16;
                        g_LibGearModelOffsets[pJointCommand->index].x1 = pJointCommand->unkA;
                        g_LibGearModelOffsets[pJointCommand->index].y1 = pJointCommand->unkC;
                        g_LibGearModelOffsets[pJointCommand->index].z1 = pJointCommand->unkE;
                        g_LibGearModelOffsets[pJointCommand->index].inUse = pJointCommand->unk10;
                    }
                    pModel->pScriptCursor += 0x12;
                } else {
                    g_LibGearModelOffsets[pCmd->index].inUse = 0;
                    pModel->pScriptCursor += 6;
                }
                break;
            case 3:
            case 4:
                LibGearClearColorEntry((short*)&pModel->pColorEntries[pCmd->index], arg2);
                if (pCmd->unk4 != 0) {
                    pModel->pScriptCursor += 0x1C;
                } else {
                    pModel->pScriptCursor += 6;
                }
                break;
            case 5:
                pModel->pScriptCursor += 8;
                break;
            case 6:
                pModel->pScriptCursor += 4;
                break;
            case 7:
                pModel->pSkeleton[pCmd->unk4].doRender = pCmd->unk5 & 1;
                pModel->pScriptCursor += 6;
                break;
            case 8: {
                s32 i;
                s32 count;
                s16 currentModelIndex;
                u16 modelBitMask;
                u16 savedIndex;
                u16 modelBit;

                currentModelIndex = g_LibGearCurrentModelIndex;
                modelBitMask = g_LibGearModelBitMask;
                savedIndex = currentModelIndex;
                modelBit = 1 << currentModelIndex;
                pCommand = pCmd;
                for (i = 0; i < 8; i++) {
                    if ((pModel->modelBitMask >> i) & 1) {
                        count = pCommand->unk5;
                        if (g_LibGearModels[i] != NULL && count > 0) {
                            if (isFrom != 0) {
                                LibGearSetModelAnimationFrom(pModel, (u16)i, (u16)modelBit, count);
                            } else {
                                LibGearSetModelAnimation((u16)i, (u16)modelBit, count);
                            }
                        }
                    }
                }
                g_LibGearCurrentModelIndex = savedIndex;
                g_LibGearModelBitMask = modelBitMask;
                pModel->pScriptCursor += 0xA;
                break;
            }
            case 9:
                if (pCmd->unk4 != 0) {
                    if (pCmd->index < pModel->numTextures) {
                        if (pCmd->unk5 != 0xFF && pCmd->unk5 < pModel->numTextures) {
                            pSource = &pModel->pTextures[pCmd->unk5];
                        } else {
                            pSource = NULL;
                        }
                        pColorMatrix = NULL;
                        if ((pCmd->flags & 0x7F) >= 4) {
                            pColorMatrix = D_801E8644;
                        }
                        pInterpolate = LibGearGetInterpolationFunc(pCmd->unk7);
                        x = pCmd->payload.x;
                        y = pCmd->unkA;
                        z = pCmd->unkC;
                        w = pCmd->unkE;
                        colour1 = pCmd->unk10;
                        if (pCmd->flags & 0x80) {
                            if (pModel->textureOffsetX < 0) {
                                break;
                            }
                            x += pModel->blendOffsetX;
                            y += pModel->blendOffsetY;
                            if ((pCmd->unk12 >> 4) == 1) {
                                z += pModel->blendOffsetX;
                                w += pModel->blendOffsetY;
                            }
                        }
                        func_801E0A00(&pModel->pTextures[pCmd->index], pSource, pCmd->flags & 0x7F,
                                      pCmd->unk12 | 0x700, pColorMatrix, x, y, 0, z, w, colour1, x, y,
                                      pCmd->unk13, pCmd->unk14, pCmd->unk16, pCmd->unk18, pCmd->unk1A,
                                      pInterpolate);
                    }
                    pModel->pScriptCursor += 0x1C;
                } else {
                    LibGearFlushTexture(&pModel->pTextures[pCmd->index]);
                    pModel->pScriptCursor += 6;
                }
                break;
        }

        pModel->commandIndex++;
    }

    pModel->frame++;
    if (pModel->frameCount < 0) {
        return;
    }
    if (pModel->frame < pModel->frameCount) {
        return;
    }

    pModel->frame = 0;
    pModel->commandIndex = 0;
    pModel->pScriptCursor = pModel->pScriptStart;
}







void LibGearStopAnimationScript(Model* pModel) {
    pModel->frame = LIBGEAR_SCRIPT_FRAME_STOPPED;
}

int LibGearGetModelDistance(Model* pModel) {
    int dx = pModel->posX - pModel->pSkeleton->translation.x;
    int dy = pModel->posY - pModel->pSkeleton->translation.y;
    int dz = pModel->posZ - pModel->pSkeleton->translation.z;

    return SquareRoot0(dx * dx + dy * dy + dz * dz);
}

void func_801E63A8(Model* pModel) {
    Model* pSource;
    MATRIX* pMatrix;
    long value[4];
    s32 index;
    s32 jointIndex;
    Temp3* pObject;

    index = 0;
    if (pModel->sourceModelSlot == 0xFF) {
        for (index = 0; index < 8; index++) {
            if ((pModel->modelBitMask >> index) & 0x1) {
                break;
            }
        }
    }

    if (pModel->sourceModelSlot == 0xFE) {
        index = g_LibGearCurrentModelIndex;
    }
    if (pModel->sourceModelSlot == 0xFD) {
        index = pModel->modelSlot;
    }
    if (pModel->sourceModelSlot == 0xFC) {
        index = pModel->linkedModelSlot;
    }
    if (pModel->sourceModelSlot == 0xFA) {
        index = 0xA;
    }
    if (pModel->sourceModelSlot > 0 && pModel->sourceModelSlot < 0x80) {
        index = pModel->sourceModelSlot - 1;
    }

    pSource = g_LibGearModels[index];
    if (pSource == NULL) {
        return;
    }

    if (index == pModel->modelSlot) {
        return;
    }

    jointIndex = pModel->sourceJointIndex;
    pMatrix = (MATRIX*)0x1F800000;

    if (jointIndex != 0) {
        CompMatrix(
            &pSource->pSkeleton[0].localTransform,
            &pSource->pSkeleton[jointIndex].globalTransform,
            pMatrix
        );
    } else {
        pMatrix = &pSource->pSkeleton[0].localTransform;
    }

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);

    gte_ldv0((SVECTOR*)&pModel->localX);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(value);

    pModel->posX = value[0];
    pModel->posY = value[1];
    pModel->posZ = value[2];

    pObject = pModel->pSkeleton->pRotationObject;
    if (pObject != NULL) {
        if ((u32)(pObject->opcode - 7) < 2) {
            pObject->targetX = value[0];
            pObject->targetY = value[1];
            pObject->targetZ = value[2];
        }
    }
}



void LibGearFreeJointAndChildren(Temp4* pList, s32 jointIndex, ModelJoint* pSkeleton, ModelJoint* pTargetSkeleton) {
    ModelJoint* pJoint;
    ModelJoint* pTarget;
    ModelJoint* pChild;
    s32 numChildren;
    s32 i;

    pJoint = (ModelJoint*)(jointIndex * sizeof(ModelJoint) + (s32)pSkeleton);
    pTarget = (ModelJoint*)(jointIndex * sizeof(ModelJoint) + (s32)pTargetSkeleton);
    numChildren = pSkeleton->numChildren;
    pJoint->doRender = 0;
    pTarget->doRender = 1;
    LibGearFreeJointObject(pList, pJoint->pRotationObject);
    do {
        pJoint->pRotationObject = NULL;
        LibGearFreeJointObject(pList, pJoint->pTranslationObject);
        pJoint->pTranslationObject = NULL;
    } while (0);
    LibGearFreeJointObject(pList, pJoint->pScaleObject);
    pJoint->pScaleObject = NULL;
    pChild = pSkeleton;
    for (i = 1; i < numChildren; i++) {
        pChild++;

        if (pChild->pParent == pJoint) {
            LibGearFreeJointAndChildren(pList, pChild->numChildren, pSkeleton, pTargetSkeleton);
        }
    }
}

void LibGearTransferJointRenderFlags(ModelJoint* pSkeleton, ModelJoint* pTargetSkeleton) {
    int i;
    u_short numChildren = pSkeleton->numChildren;

    for (i = 1; i < numChildren; i++) {
        pSkeleton++;
        pTargetSkeleton++;

        if (pSkeleton->doRender != 0) {
            pSkeleton->doRender = 0;
            pTargetSkeleton->doRender = 1;
        }
    }
}

s16 LibGearComputeSignedAngle(VECTOR* pNormal, VECTOR* pVec0, VECTOR* pVec1, s32 divisor) {
    VECTOR outer;
    s32 dot;
    s32 length;

    OuterProduct12(pVec0, pVec1, &outer);
    dot = outer.vx * pNormal->vx + outer.vy * pNormal->vy + outer.vz * pNormal->vz;
    length = SquareRoot0(outer.vx * outer.vx + outer.vy * outer.vy + outer.vz * outer.vz) + 1;
    return ((dot << 4) / length << 8) / divisor;
}

int LibGearGetFirstModelIndex(void) {
    u_short bits = g_LibGearModelBitMask;
    int i;

    for (i = 0; i < 8; i++) {
        if ((bits >> i) & 0x1) {
            break;
        }
    }

    return i;
}

int LibGearResolveModelSlot(Model* pModel, int type, s16* pMask) {
    if ((type & 0xFF) == 0xFF) {
        type = LibGearGetFirstModelIndex();
    } else if ((type & 0xFF) == 0xFE) {
        type = (u8)g_LibGearCurrentModelIndex;
    } else if ((type & 0xFF) == 0xFD || (type & 0xFF) == 0xF9) {
        type = pModel->modelSlot;
    } else if ((type & 0xFF) == 0xFC) {
        type = pModel->linkedModelSlot;
    } else if ((type & 0xFF) == 0xFA) {
        type = 0xA;
    } else if ((type & 0xFF) == 0xF8) {
        type = pModel->modelSlot * 2 + 8;
    } else if ((type & 0xFF) == 0xF7) {
        type = pModel->modelSlot * 2 + 9;
    }

    *pMask = 1 << (type & 0xFF);
    return type & 0xFF;
}


void* LibGearGetAnimationEntry(Model* pModel, u8 index, s32* pFlags) {
    void* pResult;

    *pFlags = 0;
    if (index >= LIBGEAR_ANIM_ID_QUEUED_BASE) {
        u8 entry = pModel->commands[0];

        index = entry & LIBGEAR_MODEL_COMMAND_ID_MASK;
        *pFlags = entry & LIBGEAR_MODEL_COMMAND_FLAG;
    }

    if (index >= LIBGEAR_ANIM_ID_HIGH_BASE) {
        pResult = pModel->pEntryTableHigh[index - LIBGEAR_ANIM_ID_HIGH_INDEX_OFFSET];
    } else {
        pResult = pModel->pEntryTableLow[index + 1];
    }

    return pResult;
}

void LibGearQueueJointTransformCommand(Model* pModel, Temp4* pList, ModelJoint* pJoint, u8 flags,
                   u8 arg4, u8 arg5, u8 arg6, s16 posX, s16 posY, s16 posZ,
                   s16 offX, s16 offY, s16 offZ, s16 arg13) {
    u8 channel;
    Temp3* pObject;
    ModelJoint* pChild;
    u16 baseX;
    u16 baseY;
    u16 baseZ;
    u16 offBaseX;
    u16 offBaseY;
    u16 offBaseZ;
    s32 i;

    channel = flags & LIBGEAR_JOINT_CHANNEL_MASK;
    if (channel == LIBGEAR_JOINT_CHANNEL_ROTATION) {
        pObject = pJoint->pRotationObject;
    } else if (channel == LIBGEAR_JOINT_CHANNEL_TRANSLATION) {
        pObject = pJoint->pTranslationObject;
    } else {
        pObject = pJoint->pScaleObject;
    }
    if (pObject == NULL) {
        pObject = LibGearAllocJointObject(pList);
    }
    if (pObject != NULL) {
        pObject->inUse = 1;
        pObject->loops = arg6;
        pObject->opcode = arg4 + LIBGEAR_JOINT_OPCODE_INTERPOLATE;
        pObject->type = arg5;
        if (flags & LIBGEAR_JOINT_FLAG_ADD) {
            if (channel == LIBGEAR_JOINT_CHANNEL_ROTATION) {
                baseX = pJoint->rotation.vx;
                baseY = pJoint->rotation.vy;
                baseZ = pJoint->rotation.vz;
            } else if (channel == LIBGEAR_JOINT_CHANNEL_TRANSLATION) {
                baseX = pJoint->translation.x;
                baseY = pJoint->translation.y;
                baseZ = pJoint->translation.z;
            } else {
                baseX = pJoint->scale.vx;
                baseY = pJoint->scale.vy;
                baseZ = pJoint->scale.vz;
            }
        } else {
            baseX = 0;
            baseY = 0;
            baseZ = 0;
        }
        if (flags & 0x40) {
            if (channel == LIBGEAR_JOINT_CHANNEL_ROTATION) {
                offBaseX = pJoint->rotation.vx;
                offBaseY = pJoint->rotation.vy;
                offBaseZ = pJoint->rotation.vz;
            } else if (channel == LIBGEAR_JOINT_CHANNEL_TRANSLATION) {
                offBaseX = pJoint->translation.x;
                offBaseY = pJoint->translation.y;
                offBaseZ = pJoint->translation.z;
            } else {
                offBaseX = pJoint->scale.vx;
                offBaseY = pJoint->scale.vy;
                offBaseZ = pJoint->scale.vz;
            }
        } else {
            offBaseX = 0;
            offBaseY = 0;
            offBaseZ = 0;
        }
        pObject->startX = posX + baseX;
        pObject->startY = posY + baseY;
        pObject->startZ = posZ + baseZ;
        if (arg4 == 0) {
            pObject->targetX = offX + offBaseX - pObject->startX;
            pObject->targetY = offY + offBaseY - pObject->startY;
            pObject->targetZ = offZ + offBaseZ - pObject->startZ;
        } else {
            pObject->targetX = offX + offBaseX;
            pObject->targetY = offY + offBaseY;
            pObject->targetZ = offZ + offBaseZ;
        }
        pObject->curFrame = 0;
        pObject->endFrame = arg13;
        if (channel == LIBGEAR_JOINT_CHANNEL_ROTATION) {
            if (arg4 < 2) {
                pJoint->rotation.vx = pObject->startX;
                pJoint->rotation.vy = pObject->startY;
                pJoint->rotation.vz = pObject->startZ;
            }
            pJoint->pRotationObject = pObject;
        } else if (channel == LIBGEAR_JOINT_CHANNEL_TRANSLATION) {
            if (arg4 < 2) {
                pJoint->translation.x = pObject->startX;
                pJoint->translation.y = pObject->startY;
                pJoint->translation.z = pObject->startZ;
            }
            pJoint->pTranslationObject = pObject;
        } else {
            if (arg4 < 2) {
                pJoint->scale.vx = pObject->startX;
                pJoint->scale.vy = pObject->startY;
                pJoint->scale.vz = pObject->startZ;
            }
            pJoint->pScaleObject = pObject;
        }
    }
    if (flags & LIBGEAR_JOINT_FLAG_RECURSE) {
        pChild = pModel->pSkeleton;
        for (i = 1; i < pModel->pSkeleton->numChildren; i++) {
            pChild++;
            if (pChild->pParent == pJoint) {
                LibGearQueueJointTransformCommand(pModel, pList, pChild, flags & 0xFF, arg4, arg5, arg6,
                              posX, posY, posZ, offX, offY, offZ, arg13);
            }
        }
    }
}

void LibGearSetJointFlag(Model* pModel, ModelJoint* pJoint, s32 flags) {
    ModelJoint* pChild;
    int i;

    pJoint->doRender = flags & LIBGEAR_JOINT_FLAG_RENDER;

    if (flags & LIBGEAR_JOINT_FLAG_RECURSE) {
        pChild = pModel->pSkeleton;
        for (i = 1; i < pModel->pSkeleton->numChildren; i++) {
            pChild++;
            if (pChild->pParent == pJoint) {
                LibGearSetJointFlag(pModel, pChild, flags);
            }
        }
    }
}

// Appended block of the per-joint task func_80023FD8 allocates. Its byte offset
// is the s16 at 0xBE of the task (spriteData.allocatedDataSize).
typedef struct {
    /* 0x0  */ u8 unk0[0x4];
    /* 0x4  */ WorkListCallback_t pChainCallback; // replaced by LibGearJointTaskCallback
    /* 0x8  */ Model* pModel;
    /* 0xC  */ s16 jointIndex;
    /* 0xE  */ s16 useGroundY; // non-zero: the model's ground replaces the rotated offset's y
    /* 0x10 */ SVECTOR offset;
} LibGearJointTask; // Size: 0x18

// Per-joint data LibGearCreateJointTask copies into the LibGearJointTask
typedef struct {
    /* 0x0  */ u8 unk0[0x5];
    /* 0x5  */ u8 jointIndex;
    /* 0x6  */ u16 offsetX;
    /* 0x8  */ u16 offsetY;
    /* 0xA  */ u16 offsetZ;
    /* 0xC  */ u8 useGroundY;
    /* 0xD  */ u8 padD[0x6];
    /* 0x13 */ u8 followJoint; // non-zero: LibGearJointTaskCallback drives the sprite position
} LibGearJointInfo; // Size: 0x14

// Allocates a work list task plus a LibGearJointTask; returns the task
extern void* func_80023FD8(s32 index, void* pAnimFile, s32 arg2, s32 jointTaskSize);
extern void SpriteSetDirection(SpriteData* pSpriteData, s16 direction);
extern void func_800223B0(SpriteData* pSpriteData, s16 direction);
extern void SpriteSetScale(SpriteData* pSpriteData, s16 scale);
extern WorkListCallback_t WorkListTaskGetTaskCallback(WorkListEntry* pTask);
extern void TimerWorkListSetTaskCallback(WorkListEntry* pTask, WorkListCallback_t callback);
extern void LibGearJointTaskCallback(void* pTask);

void LibGearCreateJointTask(void* pAnimFile, s32 animIndex, s32 arg2, s16 direction, s16 scale, LibGearJointInfo* pInfo, Model* pModel) {
    AnimTask* pTask;
    SpriteData* pSpriteData;
    LibGearJointTask* pJointTask;

    pTask = func_80023FD8(animIndex, pAnimFile, arg2, sizeof(LibGearJointTask));
    pSpriteData = &pTask->spriteData;
    SpriteSetDirection(pSpriteData, direction);
    func_800223B0(pSpriteData, direction);
    SpriteSetScale(pSpriteData, scale);

    pJointTask = (LibGearJointTask*)((u8*)pTask + pSpriteData->allocatedDataSize);
    pJointTask->pModel = pModel;
    pJointTask->jointIndex = pInfo->jointIndex;

    if (pInfo->followJoint != 0) {
        pJointTask->pChainCallback = WorkListTaskGetTaskCallback(&pTask->task1);
        TimerWorkListSetTaskCallback(&pTask->task1, &LibGearJointTaskCallback);
        pJointTask->offset.vx = pInfo->offsetX;
        pJointTask->offset.vy = pInfo->offsetY;
        pJointTask->offset.vz = pInfo->offsetZ;
        pJointTask->useGroundY = pInfo->useGroundY;
    }
}

void LibGearJointTaskCallback(void* pTaskRaw) {
    AnimTask* pTask = pTaskRaw;
    LibGearJointTask* pJointTask;
    LVEC3 vec;
    MATRIX* pMatrix;

    pJointTask = (LibGearJointTask*)((u8*)pTask + pTask->spriteData.allocatedDataSize);
    pMatrix = (MATRIX*)PSX_SCRATCH;

    if (pJointTask->jointIndex != 0) {
        CompMatrix(
            &pJointTask->pModel->pSkeleton[0].localTransform,
            &pJointTask->pModel->pSkeleton[pJointTask->jointIndex].globalTransform,
            pMatrix
        );
    } else {
        pMatrix = &pJointTask->pModel->pSkeleton[0].localTransform;
    }

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);

    gte_ldv0(&pJointTask->offset);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(&vec);

    if (pJointTask->useGroundY != 0) {
        vec.y = pJointTask->pModel->ground;
    }

    pTask->spriteData.position.x = CONV_FROM_GTE(vec.x);
    pTask->spriteData.position.y = CONV_FROM_GTE(vec.y);
    pTask->spriteData.position.z = CONV_FROM_GTE(vec.z);

    pJointTask->pChainCallback(pTask);
}

void LibGearSetJointTransform(Model* pModel, ModelJoint* pJoint, u8 flags, s16 x, s16 y, s16 z) {
    ModelJoint* pChild;
    int i;

    if ((flags & LIBGEAR_JOINT_CHANNEL_MASK) == LIBGEAR_JOINT_CHANNEL_ROTATION) {
        if (flags & LIBGEAR_JOINT_FLAG_ADD) {
            pJoint->rotation.vx += x;
            pJoint->rotation.vy += y;
            pJoint->rotation.vz += z;
        } else {
            pJoint->rotation.vx = x;
            pJoint->rotation.vy = y;
            pJoint->rotation.vz = z;
        }
    } else if ((flags & LIBGEAR_JOINT_CHANNEL_MASK) == LIBGEAR_JOINT_CHANNEL_TRANSLATION) {
        if (flags & LIBGEAR_JOINT_FLAG_ADD) {
            pJoint->translation.x += x;
            pJoint->translation.y += y;
            pJoint->translation.z += z;
        } else {
            pJoint->translation.x = x;
            pJoint->translation.y = y;
            pJoint->translation.z = z;
        }
    } else {
        if (flags & LIBGEAR_JOINT_FLAG_ADD) {
            pJoint->scale.vx += x;
            pJoint->scale.vy += y;
            pJoint->scale.vz += z;
        } else {
            pJoint->scale.vx = x;
            pJoint->scale.vy = y;
            pJoint->scale.vz = z;
        }
    }

    pJoint->doTransform = TRUE;
    pJoint->doRotate = TRUE;

    if (flags & LIBGEAR_JOINT_FLAG_RECURSE) {
        pChild = pModel->pSkeleton;
        for (i = 1; i < pModel->pSkeleton->numChildren; i++) {
            pChild++;
            if (pChild->pParent == pJoint) {
                LibGearSetJointTransform(pModel, pChild, flags, x, y, z);
            }
        }
    }
}

void LibGearApplyGroundHeight(Model* pModel) {
    VECTOR unk;
    SVECTOR offset;

    offset.vy = pModel->ground;
    if (pModel->skipGroundSnap == 0) {
        pModel->pSkeleton->translation.y = offset.vy;
    }
}

// Computes the global transform matrix for a certain joint?
void LibGearGetJointMatrix(MATRIX* pMatrix, void* _unk, int index, int jointIndex) {
    MATRIX _mat;
    Model* pModel;

    pModel = g_LibGearModels[index];
    if (pModel == NULL) {
        return;
    }
    
    if (jointIndex != 0) {
        CompMatrix(
            &pModel->pSkeleton[0].localTransform,
            &pModel->pSkeleton[jointIndex].globalTransform, 
            pMatrix
        );
        return;
    }
    
    *pMatrix = pModel->pSkeleton[0].localTransform;
}

void LibGearSetDirectKeyframes(u32 shouldRender) {
    g_LibGearDirectKeyframes = shouldRender & 0x1;
}

void LibGearInitialize(int capacity) {
    int i;

    g_LibGearPendingFrameCount = 0;
    g_LibGearSwingAngle = 0;
    
    LibGearInitializeJointObjectPool(&g_LibGearJointObjectPool, capacity);
    LibGearInitializeVertexBuffer(&g_LibGearVertexBuffer, LIBGEAR_VERTEX_BUFFER_CAPACITY);

    for (i = 0; i < MAX_MODELS; i++) {
        g_LibGearModels[i] = NULL;
    }

    for (i = 0; i < MAX_MODEL_MESHES; i++) {
        g_LibGearMeshes[i].pParts = NULL;
    }

    for (i = 0; i < 2; i++) {
        g_LibGearModelOffsets[i].inUse = 0;
    }
}

// Parked at 83.19% (objdiff: 2332 bytes against retail 2280). The frame is 200
// against retail 208; pArchive takes s1 where retail has s4; the four offset
// parameters are kept in registers instead of being reloaded from their
// 0x68/0x70/0x78/0x80 slots; the prim/texture/material loops were not diffed.

// A gear model's resource record: a 0x14 byte header that describes the model,
// followed by numModelListEntries 0x24 byte material records.
typedef struct {
    u16 unk0; // 0x00
    u16 height; // 0x02
    u16 width; // 0x04
    u16 depth; // 0x06
    u16 scale; // 0x08
    u8 command; // 0x0A
    u8 unkB; // 0x0B
    u16 flags; // 0x0C
    u8 numColorEntries; // 0x0E
    u8 unkF; // 0x0F
    u8 numTextures; // 0x10
    u8 unk11; // 0x11
    u8 numModelListEntries; // 0x12
    u8 unk13; // 0x13
} ModelResource; // Size: 0x14

// The animation tables and the sound bank record a gear model is built against
typedef struct {
    u32 unk0; // 0x0
    u32* pAnimTables; // pAnimTables[1] is the entry table, pAnimTables[2] the first wad // 0x4
    Temp8* pSoundBank; // 0x8
} ModelSource; // Size: 0xC

// The archive entry a gear model is built from
typedef struct {
    u32 unk0; // 0x0
    void* pMeshSource; // 0x4
    ModelFileHeader* pModelFile; // 0x8
    ModelJointEntry* pJointEntries; // 0xC
    u32* pWadTable; // pWadTable[i + 2] is the vertex wad of material i // 0x10
} ModelArchive; // Size: 0x14

void LibGearAllocateColorEntries(Model* pModel);
void func_8002DDE4(void* pMeshSource, s16 a1, s16 a2, s16 a3, s16 a4, s16 a5, s16 a6);
void func_80030988(s16 a0, s16 a1, s32 a2, s32 a3);
void func_801E1A14(Temp9* pEntry, u16* pCur, s32 rowBase, s32 scale, s32 texX, s32 texY, s32 texZ, s32 numSections, s16 tileX, s16 tileY, s16 uSpan, s16 vSpan, s16 clutX, s16 clutY, u8 red0, u8 green0, u8 blue0, u8 red1, u8 green1, u8 blue1);
void ResolveArchiveEntryPointers(void* pTable);
s32 SoundFindSedsEntry(void* pEntry, s16 bank);
void SoundAddSedsEntry(void* pEntry);

// The heap copy of the model file being created, and the mesh slot it takes
extern ModelFileHeader* g_LibGearModelFile;
extern s32 g_LibGearMeshSlot;

// Builds a gear model from its archive entry into g_LibGearModels[modelIndex].
// offsetX..offsetW shift the material records' texture coordinates, and
// pPosition, when given, places the root joint.
// Round 668 (park lane): 99.11 -> 99.86%, and for the first time retail's EXACT size
// (2280 bytes / 570 insns; the round-624 body was 2284 / 571 and could not link). 4 differing
// lines left, all one construct. Two findings:
// (1) RESIDUAL (b) OF THE OLD NOTE IS CLOSED: `pWad = pWadTable;` + `pWad++` is not what retail
//     has. Retail's `lw s6,0x88(sp)` sits at the END of the loop preheader (after the
//     pModelListEntries store and the pEntry+0x18 giv), which is loop.c's giv-init position, not
//     a front-end statement's. Writing the wad entry as `pWadTable[i + 2]` (no pWad local, no
//     pWad++) lets loop.c build that giv itself and the whole hunk lands: 15 -> 13 lines.
// (2) THE OLD NOTE'S OWN STORE ORDER COST 4 BYTES. With `unk22[0] = 0; doUpdate = 1;
//     modelSlot = modelIndex;` (retail's byte-store order 0x22/0x34/0x20) the modelIndex reload
//     lands at its store as `lw t0,0x50(sp)` + load-delay nop = 571 insns. With
//     `pModel->modelSlot = modelIndex;` FIRST, the load is hoisted to the top of the block (as in
//     retail) and its delay slot is filled by `li v0,1` - 570 insns, retail's size, 99.86%.
// RESIDUAL (one construct): retail's load is `lbu t0,0x50(sp)` and its `sb t0,0x20(s3)` is the
// LAST of the three byte stores; ours is `lw` with that store SECOND. Both differences are what an
// explicit QI copy produces - `(set (reg:QI t) (mem:QI 0x50(sp)))` hoisted, the dependent store
// sunk behind the two independent ones - and cse1 folds that copy back into the store's subreg in
// every spelling tried, which then reloads as an SI word. Measured dead this round: a `u8`
// local holding modelIndex (coalesced, byte-identical to the old body), `*(u8 *)&modelIndex`
// (DOES emit lbu, but taking the parameter's address makes it a memory parameter: frame 200
// instead of 208 with a home slot above the locals, 98.72% / 2280 bytes / 192 differing lines -
// not a spelling, so it is not rescuable), and 3 min of permuter from this body (1035 iterations,
// base 304, no candidate better). Presets screened on THIS body: 2.6.0 99.86, 2.7.2 99.09,
// 2.7.2-cdk 90.43 - the unit's XenoLibraryDiv preset is the right one.
// Builds a gear model from its archive entry into g_LibGearModels[modelIndex]. offsetX..offsetW
// shift the material records' texture coordinates; pPosition, when given, places the root joint.
// Older measurements, still true: gcc-2.6.0 -O3 79.18, -O2 -fschedule-insns 37.2,
// -fno-delayed-branch 31.9, -fno-schedule-insns2 32.4. Two structural findings from round 624
// that the body below still depends on: the argument-cursor tail is ONE `pCur += 2` after the
// call (six `*pCur++` plus a seventh `pCur++` give two addiu), and the material loop is a
// `while` with `i++` between `pWad`/`pEntry`'s bumps; `pCur += 10` must be the first statement
// inside the numModelListEntries test.
// levers.md: a-byte-store-of-a-spilled-parameter-reloads-wide, round 668 counter-case note.
// Round 677 (park lane): re-measured 99.86% / 2280 bytes / 570 insns (the note's number is
// live, not stale) and the 4 remaining lines are the one construct below. Three new facts:
// (a) RETAIL'S `lbu 0x50(sp)` IS A BYTE-0 READ: 0x50 is the home slot of `sw a0,0x50(sp)`
//     (modelIndex), untouched between its last word use and this store, so the byte retail
//     loads is the MSB of the spilled word - i.e. a genuine `(subreg:QI (mem:SI))` byte-0
//     access, not a truncation (a truncation reads 0x53). That is why no cast/`u8` local can
//     ever produce it: gcc's lowpart of an SImode MEM on big-endian is byte 3.
// (b) THE ROUND-664 1-BYTE-AGGREGATE LEVER DOES NOT EXTEND TO A 4-BYTE ONE. Measured: a
//     `typedef union { s32 index; u8 byte; }` first parameter keeps nominal_mode ==
//     passed_mode == SImode, so gcc gives it a register pseudo, not a MEM - the entry is
//     still `sw a0,0x50(sp)` and the frame still 208, but `modelIndex.byte` reloads wide
//     (`lw t0,80(sp)` + load-delay nop). With retail's store order back (0x22/0x34/0x20)
//     that body is 99.47% / 2284 / 571 - the ordering half of the residual is reachable,
//     the width half is not.
// (c) Fourth permuter run from this body: 3 min, 969 iterations, base 230, best 230, NONE
//     (the base is 230 now against 364/803 on the pre-668 bodies - the body is the issue).
// Verdict: park. The remaining 4 bytes are a byte-0 read no source spelling reaches without
// taking modelIndex's address (which re-lays the whole frame, 98.72%).
// Round 750 (park lane): re-measured LIVE 99.86% / 2280 bytes / 570 insns - the note is current,
// the residual is still the one construct (`lw t0,80(sp)` against retail's `lbu t0,80(sp)` plus its
// dependent `sb t0,0x20(s3)` sitting 2nd of three instead of 5th). (a) The battle twin
// battle/main/misc23 func_800A8BF0 is the SAME body but scores 93.96% / 2380 / 595 there (it is
// short retail's `sll/sra` on the mode join), so there is nothing to port back - this unit's body
// is the closer half. (b) FIFTH permuter run, 20 min / 7643 iterations: base 230, best 230, NONE -
// five runs from this body (364, 803, 969 x2, 7643 iterations) have now found no candidate, so
// the width half of the residual is a wall, not a spelling hunt. Do not re-open with hand shapes.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/lib_gear/nonmatchings/main/main", func_801E742C);
#else
void func_801E742C(s32 modelIndex, u16 flags, ModelSource* pSource, ModelArchive* pArchive, u16 offsetX, u16 offsetY, u16 offsetZ, u16 offsetW, SVECTOR* pPosition) {
    Model* pModel;
    ModelResource* pResource;
    ModelFileHeader* pModelFile;
    Temp8* pSoundBank;
    u32* pAnimTables;
    void* pMeshSource;
    u8* pDataStart;
    ModelJointEntry* pJointEntries;
    u32* pWadTable;
    u16* pCur;
    s32 pPool;
    Temp9* pEntry;
    s32 size;
    s32 i;
    s32 j;
    s32 count;
    u16 flatBits;
    u16 resourceFlags;

    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);

    if (modelIndex >= MAX_MODELS || g_LibGearModels[modelIndex] != NULL) {
        return;
    }

    pModel = HeapAlloc(sizeof(Model), 0x0);

    if (!(flags & 1)) {
        ResolveArchiveEntryPointers(pArchive);
        ResolveArchiveEntryPointers(pArchive->pWadTable);
    }

    pModel->hasSedsEntry = 0;
    pModel->hasSedsEntry2 = 0;

    if (!(flags & 4)) {
        ResolveArchiveEntryPointers(pSource);
        ResolveArchiveEntryPointers(pSource->pSoundBank);
        pAnimTables = pSource->pAnimTables;
        ResolveArchiveEntryPointers(pAnimTables);
        ResolveArchiveEntryPointers((void*)pAnimTables[1]);
        pSoundBank = pSource->pSoundBank;
        if (pSoundBank->pResultPixels != pSoundBank->pStartPixels) {
            if (SoundFindSedsEntry(pSoundBank->pStartPixels, 0) == 0) {
                SoundAddSedsEntry(pSoundBank->pStartPixels);
                pModel->hasSedsEntry = 1;
            }
        }
    }

    pWadTable = pArchive->pWadTable;
    pCur = (u16*)pWadTable[1];
    pMeshSource = pArchive->pMeshSource;
    pDataStart = (u8*)pArchive->pModelFile;
    pJointEntries = pArchive->pJointEntries;
    size = (u8*)pJointEntries - pDataStart;
    g_LibGearModels[modelIndex] = pModel;

    pModel->height = ((ModelResource*)pCur)->height;
    pModel->width = ((ModelResource*)pCur)->width;
    pModel->depth = ((ModelResource*)pCur)->depth;
    pModel->commands[0] = ((ModelResource*)pCur)->command;
    resourceFlags = ((ModelResource*)pCur)->flags;
    pModel->flags = resourceFlags;
    if (resourceFlags & 0x200) {
        func_80030988(2, 2, 0x40, 0x40);
    }

    if (!(flags & 1)) {
        if (flags & 0x40) {
            i = 0;
        } else {
            flatBits = pModel->flags & 0x4;
            i = 1;
            i = flatBits < (u16)i;
        }
        func_8002DDE4(pMeshSource, i, offsetX, offsetY, i, offsetZ, offsetW);

        g_LibGearModelFile = HeapAlloc(size, 1);
        memcpy(g_LibGearModelFile, pDataStart, size);

        g_LibGearMeshSlot = 0;
        while (g_LibGearMeshSlot < MAX_MODEL_MESHES) {
            if (g_LibGearMeshes[g_LibGearMeshSlot].pParts == NULL) {
                break;
            }
            g_LibGearMeshSlot++;
        }

        LibGearInitializeMesh(g_LibGearModelFile, &g_LibGearMeshes[g_LibGearMeshSlot]);
    }

    pModel->pMesh = &g_LibGearMeshes[g_LibGearMeshSlot];

    if (!(flags & 0x40)) {
        if (pModel->flags & 0x4) {
            pModel->pSkeleton = LibGearInitializeSkeleton(pModel->pMesh, pJointEntries, 2, 0, 0, 0, 0, 0);
        } else {
            pModel->pSkeleton = LibGearInitializeSkeleton(pModel->pMesh, pJointEntries, 2, 1, (s16)offsetX, (s16)offsetY, (s16)offsetZ, (s16)offsetW);
        }
    } else {
        pModel->pSkeleton = LibGearInitializeSkeleton(pModel->pMesh, pJointEntries, 0, 0, 0, 0, 0, 0);
    }

    if (pPosition != NULL) {
        pModel->pSkeleton->translation.x = pPosition->vx;
        pModel->pSkeleton->translation.y = pPosition->vy;
        pModel->pSkeleton->translation.z = pPosition->vz;
    }

    if (!(flags & 1)) {
        pModel->textureOffsetX = offsetX;
        pModel->textureOffsetY = offsetY;
        pModel->blendOffsetX = offsetZ;
        pModel->blendOffsetY = offsetW;
    } else {
        pModel->textureOffsetX = -1;
    }

    if (!(flags & 4) && !(flags & 0x80)) {
        pModel->pModelSource = pSource;
    } else {
        pModel->pModelSource = NULL;
    }

    for (i = 0; i < 2; i++) {
        SetPolyFT4(&pModel->polys[i]);
        SetSemiTrans(&pModel->polys[i], 1);

        pModel->polys[i].r0 = 0x40;
        pModel->polys[i].g0 = 0x40;
        pModel->polys[i].b0 = 0x40;
        pModel->polys[i].clut = GetClut(0x100, 0xF3);
        pModel->polys[i].tpage = GetTPage(0, 2, 0x280, 0x100);

        setUV4(
            &pModel->polys[i],
            0x0, 0xE0,
            0xF, 0xE0,
            0x0, 0xEF,
            0xF, 0xEF
        );
    }

    pModel->scale = ((ModelResource*)pCur)->scale;
    pModel->numColorEntries = ((ModelResource*)pCur)->numColorEntries;
    LibGearAllocateColorEntries(pModel);
    pModel->numTextures = ((ModelResource*)pCur)->numTextures;

    if (pModel->numTextures != 0) {
        pModel->pTextures = HeapAlloc(pModel->numTextures * sizeof(Temp8), 0x0);
        for (i = 0; i < pModel->numTextures; i++) {
            pModel->pTextures[i].isLoaded = 0;
            pModel->pTextures[i].pPixels = NULL;
            pModel->pTextures[i].pStartPixels = NULL;
            pModel->pTextures[i].pResultPixels = NULL;
        }
    }

    pModel->numModelListEntries = ((ModelResource*)pCur)->numModelListEntries;

    if (pModel->numModelListEntries != 0) {
        pCur += 10;
        pModel->pModelListEntries = HeapAlloc(pModel->numModelListEntries * sizeof(Temp9), 0x0);

        pEntry = pModel->pModelListEntries;
        i = 0;
        while (i < pModel->numModelListEntries) {
            count = (s16)pCur[0x11];
            pEntry->jointIndex = *pCur++;

            func_801E1A14(
                pEntry,
                (void*)pWadTable[i + 2],
                *(s16*)pCur++,
                *(s16*)pCur++,
                *(s16*)pCur++,
                *(s16*)pCur++,
                *(s16*)pCur++,
                count,
                (s16)(offsetX + *pCur++),
                (s16)(offsetY + *pCur++),
                *(s16*)pCur++,
                *(s16*)pCur++,
                (s16)(offsetZ + *pCur++),
                (s16)offsetW,
                *(u8*)pCur++,
                *(u8*)pCur++,
                *(u8*)pCur++,
                *(u8*)pCur++,
                *(u8*)pCur++,
                *(u8*)pCur
            );
            pCur += 2;

            for (j = 0; j < count; j++) {
                pEntry->pSections[j].vector.pad = *pCur++;
                pEntry->pSections[j].radius = *pCur++;
                pEntry->pSections[j].vector.vx = *pCur++;
                pEntry->pSections[j].vector.vy = *pCur++;
                pEntry->pSections[j].vector.vz = *pCur++;
            }
            i++;
            pEntry++;
        }
    }

    pModel->modelSlot = modelIndex;
    pModel->unk22[0] = 0;
    pModel->doUpdate = 1;

    if (!(flags & 0x40)) {
        pPool = (s32)&g_LibGearJointObjectPool;
        pAnimTables = pSource->pAnimTables;
        pModel->pSoundBank1 = pSource->pSoundBank;
        func_801E3534(pModel, pPool, (u32)&pAnimTables[2], pAnimTables[1]);
        LibGearSetAnimation(pModel, pModel, pPool, 0);
    }

    if (!(flags & 2)) {
        ModelFileTrimHeapBlock(g_LibGearModelFile);
        ModelUnresolvePointers(g_LibGearModelFile);
        size = (s32)HeapGetNextBlockHeader((HeapBlock*)g_LibGearModelFile);
        pModelFile = HeapAlloc(size, 0x0);
        memcpy(pModelFile, g_LibGearModelFile, size);
        HeapFree(g_LibGearModelFile);
        LibGearFreeModelMesh(pModel->pMesh, 0);
        LibGearInitializeMesh(pModelFile, pModel->pMesh);
        pModel->pModelFile = pModelFile;
    } else {
        pModel->pModelFile = NULL;
    }
}
#endif



















void LibGearRenderFrame(MATRIX* pMatrix, s32 arg1, s32* pOT, s32 arg3, s32 arg4) {
    int i;
    int count;
    u16 angle;
    RECT rect;

    count = 0;
    g_LibGearPendingFrameCount += arg4 + 1;
    if (g_LibGearPendingFrameCount >= LIBGEAR_PENDING_FRAME_MAX + 1) {
        g_LibGearPendingFrameCount = LIBGEAR_PENDING_FRAME_MAX;
    }

    while (g_LibGearPendingFrameCount >= 2) {
        g_LibGearPendingFrameCount -= 2;
        count++;
    }

    angle = g_LibGearSwingAngle + count * LIBGEAR_SWING_ANGLE_STEP;
    g_LibGearSwingAngle = angle;
    g_LibGearSwingScale = (rsin((s16)angle) + 0x1000) / 800 + 4;

    for (i = 0; i < MAX_MODELS; i++) {
        if (g_LibGearModels[i] != NULL) {
            g_LibGearModels[i]->prevPosX = g_LibGearModels[i]->pSkeleton->translation.x;
            g_LibGearModels[i]->prevPosY = g_LibGearModels[i]->pSkeleton->translation.y;
            g_LibGearModels[i]->prevPosZ = g_LibGearModels[i]->pSkeleton->translation.z;
            LibGearStepModelAnimation(g_LibGearModels[i], (s32)&g_LibGearJointObjectPool, count, arg3, 1);
        }
    }

    for (i = 0; i < MAX_MODELS; i++) {
        if (g_LibGearModels[i] != NULL && g_LibGearModels[i]->parentModelSlot < LIBGEAR_MODEL_SLOT_NONE) {
            LibGearUpdateModelAttachment(g_LibGearModels[i]);
        }
    }

    LibGearRotateModelOffsets(g_LibGearModels);
    SetColorMatrix(D_801E8644);

    for (i = 0; i < MAX_MODELS; i++) {
        if (g_LibGearModels[i] != NULL) {
            g_LibGearModels[i]->posDeltaX = g_LibGearModels[i]->prevPosX - g_LibGearModels[i]->pSkeleton->translation.x;
            g_LibGearModels[i]->posDeltaY = g_LibGearModels[i]->prevPosY - g_LibGearModels[i]->pSkeleton->translation.y;
            g_LibGearModels[i]->posDeltaZ = g_LibGearModels[i]->prevPosZ - g_LibGearModels[i]->pSkeleton->translation.z;
            func_801DCEC8(g_LibGearModels[i], pMatrix, arg1, 1, 1, pOT, arg3);
        }
    }

    LibGearRenderVertices(&g_LibGearVertexBuffer, pMatrix, count, pOT, arg3);
}

void LibGearShutdown(void) {
    int i;

    for (i = 0; i < MAX_MODELS; i++) {
        LibGearFreeModel(i);
    }

    LibGearFreeJointObjectPool(&g_LibGearJointObjectPool);
    LibGearFreeVertexBuffer(&g_LibGearVertexBuffer);
}

// Frees every resource a model owns and clears its slot. The texture and list
// entries are arrays of Temp8 / Temp9 structs, not byte blobs.
void LibGearFreeModel(s32 modelIndex) {
    s32 i;

    if (g_LibGearModels[modelIndex] == NULL) {
        return;
    }

    if (g_LibGearModels[modelIndex]->pModelFile != NULL) {
        HeapFree(g_LibGearModels[modelIndex]->pModelFile);
        LibGearFreeModelMesh(g_LibGearModels[modelIndex]->pMesh, 1);
    }

    if (g_LibGearModels[modelIndex]->hasSedsEntry != 0) {
        SoundRemoveSedsEntry(((Temp8*)g_LibGearModels[modelIndex]->pSoundBank1)->pStartPixels);
    }

    if (g_LibGearModels[modelIndex]->pModelSource != NULL) {
        HeapFree(g_LibGearModels[modelIndex]->pModelSource);
    }

    if ((u32)(modelIndex - MAX_MODEL_MESHES) >= MAX_MODELS - MAX_MODEL_MESHES) {
        if (g_LibGearModels[modelIndex]->pSkeleton != NULL) {
            Temp4* pPool = &g_LibGearJointObjectPool;

            LibGearReleaseSkeletonObjects(pPool, g_LibGearModels[modelIndex]->pSkeleton);
            LibGearReleaseSkeletonObjectsByType(pPool, g_LibGearModels[modelIndex]->pSkeleton, LIBGEAR_JOINT_OBJECT_TYPE_NONE);
            LibGearFreeModelSkeleton(g_LibGearModels[modelIndex]->pSkeleton);
            g_LibGearModels[modelIndex]->pMesh = NULL;
            g_LibGearModels[modelIndex]->pSkeleton = NULL;
        }
    } else {
        if (g_LibGearModels[modelIndex]->pSkeleton != NULL) {
            Temp4* pPool = &g_LibGearJointObjectPool;

            LibGearReleaseSkeletonObjects(pPool, g_LibGearModels[modelIndex]->pSkeleton);
            LibGearReleaseSkeletonObjectsByType(pPool, g_LibGearModels[modelIndex]->pSkeleton, LIBGEAR_JOINT_OBJECT_TYPE_NONE);
            HeapFree(g_LibGearModels[modelIndex]->pSkeleton);
        }
    }

    if (g_LibGearModels[modelIndex]->numColorEntries != 0) {
        HeapFree(g_LibGearModels[modelIndex]->pColorEntries);
    }

    if (g_LibGearModels[modelIndex]->numTextures != 0) {
        for (i = 0; i < g_LibGearModels[modelIndex]->numTextures; i++) {
            LibGearFlushTexture(&g_LibGearModels[modelIndex]->pTextures[i]);
        }
        HeapFree(g_LibGearModels[modelIndex]->pTextures);
    }

    if (g_LibGearModels[modelIndex]->numModelListEntries != 0) {
        for (i = 0; i < g_LibGearModels[modelIndex]->numModelListEntries; i++) {
            LibGearFreeModelEntry(&g_LibGearModels[modelIndex]->pModelListEntries[i]);
        }
        HeapFree(g_LibGearModels[modelIndex]->pModelListEntries);
    }

    HeapFree(g_LibGearModels[modelIndex]);
    g_LibGearModels[modelIndex] = NULL;
}

void LibGearSetModelAnimation(u16 modelIndex, u16 bits, s32 arg2) {
    Model* pModel = g_LibGearModels[modelIndex];

    g_LibGearCurrentModelIndex = modelIndex;
    g_LibGearModelBitMask = bits;
    pModel->unk35 = 0;

    if (g_LibGearModels[modelIndex] != NULL) {
        LibGearSetAnimation(g_LibGearModels[modelIndex], g_LibGearModels[modelIndex], &g_LibGearJointObjectPool, arg2);
    }
}

void LibGearSetModelAnimationFrom(s32 arg0, u16 modelIndex, u16 arg2, s32 arg3) {
    g_LibGearCurrentModelIndex = modelIndex;
    g_LibGearModelBitMask = arg2;
    g_LibGearModels[modelIndex]->unk35 = 0;

    if (g_LibGearModels[modelIndex] != NULL) {
        if (modelIndex != LibGearGetFirstModelIndex()) {
            LibGearSetAnimation(g_LibGearModels[modelIndex], arg0, &g_LibGearJointObjectPool, arg3);
        }
    }
}

int LibGearGetModelHeight(int modelIndex) {
    Model* pModel = g_LibGearModels[modelIndex];
    int result = 0;

    if (pModel != NULL) {
        result = (pModel->height * ((pModel->scale * pModel->pSkeleton->scale.vy) >> 0xC)) >> 0xC;
    }

    return result;
}

int LibGearGetModelWidth(int modelIndex) {
    int factor;
    int jointScale;
    int result = 0;

    if (g_LibGearModels[modelIndex] != NULL) {
        if (g_LibGearModels[modelIndex]->flags & LIBGEAR_MODEL_FLAG_USE_WIDTH) {
            jointScale = g_LibGearModels[modelIndex]->pSkeleton->scale.vx;
            factor = g_LibGearModels[modelIndex]->width;
        } else {
            jointScale = g_LibGearModels[modelIndex]->pSkeleton->scale.vz;
            factor = g_LibGearModels[modelIndex]->depth;
        }

        result = factor * ((g_LibGearModels[modelIndex]->scale * jointScale) >> 0xC) >> 0xC;
    }

    return result;
}

void LibGearAllocateColorEntries(Model* pModel) {
    int i;
    UnkInner1* pObjects;

    if (pModel->numColorEntries) {
        pObjects = HeapAlloc(pModel->numColorEntries * sizeof(UnkInner1), 0x0);
        for (i = 0; i < pModel->numColorEntries; i++) {
            pObjects[i].jointIndex = LIBGEAR_COLOR_ENTRY_JOINT_NONE;
            pObjects[i].pVertex = 0;
        }
        pModel->pColorEntries = pObjects;
    }
}
