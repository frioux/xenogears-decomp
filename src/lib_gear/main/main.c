#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"
#include "psyq/rand.h"
#include "system/memory.h"
#include "system/model.h"
#include "system/graphics.h"
#include "system/sound.h"
#include "libgear/main.h"
#include "system/animation.h"
#include "main/game.h"
#include "psyq/abs.h"
#include "psyq/memory.h"

// Model::flags bits
#define LIBGEAR_MODEL_FLAG_USE_WIDTH 0x8 // the width runs along the joint's x, else the depth along z
#define LIBGEAR_MODEL_FLAG_OWN_UPDATE 0x10 // keep doUpdate instead of inheriting the parent's

// ModelJointEntry index sentinels
#define LIBGEAR_JOINT_INDEX_NONE 0xFFFF // the joint has no model part
#define LIBGEAR_PARENT_INDEX_NONE 0xFFFF // the joint is the root

// The model slots a script or command names besides a 1-based number (negative
// as a signed byte); every other value of LibGearResolveModelSlot is the slot
#define LIBGEAR_SLOT_ARG_FIRST_OF_MASK 0xFF // the lowest slot of Model.modelBitMask
#define LIBGEAR_SLOT_ARG_CURRENT 0xFE
#define LIBGEAR_SLOT_ARG_OWN 0xFD
#define LIBGEAR_SLOT_ARG_LINKED 0xFC
#define LIBGEAR_SLOT_ARG_FIXED 0xFA // LIBGEAR_FIXED_MODEL_SLOT
#define LIBGEAR_SLOT_ARG_OWN_ALSO 0xF9
#define LIBGEAR_SLOT_ARG_SPLIT_FIRST 0xF8 // this model's first split slot
#define LIBGEAR_SLOT_ARG_SPLIT_SECOND 0xF7
// Slots of the base models; a model's two split slots follow them in pairs, and
// LIBGEAR_SLOT_ARG_FIXED names slot 10
#define LIBGEAR_BASE_MODEL_SLOT_COUNT 8
// Slot 10 is one past g_LibGearModels[MAX_MODELS]: using it is an out-of-bounds read in the original.
#define LIBGEAR_FIXED_MODEL_SLOT 10

// Model::parentModelSlot value meaning the model inherits no parent transform
#define LIBGEAR_MODEL_SLOT_NONE 0xFF

// LibGearCreateModel's flags
#define LIBGEAR_CREATE_SHARED_MESH 0x1   // the archive is already resolved, and its mesh and images loaded
#define LIBGEAR_CREATE_KEEP_MODEL_FILE 0x2 // leave the model file as it is, untrimmed
#define LIBGEAR_CREATE_NO_SOUND 0x4      // no ModelSource to resolve: no seds entry and none kept
#define LIBGEAR_CREATE_NO_ANIMATION 0x40 // no textures relocated and no script started
#define LIBGEAR_CREATE_DROP_SOURCE 0x80  // do not keep the ModelSource

// ModelResource.flags
#define LIBGEAR_RESOURCE_KEEP_TEXTURE_COORDS 0x4 // skeleton built without moving its texture and CLUT
#define LIBGEAR_RESOURCE_ENV_MAP 0x200

// Texture animation flags: the pixel buffers LibGearInitializeTextureAnimation allocates
#define LIBGEAR_TEXTURE_ALLOC_RESULT 0x100
#define LIBGEAR_TEXTURE_ALLOC_START 0x200
#define LIBGEAR_TEXTURE_ALLOC_PIXELS 0x400

// Model.depthShade of the nearest model; it falls with distance
#define LIBGEAR_DEPTH_SHADE_MAX 0x6B

// LibGearReleaseJointObjects flags: which queued object to release
#define LIBGEAR_JOINT_RELEASE_ROTATION 0x1
#define LIBGEAR_JOINT_RELEASE_TRANSLATION 0x2
#define LIBGEAR_JOINT_RELEASE_SCALE 0x4

// Commands of the model script (Model::pScript): the low byte of each word, the high byte its
// argument. The values the interpreter passes over or does nothing for have no name.
#define LIBGEAR_OP_END 0x00 // stop here and stay
#define LIBGEAR_OP_WAIT_FRAMES 0x01
#define LIBGEAR_OP_RELEASE_OBJECTS 0x08 // and stop the animation commands
#define LIBGEAR_OP_RELEASE_JOINT 0x0A
#define LIBGEAR_OP_RESET_POSE 0x0B // every joint below the root
#define LIBGEAR_OP_CLEAR_OFFSETS 0x0C // the rotation and position offsets and steps
#define LIBGEAR_OP_RELEASE_JOINT_ROTATION 0x0D
#define LIBGEAR_OP_RELEASE_JOINT_TRANSLATION 0x0E
#define LIBGEAR_OP_APPLY_KEYFRAME 0x10
#define LIBGEAR_OP_PLAY_ANIMATION 0x11
#define LIBGEAR_OP_TWEEN_TO_POSE 0x13
#define LIBGEAR_OP_ANIMATE_MODELS 0x14
#define LIBGEAR_OP_SPLIT_MODEL 0x15 // a joint subtree becomes its own model
#define LIBGEAR_OP_REJOIN_MODEL 0x16 // the split model gives the joints back and is freed
#define LIBGEAR_OP_FREE_MODEL 0x17
#define LIBGEAR_OP_PLAY_COMMANDS 0x18 // start an animation's command list
#define LIBGEAR_OP_STOP_COMMANDS 0x19
#define LIBGEAR_OP_MOVE_IMAGE 0x1A
#define LIBGEAR_OP_QUEUE_JOINT_TRANSFORM 0x1D
#define LIBGEAR_OP_SET_SCALED_MATRICES 0x1E
#define LIBGEAR_OP_SELECT_MODEL 0x1F // the following commands act on it
#define LIBGEAR_OP_WAIT_JOINTS_ANY 0x20 // while any joint object advances
#define LIBGEAR_OP_WAIT_JOINTS 0x21 // while joint objects of this type advance
#define LIBGEAR_OP_WAIT_LOOPS 0x22
#define LIBGEAR_OP_SET_JOINT_VISIBILITY 0x23
#define LIBGEAR_OP_SET_UPDATE 0x24
#define LIBGEAR_OP_ATTACH_MODELS 0x25
#define LIBGEAR_OP_DETACH_MODELS 0x26
#define LIBGEAR_OP_COMPUTE_MATRICES 0x27
#define LIBGEAR_OP_WAIT_JOINT_FRAME_NEAR 0x28 // and fewer than arg steps from the target
#define LIBGEAR_OP_WAIT_JOINT_FRAME_FAR 0x29 // and at least arg steps from the target
#define LIBGEAR_OP_WAIT_UNTIL_NEAR 0x2A // the target is closer than moveDistance
#define LIBGEAR_OP_WAIT_UNTIL_FAR 0x2B // the target is farther than moveDistance
#define LIBGEAR_OP_SET_ARRIVAL_SCRIPT 0x2E
#define LIBGEAR_OP_RESET_LOOP_COUNT 0x30
#define LIBGEAR_OP_LOOP 0x31
#define LIBGEAR_OP_JUMP 0x32
#define LIBGEAR_OP_JUMP_RANDOM 0x35 // half the time
#define LIBGEAR_OP_SET_WAIT_SCRIPT 0x36 // run another script after a delay
#define LIBGEAR_OP_SET_GROUND_SCRIPT 0x37
#define LIBGEAR_OP_TURN_JOINT_TO_TARGET 0x38
#define LIBGEAR_OP_TURN_JOINT_TO_TARGET_YAW 0x39
#define LIBGEAR_OP_FADE_OUT_SOUND 0x3C
#define LIBGEAR_OP_RUN_QUEUED_IF_QUEUED 0x3D // run the queue if it holds this animation
#define LIBGEAR_OP_ROTATE 0x40
#define LIBGEAR_OP_ROTATE_BY 0x41
#define LIBGEAR_OP_FACE_TARGET 0x42
#define LIBGEAR_OP_FACE_TARGET_YAW 0x43
#define LIBGEAR_OP_SET_ROTATION_OFFSET 0x44
#define LIBGEAR_OP_ADD_ROTATION_OFFSET 0x45
#define LIBGEAR_OP_SET_ROTATION_STEP 0x46
#define LIBGEAR_OP_ADD_ROTATION_STEP 0x47
#define LIBGEAR_OP_SET_SKIP_GROUND_SNAP 0x48
#define LIBGEAR_OP_SET_POSITION 0x49
#define LIBGEAR_OP_KEEP_DISTANCE 0x4A // place at moveDistance from the target
#define LIBGEAR_OP_SET_POSITION_OFFSET 0x4B
#define LIBGEAR_OP_ADD_POSITION_OFFSET 0x4C
#define LIBGEAR_OP_SET_POSITION_STEP 0x4D
#define LIBGEAR_OP_ADD_POSITION_STEP 0x4E
#define LIBGEAR_OP_APPROACH_TARGET 0x4F // arrive after arg frames
#define LIBGEAR_OP_SET_TARGET 0x50
#define LIBGEAR_OP_SET_MOVE_DISTANCE 0x54
#define LIBGEAR_OP_ADD_MOVE_DISTANCE 0x55
#define LIBGEAR_OP_ADD_MOVE_DISTANCE_UNSCALED 0x56
#define LIBGEAR_OP_ADD_MODEL_RADIUS 0x57 // to moveDistance
#define LIBGEAR_OP_SET_COMMAND_QUEUE 0x5B
#define LIBGEAR_OP_JUMP_IF_AT_TARGET 0x5C
#define LIBGEAR_OP_SET_SCALE 0x5E
#define LIBGEAR_OP_SET_FLAGS 0x5F
#define LIBGEAR_OP_SET_JOINT_TRANSFORM 0x62
#define LIBGEAR_OP_PLAY_INLINE_COMMANDS 0x63 // a command list inside the script
#define LIBGEAR_OP_SET_SWING_OFFSET_Y 0x64
#define LIBGEAR_OP_SET_JOINT_ROTATION_ORDER 0x6B
#define LIBGEAR_OP_WAIT_ARCHIVE 0x6C // while the disc read is running
#define LIBGEAR_OP_SET_BUSY 0x6D
#define LIBGEAR_OP_WAIT_BUSY 0x6E // while the other model's isBusy equals the operand
#define LIBGEAR_OP_SET_ANIMATION_BIT_MASK 0x6F
#define LIBGEAR_OP_JUMP_IF_BIT_MASK 0x70

// KeyframeBlock::flags: the channel this block carries no keyframes for
#define LIBGEAR_KEYFRAME_NO_ROTATION 0x1
#define LIBGEAR_KEYFRAME_NO_TRANSLATION 0x2

// LibGearSetJointTransform / LibGearSetJointVisibility flags

// Which of the joint's vectors LibGearSetJointTransform drives; anything else is the scale
#define LIBGEAR_JOINT_CHANNEL_MASK 0x7
#define LIBGEAR_JOINT_CHANNEL_ROTATION 0
#define LIBGEAR_JOINT_CHANNEL_TRANSLATION 1

// Interpolation curves LibGearGetInterpolationFunc picks by type; 0 (the default) is the sine
#define LIBGEAR_INTERPOLATE_RISE 1
#define LIBGEAR_INTERPOLATE_FALL 2
#define LIBGEAR_INTERPOLATE_FALL_CLAMPED 3

// Top of the frame range LibGearInterpolateRise and LibGearInterpolateFallClamped work in
#define LIBGEAR_INTERPOLATE_FRAME_MAX 32

// Frames an interpolation needs; fewer are written into the joint instead of queued
#define LIBGEAR_INTERPOLATE_MIN_FRAMES 2

// Frames LibGearTrail::numFrames holds at most
#define LIBGEAR_TRAIL_FRAME_MAX 7

// Quads LibGearInitialize creates the shared trail quad pool with
#define LIBGEAR_VERTEX_BUFFER_CAPACITY 16

// Degrees g_LibGearSwingAngle advances per stepped frame
#define LIBGEAR_SWING_ANGLE_STEP 56

// Value g_LibGearPendingFrameCount is clamped to
#define LIBGEAR_PENDING_FRAME_MAX 6

// Interpolation helpers; LibGearGetInterpolationFunc picks one for a type
s16 LibGearInterpolateSine(s16 angle, s16 divisor, s16 offset);
s16 LibGearInterpolateRise(s16 a, s16 b, s16 c);
s16 LibGearInterpolateFall(s16 a, s16 b, s16 c);
s16 LibGearInterpolateFallClamped(s16 a, s16 b, s16 c);

extern u32 g_LibGearDirectKeyframes;
extern u16 g_LibGearModelBitMask;
extern u16 g_LibGearCurrentModelIndex;
extern s32 g_LibGearPendingFrameCount;
extern s16 g_LibGearSwingAngle;
extern s16 g_LibGearSwingScale;

void LibGearRenderModelWithEffects(Model* pModel, MATRIX* pViewMatrix, MATRIX* pLightMatrix, s32 renderMode, s32 frameStep, u_long* pOt, s32 packetIndex);
void LibGearUpdateModelAttachment(Model* pModel);
extern LibGearTrailPool g_LibGearTrailPool;

ModelMesh* LibGearInitializeMesh(ModelFileHeader* pModelFile, ModelMesh* pMesh) {
    u_int numParts;
    int i;

    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);
    numParts = ModelResolvePointers(pModelFile);
    pMesh->pParts = HeapAlloc(numParts * sizeof(ModelPart*), 0x0);
    pMesh->numParts = numParts;
    if (pMesh->pParts != NULL) {
        for (i = 0; i < numParts; i++) {
            pMesh->pParts[i] = &pModelFile->modelParts[i];
        }
    }
    return pMesh;
}

ModelJoint* LibGearInitializeSkeleton(ModelMesh* pMesh, ModelJointEntry* pJointEntries, s32 packetMode, s32 hasTexture, s16 texX, s16 texY, s16 clutX, s16 clutY) {
    int i;
    int numJoints;
    u_short jointIndex;
    u_short parentIndex;
    ModelJointEntry* pCurJointEntry;
    ModelJoint* pSkeleton;
    ModelJoint* pCurJoint;

    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);
    
    pCurJointEntry = pJointEntries;
    jointIndex = pCurJointEntry->partIndex;
    numJoints = 0;
    while (jointIndex < pMesh->numParts || jointIndex == LIBGEAR_JOINT_INDEX_NONE) {
        pCurJointEntry++;
        jointIndex = pCurJointEntry->partIndex;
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
    jointIndex = pCurJointEntry->partIndex;
    parentIndex = pCurJointEntry->parentIndex;

    // Root bone / joint
    pSkeleton[0].doTransform = TRUE;
    pSkeleton[0].doRotate = TRUE;
    pSkeleton[0].useRotOrderYXZ = 1;
    pSkeleton[0].scale.vx = 0x1000;
    pSkeleton[0].scale.vy = 0x1000;
    pSkeleton[0].scale.vz = 0x1000;
    pSkeleton[0].pParent = NULL;
    pSkeleton[0].doRender = 0;
    pSkeleton[0].partIndex = LIBGEAR_JOINT_INDEX_NONE;
    pSkeleton[0].jointCountOrIndex = numJoints;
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
  
    while (jointIndex < pMesh->numParts || jointIndex == LIBGEAR_JOINT_INDEX_NONE) {
        if (parentIndex == LIBGEAR_PARENT_INDEX_NONE) {
            pCurJoint->pParent = NULL;
        } else {
            pCurJoint->pParent = &pSkeleton[parentIndex] + 1;
        }
        
        pCurJoint->jointCountOrIndex = i++;
        pCurJoint->doTransform = TRUE;
        pCurJoint->doRotate = TRUE;
        pCurJoint->doRender = 1;
        pCurJoint->scale.vx = 0x1000;
        pCurJoint->scale.vy = 0x1000;
        pCurJoint->scale.vz = 0x1000;
        pCurJoint->useRotOrderYXZ = 0;
        pCurJoint->scale.pad = 0;
        pCurJoint->partIndex = jointIndex;
    
        if (jointIndex != LIBGEAR_JOINT_INDEX_NONE) {
            // Allocate model packets
            ModelAllocatePackets(pMesh->pParts[jointIndex], &pCurJoint->pModelPacketBuffer, &pCurJoint->pCurModelPacket);
            if (pCurJoint->pModelPacketBuffer == NULL) {
                LibGearFreeModelSkeleton(pSkeleton);
                return NULL;
            }
    
            if (hasTexture) {
                ModelPacketSetBaseTexPage(texX, texY);
                ModelPacketSetBaseClut(clutX, clutY);
            }
    
            // Initialize model packets
            ModelInitializePacket(pMesh->pParts[jointIndex], pCurJoint->pModelPacketBuffer, packetMode);
            memcpy(pCurJoint->pCurModelPacket, pCurJoint->pModelPacketBuffer, pMesh->pParts[jointIndex]->modelPacketSize);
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
        
        jointIndex = pCurJointEntry->partIndex;
        parentIndex = pCurJointEntry->parentIndex;
    }
    
    return pSkeleton;
}

// Computes the local and global transform matrices for the joints of a skeleton
unsigned LibGearComputeJointMatrices(ModelJoint* pJoint, int scale) {
    ModelJoint* pSkeleton = pJoint;
    MATRIX* pScratch = (MATRIX*)PSX_SCRATCH;
    unsigned i;
    unsigned jointCount;

    pJoint->globalTransform.t[0] = pJoint->translation.x;
    pJoint->globalTransform.t[1] = pJoint->translation.y;
    pJoint->globalTransform.t[2] = pJoint->translation.z;

    jointCount = pJoint->jointCountOrIndex;

    if (pJoint->useRotOrderYXZ != 0) {
        RotMatrixYXZ(&pJoint->rotation, &pJoint->globalTransform);
    } else {
        RotMatrix(&pJoint->rotation, &pJoint->globalTransform);
    }

    pScratch->m[0][0] = (scale * pJoint->scale.vx) >> 0xC;
    pScratch->m[0][1] = 0;
    pScratch->m[0][2] = 0;
    pScratch->m[1][0] = 0;
    pScratch->m[1][1] = (scale * pJoint->scale.vy) >> 0xC;
    pScratch->m[1][2] = 0;
    pScratch->m[2][0] = 0;
    pScratch->m[2][1] = 0;
    pScratch->m[2][2] = (scale * pJoint->scale.vz) >> 0xC;

    MulMatrix0(&pJoint->globalTransform, pScratch, &pJoint->localTransform);

    pJoint->localTransform.t[0] = pJoint->globalTransform.t[0];
    pJoint->localTransform.t[1] = pJoint->globalTransform.t[1];
    pJoint->localTransform.t[2] = pJoint->globalTransform.t[2];

    for (i = 1; i < jointCount; i++) {
        pJoint++;

        if (pJoint->doRotate) {
            if (pJoint->useRotOrderYXZ != 0) {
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

    for(i = 1; i < jointCount; i++) {
        pSkeleton++;
        pSkeleton->doTransform = FALSE;
    }

    return jointCount;
}

unsigned LibGearComputeScaledJointMatrices(ModelJoint* pJoint, int scale) {
    ModelJoint* pSkeleton = pJoint;
    MATRIX* pScratch = (MATRIX*)PSX_SCRATCH;
    unsigned i;
    unsigned jointCount;

    pJoint->globalTransform.t[0] = pJoint->translation.x;
    pJoint->globalTransform.t[1] = pJoint->translation.y;
    pJoint->globalTransform.t[2] = pJoint->translation.z;

    jointCount = pJoint->jointCountOrIndex;

    if (pJoint->useRotOrderYXZ != 0) {
        RotMatrixYXZ(&pJoint->rotation, &pJoint->globalTransform);
    } else {
        RotMatrix(&pJoint->rotation, &pJoint->globalTransform);
    }

    pScratch->m[0][0] = (scale * pJoint->scale.vx) >> 0xC;
    pScratch->m[0][1] = 0;
    pScratch->m[0][2] = 0;
    pScratch->m[1][0] = 0;
    pScratch->m[1][1] = (scale * pJoint->scale.vy) >> 0xC;
    pScratch->m[1][2] = 0;
    pScratch->m[2][0] = 0;
    pScratch->m[2][1] = 0;
    pScratch->m[2][2] = (scale * pJoint->scale.vz) >> 0xC;

    MulMatrix0(&pJoint->globalTransform, pScratch, &pJoint->localTransform);

    pJoint->localTransform.t[0] = pJoint->globalTransform.t[0];
    pJoint->localTransform.t[1] = pJoint->globalTransform.t[1];
    pJoint->localTransform.t[2] = pJoint->globalTransform.t[2];

    for (i = 1; i < jointCount; i++) {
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
            MATRIX* pLocalScratch = (MATRIX*)PSX_SCRATCH;

            if (pJoint->useRotOrderYXZ != 0) {
                RotMatrixYXZ(&pJoint->rotation, &pJoint->localTransform);
            } else {
                RotMatrix(&pJoint->rotation, &pJoint->localTransform);
            }

            pLocalScratch->m[0][0] = pJoint->scale.vx;
            pLocalScratch->m[0][1] = 0;
            pLocalScratch->m[0][2] = 0;
            pLocalScratch->m[1][0] = 0;
            pLocalScratch->m[1][1] = pJoint->scale.vy;
            pLocalScratch->m[1][2] = 0;
            pLocalScratch->m[2][0] = 0;
            pLocalScratch->m[2][1] = 0;
            pLocalScratch->m[2][2] = pJoint->scale.vz;

            MulMatrix0(&pJoint->localTransform, pLocalScratch, &pJoint->localTransform);

            if (pJoint->pParent != NULL) {
                pLocalScratch->m[0][0] = 0x1000000 / pJoint->pParent->scale.vx;
                pLocalScratch->m[0][1] = 0;
                pLocalScratch->m[0][2] = 0;
                pLocalScratch->m[1][0] = 0;
                pLocalScratch->m[1][1] = 0x1000000 / pJoint->pParent->scale.vy;
                pLocalScratch->m[1][2] = 0;
                pLocalScratch->m[2][0] = 0;
                pLocalScratch->m[2][1] = 0;
                pLocalScratch->m[2][2] = 0x1000000 / pJoint->pParent->scale.vz;

                MulMatrix0(pLocalScratch, &pJoint->localTransform, &pJoint->localTransform);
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

    for (i = 1; i < jointCount; i++) {
        pSkeleton++;
        pSkeleton->doRotate = FALSE;
        pSkeleton->doTransform = FALSE;
    }

    return jointCount;
}
void LibGearNoOp(void) {}

void LibGearRenderModel(ModelMesh* pMesh, ModelJoint* pSkeleton, MATRIX* pViewMatrix, MATRIX* pLightMatrix, s32 renderMode, s32 pOt, s32 packetIndex) {
    MATRIX* pScratch = (MATRIX*)PSX_SCRATCH;
    MATRIX* pLightScratch = &pScratch[1];
    MATRIX* pViewScratch = &pScratch[2];
    MATRIX* pMatrix = pScratch;
    u_int jointCount;
    u_int i;

    MulMatrix0(pLightMatrix, &pSkeleton->globalTransform, pLightScratch);
    CompMatrix(pViewMatrix, &pSkeleton->localTransform, pViewScratch);

    jointCount = pSkeleton->jointCountOrIndex;
    pSkeleton++;

    for (i = 1; i < jointCount; i++) {
        if (pSkeleton->partIndex != LIBGEAR_JOINT_INDEX_NONE) {
            ModelPart* pPart;
            void* pPacket;

            MulMatrix0(pLightScratch, &pSkeleton->globalTransform, pMatrix);
            SetLightMatrix(pMatrix);
            CompMatrix(pViewScratch, &pSkeleton->globalTransform, pMatrix);
            SetRotMatrix(pMatrix);
            SetTransMatrix(pMatrix);

            pPart = pMesh->pParts[pSkeleton->partIndex];
            pPacket = ((void**)&pSkeleton->pModelPacketBuffer)[packetIndex];
            ModelRenderPacket(pPart, pPacket, (u32 *)pOt, renderMode);
        }

        pSkeleton++;
    }
}

void LibGearFreeModelSkeleton(ModelJoint* pSkeleton) {
    int i;
    ModelJoint* pJoint = pSkeleton;

    if (pSkeleton != NULL) {
        for (i = 0; i < pSkeleton->jointCountOrIndex; i++) {
            if (pJoint->pModelPacketBuffer != NULL) {
                HeapFree(pJoint->pModelPacketBuffer);
                pJoint->pModelPacketBuffer = NULL;
                pJoint->pCurModelPacket = NULL;
            }
            pJoint++;
        }
        pSkeleton->jointCountOrIndex = 0;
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

extern s32 LibGearUpdateTextureAnimation(LibGearTextureAnimation* pTexture, s32 frameStep);
extern void LibGearUpdateAndDrawCloth(LibGearCloth* pCloth, SVECTOR* pSway, MATRIX* pViewMatrix, u_long* pOt, s32 packetIndex, s32 scale, s16 ground);

// Draws one model: ground shadow, joints, hanging strips (LibGearUpdateAndDrawCloth), animated textures and
// the weapon trails. The first pSkeleton doubles as the joint cursor.
void LibGearRenderModelWithEffects(Model* pModel, MATRIX* pViewMatrix, MATRIX* pLightMatrix, s32 renderMode, s32 frameStep, u_long* pOt, s32 packetIndex) {
    ModelJoint* pSkeleton;
    ModelMesh* pMesh;
    LibGearCloth* pCloth;
    LibGearTextureAnimation* pTexture;
    LibGearTrail* pTrail;
    LibGearClothSphere* pSphere;
    DVECTOR* pPointA;
    DVECTOR* pPointB;
    DVECTOR* pPrevA;
    DVECTOR* pPrevB;
    POLY_FT4* pShadow;
    SVECTOR svec;
    VECTOR vec;
    s32 oldSlot;
    VECTOR trans;
    s32 otz; // shallowest corner depth
    s32 cornerOtz;
    ModelJoint* pRoot;
    u16 modelScale;
    MATRIX* pScratch = (MATRIX*)PSX_SCRATCH;
    MATRIX* pLightScratch = &pScratch[1];
    MATRIX* pViewScratch = &pScratch[2];
    s32 shadowScale;
    u16 bank; // the quad bank the 2D/3D paths pick from the entry's slot
    u_int jointCount;
    s32 i;
    s32 j;

    if (pModel->doUpdate == 0) {
        return;
    }

    pSkeleton = pModel->pSkeleton;
    pMesh = pModel->pMesh;
    modelScale = pModel->scale;
    jointCount = pSkeleton->jointCountOrIndex;
    pRoot = pModel->pSkeleton;

    CompMatrix(pViewMatrix, &pSkeleton->localTransform, pViewScratch);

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
        RotMatrix(&svec, pLightScratch);

        pLightScratch->t[0] = trans.vx;
        pLightScratch->t[1] = pModel->groundY;
        pLightScratch->t[2] = trans.vz;

        // Retail composes the view matrix with the shadow scratch in place, not
        // with the root joint's globalTransform: the call site carries two
        // materialised 0x1F800020 immediates (a1 and a2).
        CompMatrix(pViewMatrix, pLightScratch, pLightScratch);

        shadowScale = pModel->scale - (pModel->groundY - pModel->pSkeleton->translation.y) / 4;
        if (shadowScale < 0) {
            shadowScale = 0;
        }

        pScratch->m[0][0] = shadowScale;
        pScratch->m[0][1] = 0;
        pScratch->m[0][2] = 0;
        pScratch->m[1][0] = 0;
        pScratch->m[1][1] = shadowScale;
        pScratch->m[1][2] = 0;
        pScratch->m[2][0] = 0;
        pScratch->m[2][1] = 0;
        pScratch->m[2][2] = shadowScale;

        MulMatrix(pLightScratch, pScratch);
        SetRotMatrix(pLightScratch);
        SetTransMatrix(pLightScratch);

        svec.vx = pModel->width;
        svec.vy = 0;
        svec.vz = pModel->depth;
        gte_ldv0(&svec);
        gte_rtps();
        pShadow = &pModel->polys[packetIndex];
        gte_stsxy2((u_long*)&pShadow->x0);
        gte_stszotz(&otz);

        svec.vx = -pModel->width;
        gte_ldv0(&svec);
        gte_rtps();
        gte_stsxy2((u_long*)&pShadow->x1);
        gte_stszotz(&cornerOtz);
        if (cornerOtz < otz) {
            otz = cornerOtz;
        }

        svec.vx = pModel->width;
        svec.vz = -pModel->depth;
        gte_ldv0(&svec);
        gte_rtps();
        gte_stsxy2((u_long*)&pShadow->x2);
        gte_stszotz(&cornerOtz);
        if (cornerOtz < otz) {
            otz = cornerOtz;
        }

        svec.vx = -pModel->width;
        gte_ldv0(&svec);
        gte_rtps();
        gte_stsxy2((u_long*)&pShadow->x3);
        gte_stszotz(&cornerOtz);
        if (cornerOtz < otz) {
            otz = cornerOtz;
        }

        otz >>= g_GfxOTDepthShift;
        addPrim(&pOt[otz], &pModel->polys[packetIndex]);
        if (otz >= 0x2D9) {
            otz = 0x2D8;
        }
        pModel->depthShade = LIBGEAR_DEPTH_SHADE_MAX - otz / 8;
    }

    MulMatrix0(pLightMatrix, &pSkeleton->globalTransform, pLightScratch);

    pSkeleton++;
    for (i = 1; i < jointCount; i++, pSkeleton++) {
        if (pSkeleton->partIndex != LIBGEAR_JOINT_INDEX_NONE && pSkeleton->doRender != 0) {
            MulMatrix0(pLightScratch, &pSkeleton->globalTransform, pScratch);
            SetLightMatrix(pScratch);
            CompMatrix(pViewScratch, &pSkeleton->globalTransform, pScratch);

            if (pSkeleton->scale.pad > 0) {
                pScratch->m[0][0] = pModel->scale;
                pScratch->m[0][2] = 0;
                pScratch->m[1][0] = 0;
                pScratch->m[1][2] = 0;
                pScratch->m[2][0] = 0;
                pScratch->m[2][2] = pModel->scale;

                if (pSkeleton->scale.pad == 1) {
                    pScratch->m[0][1] = pViewScratch->m[0][1];
                    pScratch->m[1][1] = pViewScratch->m[1][1];
                    pScratch->m[2][1] = pViewScratch->m[2][1];
                } else {
                    pScratch->m[0][1] = 0;
                    pScratch->m[1][1] = pModel->scale;
                    pScratch->m[2][1] = 0;
                }
            }

            SetRotMatrix(pScratch);
            SetTransMatrix(pScratch);

            ModelRenderPacket(
                pMesh->pParts[pSkeleton->partIndex],
                ((void**)&pSkeleton->pModelPacketBuffer)[packetIndex],
                pOt,
                renderMode
            );
        }
    }

    pCloth = pModel->pCloths;
    for (i = 0; i < pModel->numCloths; pCloth++, i++) {
        VECTOR proj;
        SVECTOR sway;

        if (pCloth->jointIndex < 0) {
            continue;
        }

        sway.vx = -g_LibGearSwingScale * rsin(pRoot->rotation.vy + LIBGEAR_QUARTER_TURN) / 0x1000;
        sway.vz = g_LibGearSwingScale * rcos(pRoot->rotation.vy + LIBGEAR_QUARTER_TURN) / 0x1000;
        sway.vy = pModel->swingOffsetY;

        CompMatrix(&pRoot->localTransform, &pRoot[pCloth->jointIndex].globalTransform, pScratch);
        SetRotMatrix(pScratch);
        SetTransMatrix(pScratch);

        for (j = 0; j < pCloth->numVectors; j++) {
            gte_ldv0(&pCloth->pVectors[j]);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl(&proj);

            pCloth->pPoints[j]->x = proj.vx;
            pCloth->pPoints[j]->y = proj.vy;
            pCloth->pPoints[j]->z = proj.vz;
        }

        pSphere = pCloth->pSpheres;
        for (j = 0; j < pCloth->numSpheres; j++, pSphere++) {
            CompMatrix(&pRoot->localTransform, &pRoot[pSphere->vector.pad].globalTransform, pScratch);
            SetRotMatrix(pScratch);
            SetTransMatrix(pScratch);

            gte_ldv0(&pSphere->vector);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl(&proj);

            pSphere->x = proj.vx;
            pSphere->y = proj.vy;
            pSphere->z = proj.vz;
        }

        LibGearUpdateAndDrawCloth(pCloth, &sway, pViewMatrix, pOt, packetIndex, modelScale, pModel->groundY);
    }

    pTexture = pModel->pTextures;
    for (i = 0; i < pModel->numTextures; i++, pTexture++) {
        LibGearUpdateTextureAnimation(pTexture, frameStep);
    }

    pTrail = pModel->pTrails;
    for (i = 0; i < pModel->numTrails; i++) {
        if (pTrail->jointIndex >= 0) {
            pTrail->slot = (pTrail->slot - 1) & 7;

            if (pTrail->is3D == 0) {
                CompMatrix(pViewScratch, &pRoot[pTrail->jointIndex].globalTransform, pScratch);
                SetRotMatrix(pScratch);
                SetTransMatrix(pScratch);

                gte_ldv0(&pTrail->sourceA);
                gte_rtps();
                gte_stsxy2((u_long*)&pTrail->screenA[pTrail->slot]);

                gte_ldv0(&pTrail->sourceB);
                gte_rtps();
                gte_stsxy2((u_long*)&pTrail->screenB[pTrail->slot]);

                pTrail->age++;
                if (pTrail->age == 0) {
                    continue;
                }

                if (pTrail->numFrames < pTrail->age || pTrail->pQuad == NULL) {
                    pTrail->age = 1;
                    pTrail->pQuad = LibGearAllocTrailQuad(pTrail->pQuadPool, pTrail->isSemiTrans);
                    pTrail->pQuad->is3D = 0;
                    pTrail->pQuad->age = 0;
                    pTrail->pQuad->lifetime = pTrail->lifetime;
                    pTrail->pQuad->red = pTrail->red;
                    pTrail->pQuad->green = pTrail->green;
                    pTrail->pQuad->blue = pTrail->blue;
                    pTrail->pQuad->redDelta = pTrail->redDelta;
                    pTrail->pQuad->greenDelta = pTrail->greenDelta;
                    pTrail->pQuad->blueDelta = pTrail->blueDelta;

                    oldSlot = (pTrail->slot + pTrail->age) & 7;
                    pTrail->pQuad->x0 = (oldSlot + pTrail->screenA)->vx;
                    pTrail->pQuad->y0 = (oldSlot + pTrail->screenA)->vy;
                    pTrail->pQuad->x2 = (oldSlot + pTrail->screenB)->vx;
                    pTrail->pQuad->y2 = (oldSlot + pTrail->screenB)->vy;
                }

                pTrail->pQuad->x1 = (pTrail->slot + pTrail->screenA)->vx;
                pTrail->pQuad->y1 = (pTrail->slot + pTrail->screenA)->vy;
                pTrail->pQuad->x3 = (pTrail->slot + pTrail->screenB)->vx;
                pTrail->pQuad->y3 = (pTrail->slot + pTrail->screenB)->vy;
            } else {
                CompMatrix(&pRoot->localTransform, &pRoot[pTrail->jointIndex].globalTransform, pScratch);
                SetRotMatrix(pScratch);
                SetTransMatrix(pScratch);

                bank = pTrail->slot & 1;
                pPointA = &pTrail->screenA[4 * bank];
                pPointB = &pTrail->screenB[4 * bank];

                gte_ldv0(&pTrail->sourceA);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(pPointA);

                gte_ldv0(&pTrail->sourceB);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(pPointB);

                pTrail->age++;
                if (pTrail->age == 0) {
                    continue;
                }

                if (pTrail->numFrames < pTrail->age || pTrail->pQuad == NULL) {
                    pTrail->age = 1;
                    pTrail->pQuad = LibGearAllocTrailQuad(pTrail->pQuadPool, pTrail->isSemiTrans);
                    pTrail->pQuad->is3D = 1;
                    pTrail->pQuad->age = 0;
                    pTrail->pQuad->lifetime = pTrail->lifetime;
                    pTrail->pQuad->red = pTrail->red;
                    pTrail->pQuad->green = pTrail->green;
                    pTrail->pQuad->blue = pTrail->blue;
                    pTrail->pQuad->redDelta = pTrail->redDelta;
                    pTrail->pQuad->greenDelta = pTrail->greenDelta;
                    pTrail->pQuad->blueDelta = pTrail->blueDelta;

                    pPrevA = &pTrail->screenA[4 * (1 - bank)];
                    pPrevB = &pTrail->screenB[4 * (1 - bank)];

                    pTrail->pQuad->x0 = pPrevA[0].vx;
                    pTrail->pQuad->y0 = pPrevA[1].vx;
                    pTrail->pQuad->z0 = pPrevA[2].vx;
                    pTrail->pQuad->x2 = pPrevB[0].vx;
                    pTrail->pQuad->y2 = pPrevB[1].vx;
                    pTrail->pQuad->z2 = pPrevB[2].vx;
                }

                pTrail->pQuad->x1 = pPointA[0].vx;
                pTrail->pQuad->y1 = pPointA[1].vx;
                pTrail->pQuad->z1 = pPointA[2].vx;
                pTrail->pQuad->x3 = pPointB[0].vx;
                pTrail->pQuad->y3 = pPointB[1].vx;
                pTrail->pQuad->z3 = pPointB[2].vx;
            }
        }
        pTrail++;
    }
}

// Steps every joint's queued rotation, translation and scale object by one frame. Returns the
// LIBGEAR_JOINT_UPDATE_* bits: the low byte for objects of type objectType, the next for any.
s32 LibGearUpdateJointObjects(LibGearJointObjectPool* pList, ModelJoint* pSkeleton, u32 objectType, s32 scale) {
    s32 result;
    JointObject* pObject;
    LibGearJointObject* pTween; // pObject seen as an interpolation
    u32 i;
    u32 jointCount;
    s16 frame;
    u8* pCursor;
    u8 rotationOpcode;
    u8 translationOpcode;
    u8 scaleCommand;
    s8 delta;
    u8 lowByte;
    SVECTOR offset;
    VECTOR moved;
    s32 dist;
    s32 angle;
    s32 maxStep;
    s32 moveX;
    s32 moveY;
    s32 moveZ;
    s32 value;

    result = 0;
    jointCount = pSkeleton->jointCountOrIndex;

    for (i = 0; i < jointCount; i++, pSkeleton++) {

        // Rotation channel
        if (pSkeleton->pRotationObject != NULL) {
            pObject = (JointObject*)pSkeleton->pRotationObject;
            rotationOpcode = pObject->opcode;

            switch (rotationOpcode & LIBGEAR_JOINT_OPCODE_MASK) {
            case LIBGEAR_JOINT_OBJECT_SET:
                pCursor = pObject->value.script.pCursor;
                if (!(rotationOpcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    pSkeleton->rotation.vx = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                }
                if (!(rotationOpcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    pSkeleton->rotation.vy = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                }
                if (!(rotationOpcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    pSkeleton->rotation.vz = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_RELATIVE:
                if (!(rotationOpcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    delta = *(s8*)pObject->value.script.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->rotation.vx += delta;
                    } else {
                        pCursor = pObject->value.script.pCursor;
                        pObject->value.script.pCursor++;
                        lowByte = pCursor[0];
                        pObject->value.script.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        value = lowByte | (delta << 8);
                        pSkeleton->rotation.vx = value;
                    }
                }
                if (!(rotationOpcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    delta = *(s8*)pObject->value.script.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->rotation.vy += delta;
                    } else {
                        pCursor = pObject->value.script.pCursor;
                        pObject->value.script.pCursor++;
                        lowByte = pCursor[0];
                        pObject->value.script.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        value = lowByte | (delta << 8);
                        pSkeleton->rotation.vy = value;
                    }
                }
                if (!(rotationOpcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    delta = *(s8*)pObject->value.script.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->rotation.vz += delta;
                    } else {
                        pCursor = pObject->value.script.pCursor;
                        pObject->value.script.pCursor++;
                        lowByte = pCursor[0];
                        pObject->value.script.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        value = lowByte | (delta << 8);
                        pSkeleton->rotation.vz = value;
                    }
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ADD:
                pCursor = pObject->value.script.pCursor;
                if (!(rotationOpcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    pSkeleton->rotation.vx += *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                }
                if (!(rotationOpcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    pSkeleton->rotation.vy += *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                }
                if (!(rotationOpcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    pSkeleton->rotation.vz += *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                }
                break;

            case LIBGEAR_JOINT_OPCODE_INTERPOLATE:
                pTween = (LibGearJointObject*)pObject;
                frame = pTween->curFrame + 1;
                pSkeleton->rotation.vx = pTween->startX +
                    (pTween->targetX * frame) / pTween->endFrame;
                pSkeleton->rotation.vy = pTween->startY +
                    (pTween->targetY * frame) / pTween->endFrame;
                pSkeleton->rotation.vz = pTween->startZ +
                    (pTween->targetZ * frame) / pTween->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP: {
                s16 dx;
                s16 dy;
                s16 dz;

                pTween = (LibGearJointObject*)pObject;
                dx = (pTween->targetX - pSkeleton->rotation.vx) / pTween->endFrame;
                dy = (pTween->targetY - pSkeleton->rotation.vy) / pTween->endFrame;
                dz = (pTween->targetZ - pSkeleton->rotation.vz) / pTween->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pTween->curFrame = pTween->endFrame;
                    pSkeleton->rotation.vx = pTween->targetX;
                    pSkeleton->rotation.vy = pTween->targetY;
                    pSkeleton->rotation.vz = pTween->targetZ;
                } else {
                    pSkeleton->rotation.vx += dx;
                    pSkeleton->rotation.vy += dy;
                    pSkeleton->rotation.vz += dz;
                    pObject->curFrame = 0;
                }
                break;
            }

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pTween = (LibGearJointObject*)pObject;
                pTween->startX += pTween->targetX;
                pSkeleton->rotation.vx += pTween->startX;
                pTween->startY += pTween->targetY;
                pSkeleton->rotation.vy += pTween->startY;
                pTween->startZ += pTween->targetZ;
                pSkeleton->rotation.vz += pTween->startZ;
                break;

            case LIBGEAR_JOINT_OPCODE_MOVE_BASE:
            case LIBGEAR_JOINT_OPCODE_MOVE_BASE + 1:
                pTween = (LibGearJointObject*)pObject;
                moveX = pTween->targetX - pSkeleton->translation.x;
                moveY = pTween->targetY - pSkeleton->translation.y;
                moveZ = pTween->targetZ - pSkeleton->translation.z;
                dist = SquareRoot0((moveX * moveX) + (moveY * moveY) + (moveZ * moveZ)) + 1;
                angle = (ratan2(-moveX, -moveZ) - pSkeleton->rotation.vy) & LIBGEAR_ANGLE_MASK;
                if (angle >= LIBGEAR_ANGLE_HALF_TURN) {
                    angle -= LIBGEAR_ANGLE_FULL_TURN;
                }
                maxStep = pTween->startY +
                    ((dist + pTween->curFrame) * pTween->startZ) /
                        pTween->startX;
                if ((angle < 0 ? -angle : angle) < maxStep) {
                    pSkeleton->rotation.vy += angle;
                } else if (angle >= 0) {
                    pSkeleton->rotation.vy += maxStep;
                } else {
                    pSkeleton->rotation.vy -= maxStep;
                }
                if ((rotationOpcode & LIBGEAR_JOINT_OPCODE_MASK) == LIBGEAR_JOINT_OPCODE_MOVE_BASE) {
                    angle = (ratan2(moveY, SquareRoot0((moveX * moveX) + (moveZ * moveZ))) -
                                pSkeleton->rotation.vx) &
                        LIBGEAR_ANGLE_MASK;
                    if (angle >= LIBGEAR_ANGLE_HALF_TURN) {
                        angle -= LIBGEAR_ANGLE_FULL_TURN;
                    }
                    if ((angle < 0 ? -angle : angle) < maxStep) {
                        pSkeleton->rotation.vx = pSkeleton->rotation.vx + angle;
                    } else if (angle >= 0) {
                        pSkeleton->rotation.vx = pSkeleton->rotation.vx + maxStep;
                    } else {
                        pSkeleton->rotation.vx = pSkeleton->rotation.vx - maxStep;
                    }
                }
                if (pTween->curFrame < LIBGEAR_JOINT_FRAME_ACCUMULATE_MAX) {
                    pTween->curFrame += pTween->endFrame;
                }
                goto rotationDone;
            }

            pObject->curFrame++;
            if (pObject->curFrame >= pObject->endFrame) {
                if (pObject->loops == 0) {
                    if (pObject->objectType == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_FINISHED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_FINISHED_ANY;
                    LibGearFreeJointObject(pList, (LibGearJointObject*)pObject);
                    pSkeleton->pRotationObject = NULL;
                } else {
                    if (pObject->objectType == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_LOOPED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_LOOPED_ANY;
                    if ((rotationOpcode & LIBGEAR_JOINT_OPCODE_MASK) < LIBGEAR_JOINT_OPCODE_INTERPOLATE) {
                        pObject->curFrame = 0;
                        pObject->value.script.pCursor = pObject->value.script.pScript;
                    } else {
                        pObject->curFrame = -1;
                        if ((rotationOpcode & LIBGEAR_JOINT_OPCODE_MASK) == LIBGEAR_JOINT_OBJECT_ACCUMULATE) {
                            pTween->targetX = 0;
                            pTween->targetY = 0;
                            pTween->targetZ = 0;
                        }
                    }
                }
            } else {
                if (pObject->objectType == objectType) {
                    result |= LIBGEAR_JOINT_UPDATE_ADVANCED;
                }
                result |= LIBGEAR_JOINT_UPDATE_ADVANCED_ANY;
            }

        rotationDone:
            pSkeleton->doRotate = TRUE;
            pSkeleton->doTransform = TRUE;
        }

        // Translation channel
        if (pSkeleton->pTranslationObject != NULL) {
            pObject = (JointObject*)pSkeleton->pTranslationObject;
            translationOpcode = pObject->opcode;

            switch (translationOpcode & LIBGEAR_JOINT_OPCODE_MASK) {
            case LIBGEAR_JOINT_OBJECT_SET:
                pCursor = pObject->value.script.pCursor;
                if (!(translationOpcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    pSkeleton->translation.x = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                }
                if (!(translationOpcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    pSkeleton->translation.y = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                }
                if (!(translationOpcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    pSkeleton->translation.z = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_RELATIVE:
                if (!(translationOpcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    delta = *(s8*)pObject->value.script.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->translation.x += delta;
                    } else {
                        pCursor = pObject->value.script.pCursor;
                        pObject->value.script.pCursor++;
                        lowByte = pCursor[0];
                        pObject->value.script.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        pSkeleton->translation.x = lowByte | (delta << 8);
                    }
                }
                if (!(translationOpcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    delta = *(s8*)pObject->value.script.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->translation.y += delta;
                    } else {
                        pCursor = pObject->value.script.pCursor;
                        pObject->value.script.pCursor++;
                        lowByte = pCursor[0];
                        pObject->value.script.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        pSkeleton->translation.y = lowByte | (delta << 8);
                    }
                }
                if (!(translationOpcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    delta = *(s8*)pObject->value.script.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->translation.z += delta;
                    } else {
                        pCursor = pObject->value.script.pCursor;
                        pObject->value.script.pCursor++;
                        lowByte = pCursor[0];
                        pObject->value.script.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        pSkeleton->translation.z = lowByte | (delta << 8);
                    }
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ADD:
                pCursor = pObject->value.script.pCursor;
                if (!(translationOpcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    offset.vx = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                } else {
                    offset.vx = 0;
                }
                if (!(translationOpcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    offset.vy = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                } else {
                    offset.vy = 0;
                }
                if (!(translationOpcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    offset.vz = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.script.pCursor += 2;
                } else {
                    offset.vz = 0;
                }
                offset.vx = (offset.vx * pSkeleton->scale.vx) >> 12;
                offset.vy = (offset.vy * pSkeleton->scale.vy) >> 12;
                offset.vz = (offset.vz * pSkeleton->scale.vz) >> 12;
                ApplyMatrix(&pSkeleton->globalTransform, &offset, &moved);
                pSkeleton->translation.x += (scale * moved.vx) >> 12;
                pSkeleton->translation.y += (scale * moved.vy) >> 12;
                pSkeleton->translation.z += (scale * moved.vz) >> 12;
                break;

            case LIBGEAR_JOINT_OPCODE_INTERPOLATE:
                pTween = (LibGearJointObject*)pObject;
                frame = pTween->curFrame + 1;
                pSkeleton->translation.x = pTween->startX +
                    (pTween->targetX * frame) / pTween->endFrame;
                pSkeleton->translation.y = pTween->startY +
                    (pTween->targetY * frame) / pTween->endFrame;
                pSkeleton->translation.z = pTween->startZ +
                    (pTween->targetZ * frame) / pTween->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP: {
                s16 dx;
                s16 dy;
                s16 dz;

                pTween = (LibGearJointObject*)pObject;
                dx = (pTween->targetX - pSkeleton->translation.x) / pTween->endFrame;
                dy = (pTween->targetY - pSkeleton->translation.y) / pTween->endFrame;
                dz = (pTween->targetZ - pSkeleton->translation.z) / pTween->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pTween->curFrame = pTween->endFrame;
                    pSkeleton->translation.x = pTween->targetX;
                    pSkeleton->translation.y = pTween->targetY;
                    pSkeleton->translation.z = pTween->targetZ;
                } else {
                    pSkeleton->translation.x += dx;
                    pSkeleton->translation.y += dy;
                    pSkeleton->translation.z += dz;
                    pObject->curFrame = 0;
                }
                break;
            }

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pTween = (LibGearJointObject*)pObject;
                pTween->startX += pTween->targetX;
                pSkeleton->translation.x += pTween->startX;
                pTween->startY += pTween->targetY;
                pSkeleton->translation.y += pTween->startY;
                pTween->startZ += pTween->targetZ;
                pSkeleton->translation.z += pTween->startZ;
                break;
            }

            pObject->curFrame++;
            if (pObject->curFrame >= pObject->endFrame) {
                if (pObject->loops == 0) {
                    if (pObject->objectType == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_FINISHED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_FINISHED_ANY;
                    LibGearFreeJointObject(pList, (LibGearJointObject*)pObject);
                    pSkeleton->pTranslationObject = NULL;
                } else {
                    if (pObject->objectType == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_LOOPED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_LOOPED_ANY;
                    if ((translationOpcode & LIBGEAR_JOINT_OPCODE_MASK) < LIBGEAR_JOINT_OPCODE_INTERPOLATE) {
                        pObject->curFrame = 0;
                        pObject->value.script.pCursor = pObject->value.script.pScript;
                    } else {
                        pObject->curFrame = -1;
                        if ((translationOpcode & LIBGEAR_JOINT_OPCODE_MASK) == LIBGEAR_JOINT_OBJECT_ACCUMULATE) {
                            pTween->targetX = 0;
                            pTween->targetY = 0;
                            pTween->targetZ = 0;
                        }
                    }
                }
            } else {
                if (pObject->objectType == objectType) {
                    result |= LIBGEAR_JOINT_UPDATE_ADVANCED;
                }
                result |= LIBGEAR_JOINT_UPDATE_ADVANCED_ANY;
            }

            pSkeleton->doTransform = TRUE;
        }

        // Scale channel; it has no script form, so its opcode starts at the interpolation
        if (pSkeleton->pScaleObject != NULL) {
            pObject = (JointObject*)pSkeleton->pScaleObject;
            scaleCommand = pObject->opcode & LIBGEAR_JOINT_OPCODE_MASK;
            switch (scaleCommand) {
            case LIBGEAR_JOINT_OPCODE_INTERPOLATE:
                pTween = (LibGearJointObject*)pObject;
                frame = pTween->curFrame + 1;
                pSkeleton->scale.vx = pTween->startX +
                    (pTween->targetX * frame) / pTween->endFrame;
                pSkeleton->scale.vy = pTween->startY +
                    (pTween->targetY * frame) / pTween->endFrame;
                pSkeleton->scale.vz = pTween->startZ +
                    (pTween->targetZ * frame) / pTween->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP: {
                s16 dx;
                s16 dy;
                s16 dz;

                pTween = (LibGearJointObject*)pObject;
                dx = (pTween->targetX - pTween->startX) /
                    pTween->endFrame;
                dy = (pTween->targetY - pTween->startY) /
                    pTween->endFrame;
                dz = (pTween->targetZ - pTween->startZ) /
                    pTween->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pTween->curFrame = pTween->endFrame;
                    pSkeleton->scale.vx = pTween->targetX;
                    pSkeleton->scale.vy = pTween->targetY;
                    pSkeleton->scale.vz = pTween->targetZ;
                } else {
                    pTween->startX += dx;
                    pTween->startY += dy;
                    pTween->startZ += dz;
                    pSkeleton->scale.vx = pTween->startX;
                    pSkeleton->scale.vy = pTween->startY;
                    pSkeleton->scale.vz = pTween->startZ;
                    pObject->curFrame = 0;
                }
                break;
            }

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pTween = (LibGearJointObject*)pObject;
                pTween->startX += pTween->targetX;
                pSkeleton->scale.vx += pTween->startX;
                pTween->startY += pTween->targetY;
                pSkeleton->scale.vy += pTween->startY;
                pTween->startZ += pTween->targetZ;
                pSkeleton->scale.vz += pTween->startZ;
                break;
            }

            pObject->curFrame++;
            if (pObject->curFrame >= pObject->endFrame) {
                if (pObject->loops == 0) {
                    if (pObject->objectType == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_FINISHED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_FINISHED_ANY;
                    LibGearFreeJointObject(pList, (LibGearJointObject*)pObject);
                    pSkeleton->pScaleObject = NULL;
                } else {
                    if (pObject->objectType == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_LOOPED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_LOOPED_ANY;
                    pObject->curFrame = -1;
                    if (scaleCommand == LIBGEAR_JOINT_OBJECT_ACCUMULATE) {
                        pTween->targetX = 0;
                        pTween->targetY = 0;
                        pTween->targetZ = 0;
                    }
                }
            } else {
                if (pObject->objectType == objectType) {
                    result |= LIBGEAR_JOINT_UPDATE_ADVANCED;
                }
                result |= LIBGEAR_JOINT_UPDATE_ADVANCED_ANY;
            }

            pSkeleton->doRotate = TRUE;
            pSkeleton->doTransform = TRUE;
        }
    }

    return result;
}
















// Applies one keyframe-block frame to every joint but the root. Same function as
// battle/main/misc21's BattleApplyKeyframeFrame: the s32 return and the
// single `i` carrying the block's type test are what make retail's epilogue
// (`andi v0,count,0xFFFF` in the loop's back-edge delay slot) come out.
s32 LibGearApplyKeyframeFrame(ModelJoint* pSkeleton, s16* pFrame) {
    ModelJoint* pJoint;
    LibGearJointObject* pObject;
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
    count = pSkeleton->jointCountOrIndex - 1;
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
                if (pObject == NULL || pObject->objectType != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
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
                if (pObject == NULL || pObject->objectType != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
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



// Starts a tween of every joint towards the pose at pBlock, numFrames long.
s32 LibGearSetupPoseTween(LibGearJointObjectPool* pList, ModelJoint* pSkeleton, KeyframeBlock* pBlock, s32 numFrames,
                  s32 absolute, s32 loops, s32 objectType) {
    LibGearJointObject* pObject;
    LibGearJointObject* pStaleObject;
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

    loops &= 0x1;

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

    count = pSkeleton->jointCountOrIndex - 1;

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
                    if (pObject->objectType == LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                        goto skipRotation;
                    }
                } else {
                    pObject = LibGearAllocJointObject(pList);
                }

                if (pObject != NULL) {
                    pObject->inUse = 1;
                    pObject->loops = loops;
                    pObject->opcode = absolute + LIBGEAR_JOINT_OPCODE_INTERPOLATE;
                    pObject->objectType = objectType;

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
        if (pStaleObject != NULL && pStaleObject->objectType != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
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
                    if (pObject->objectType == LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                        goto skipTranslation;
                    }
                } else {
                    pObject = LibGearAllocJointObject(pList);
                }

                if (pObject != NULL) {
                    pObject->inUse = 1;
                    pObject->loops = loops;
                    pObject->opcode = absolute + LIBGEAR_JOINT_OPCODE_INTERPOLATE;
                    pObject->objectType = objectType;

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
        if (pStaleObject != NULL && pStaleObject->objectType != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
            LibGearFreeJointObject(pList, pStaleObject);
            pJoint->pTranslationObject = NULL;
        }

    skipTranslation:;
    }

    return count;
}
















void LibGearReleaseJointObjects(LibGearJointObjectPool* pList, ModelJoint* pSkeleton, s32 jointIndex, s32 flags) {
    if (jointIndex < pSkeleton->jointCountOrIndex) {
        pSkeleton += jointIndex;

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

void* LibGearInitializeJointObjectPool(LibGearJointObjectPool* pPool, int numObjects) {
    if (numObjects <= 0) {
        return NULL;
    }

    pPool->numObjects = numObjects;
    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);
    pPool->pObjects = HeapAlloc(numObjects * sizeof(LibGearJointObject), 0x0);
    if (pPool->pObjects) {
        LibGearResetJointObjectPool(pPool);
        return pPool;
    }
    
    return NULL;
}

void LibGearFreeJointObjectPool(LibGearJointObjectPool* pPool) {
    pPool->freeIndex = 0;
    if (pPool->pObjects != NULL) {
        HeapFree(pPool->pObjects);
    }
    pPool->pObjects = NULL;
}

void LibGearResetJointObjectPool(LibGearJointObjectPool* pPool) {
    int i;
    LibGearJointObject* pCurObject;

    if (pPool->pObjects == NULL) {
        return;
    }

    pCurObject = pPool->pObjects;
    pPool->freeIndex = 0;

    for (i = 0; i < pPool->numObjects; i++) {
        pCurObject->inUse = 0;
        pCurObject++;
    }
}

LibGearJointObject* LibGearAllocJointObject(LibGearJointObjectPool* pList) {
    LibGearJointObject* pObject;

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

int LibGearFreeJointObject(LibGearJointObjectPool* pList, LibGearJointObject* pObject) {
    int index;

    if (pObject == NULL) {
        return -1;
    }

    index = ((mem_addr)pObject - (mem_addr)pList->pObjects) / sizeof(LibGearJointObject);
    if (index < pList->freeIndex) {
        pList->freeIndex = index;
    }
    pObject->inUse = 0;
    return index;
}

// Starts the keyframe block at pFrame on every joint it names and frees the tweens of the others;
// returns 1 for a static pose. LibGearSetupKeyframeObjects without applying the block's starting pose.
s32 LibGearSetupKeyframeObjectsKeepPose(LibGearJointObjectPool* pList, ModelJoint* pSkeleton, u16* pFrame, s32 loops, s32 objectType) {
    KeyframeBlock* pKeyframes;
    u16 numRotFrames;
    u16 numJoints;
    u16 numTransFrames;
    u16 endFrame;
    u16 blockFlags;
    u8* pScriptBase;
    u8* pOpcodes;
    JointObject* pObject;
    JointObject* pQueued;
    JointObject* pStaleObject;
    u8* pScript;
    s32 i;

    pKeyframes = (KeyframeBlock*)pFrame;
    if (pKeyframes->type != 0) {
        LibGearReleaseSkeletonObjects(pList, pSkeleton);
        LibGearApplyKeyframeFrame(pSkeleton, (s16*)pFrame);
        return 1;
    }

    loops &= 0x1;
    numRotFrames = pKeyframes->numRotFrames;
    numJoints = pSkeleton->jointCountOrIndex;
    numTransFrames = pKeyframes->numTransFrames;
    if (numRotFrames + 1 < numJoints) {
        numJoints = numRotFrames + 1;
    }
    endFrame = pKeyframes->endFrame;
    if (loops == 0) {
        endFrame--;
    }
    blockFlags = pKeyframes->flags;

    pFrame += sizeof(KeyframeBlock) / sizeof(*pFrame);
    pScriptBase = (u8*)pFrame + (numRotFrames + 1) * 6;
    if (!(blockFlags & LIBGEAR_KEYFRAME_NO_ROTATION)) {
        pScriptBase += numRotFrames * 6;
    }
    if (!(blockFlags & LIBGEAR_KEYFRAME_NO_TRANSLATION)) {
        pScriptBase += numTransFrames * 6;
    }

    for (i = 0; i < numJoints; i++) {
        pOpcodes = (u8*)pFrame + 4;
        if (pFrame[0] != LIBGEAR_JOINT_INDEX_NONE) {
            pQueued = (JointObject*)pSkeleton->pRotationObject;
            if (pQueued != NULL) {
                pObject = pQueued;
                if (pObject->objectType == LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                    goto nextRotation;
                }
            } else {
                pObject = (JointObject*)LibGearAllocJointObject(pList);
            }
            if (pObject != NULL) {
                pObject->inUse = 1;
                pObject->loops = loops;
                pObject->opcode = pOpcodes[0];
                pObject->objectType = objectType;
                pScript = pScriptBase + pFrame[0];
                pObject->curFrame = 0;
                pObject->endFrame = endFrame;
                pObject->value.script.pScript = pScript;
                pObject->value.script.pCursor = pScript;
                pSkeleton->pRotationObject = (LibGearJointObject*)pObject;
            }
        } else {
            pStaleObject = (JointObject*)pSkeleton->pRotationObject;
            if (pStaleObject != NULL && i != 0 && pStaleObject->objectType != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                LibGearFreeJointObject(pList, (LibGearJointObject*)pStaleObject);
                pSkeleton->pRotationObject = NULL;
            }
        }
    nextRotation:
        pFrame++;
        if (pFrame[0] != LIBGEAR_JOINT_INDEX_NONE) {
            pQueued = (JointObject*)pSkeleton->pTranslationObject;
            if (pQueued != NULL) {
                pObject = pQueued;
                if (pObject->objectType == LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                    goto nextTranslation;
                }
            } else {
                pObject = (JointObject*)LibGearAllocJointObject(pList);
            }
            if (pObject != NULL) {
                pObject->inUse = 1;
                pObject->loops = loops;
                pObject->opcode = pOpcodes[1];
                pObject->objectType = objectType;
                pScript = pScriptBase + pFrame[0];
                pObject->curFrame = 0;
                pObject->endFrame = endFrame;
                pObject->value.script.pScript = pScript;
                pObject->value.script.pCursor = pScript;
                pSkeleton->pTranslationObject = (LibGearJointObject*)pObject;
            }
        } else {
            pStaleObject = (JointObject*)pSkeleton->pTranslationObject;
            if (pStaleObject != NULL && i != 0 && pStaleObject->objectType != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                LibGearFreeJointObject(pList, (LibGearJointObject*)pStaleObject);
                pSkeleton->pTranslationObject = NULL;
            }
        }
    nextTranslation:
        pFrame += 2;
        pSkeleton++;
    }

    return 0;
}





s32 LibGearSetupKeyframeObjects(LibGearJointObjectPool* pList, ModelJoint* pSkeleton, u16* pFrame, s32 loops, s32 objectType) {
    u8* pOpcodes;
    u16 numRotFrames;
    u16 numTransFrames;
    u16 numJoints;
    u16 endFrame;
    KeyframeBlock* pKeyframes;
    u16 rotFrame;
    u16 transFrame;
    u16 blockFlags;
    u16* pPose;
    u8* pScriptBase;
    u8* pScript;
    JointObject* pObject;
    JointObject* pQueued;
    s32 i;

    pKeyframes = (KeyframeBlock*)pFrame;
    if (pKeyframes->type != 0) {
        LibGearReleaseSkeletonObjects(pList, pSkeleton);
        LibGearApplyKeyframeFrame(pSkeleton, (s16*)pFrame);
        return 1;
    }

    loops &= 0x1;
    numRotFrames = pKeyframes->numRotFrames;
    rotFrame = 0;
    numJoints = pSkeleton->jointCountOrIndex;
    numTransFrames = pKeyframes->numTransFrames;
    transFrame = 0;
    if (numRotFrames + 1 < numJoints) {
        numJoints = numRotFrames + 1;
    }
    endFrame = pKeyframes->endFrame;
    if (loops == 0) {
        endFrame--;
    }
    blockFlags = pKeyframes->flags;

    pFrame += sizeof(KeyframeBlock) / sizeof(*pFrame);
    pPose = pFrame + (numRotFrames + 1) * 3;
    pScriptBase = (u8*)pPose;
    if (!(blockFlags & LIBGEAR_KEYFRAME_NO_ROTATION)) {
        pScriptBase += numRotFrames * 6;
    }
    if (!(blockFlags & LIBGEAR_KEYFRAME_NO_TRANSLATION)) {
        pScriptBase += numTransFrames * 6;
    }

    for (i = 0; i < numJoints; i++) {
        pOpcodes = (u8*)pFrame + 4;
        if (pFrame[0] != LIBGEAR_JOINT_INDEX_NONE) {
            pQueued = (JointObject*)pSkeleton->pRotationObject;
            if (pQueued != NULL) {
                pObject = pQueued;
                if (pObject->objectType == LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                    goto skipRotation;
                }
            } else {
                pObject = (JointObject*)LibGearAllocJointObject(pList);
            }

            if (!(blockFlags & LIBGEAR_KEYFRAME_NO_ROTATION) && i != 0 && rotFrame < numRotFrames) {
                pSkeleton->rotation.vx = *pPose++;
                pSkeleton->rotation.vy = *pPose++;
                pSkeleton->rotation.vz = *pPose++;
                rotFrame++;
                pSkeleton->doTransform = 1;
                pSkeleton->doRotate = 1;
            }

            if (pObject != NULL) {
                pObject->inUse = 1;
                pObject->loops = loops;
                pObject->opcode = pOpcodes[0];
                pObject->objectType = objectType;
                pScript = pScriptBase + pFrame[0];
                pObject->curFrame = 0;
                pObject->endFrame = endFrame;
                pObject->value.script.pScript = pScript;
                pObject->value.script.pCursor = pScript;
                pSkeleton->pRotationObject = (LibGearJointObject*)pObject;
            }
        } else {
        skipRotation:
            if (!(blockFlags & LIBGEAR_KEYFRAME_NO_ROTATION) && i != 0 && rotFrame < numRotFrames) {
                pPose += 3;
                rotFrame++;
            }
        }

        pFrame++;
        if (pFrame[0] != LIBGEAR_JOINT_INDEX_NONE) {
            pQueued = (JointObject*)pSkeleton->pTranslationObject;
            if (pQueued != NULL) {
                pObject = pQueued;
                if (pObject->objectType == LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
                    goto skipTranslation;
                }
            } else {
                pObject = (JointObject*)LibGearAllocJointObject(pList);
            }

            if (!(blockFlags & LIBGEAR_KEYFRAME_NO_TRANSLATION) && i != 0 && transFrame < numTransFrames) {
                pSkeleton->translation.x = *(s16*)pPose++;
                pSkeleton->translation.y = *(s16*)pPose++;
                pSkeleton->translation.z = *(s16*)pPose++;
                transFrame++;
                pSkeleton->doTransform = 1;
            }

            if (pObject != NULL) {
                pObject->inUse = 1;
                pObject->loops = loops;
                pObject->opcode = pOpcodes[1];
                pObject->objectType = objectType;
                pScript = pScriptBase + pFrame[0];
                pObject->curFrame = 0;
                pObject->endFrame = endFrame;
                pObject->value.script.pScript = pScript;
                pObject->value.script.pCursor = pScript;
                pSkeleton->pTranslationObject = (LibGearJointObject*)pObject;
            }
        } else {
        skipTranslation:
            if (!(blockFlags & LIBGEAR_KEYFRAME_NO_TRANSLATION) && i != 0 && transFrame < numTransFrames) {
                pPose += 3;
                transFrame++;
            }
        }

        pFrame += 2;
        pSkeleton++;
    }

    return 0;
}


void LibGearReleaseSkeletonObjects(LibGearJointObjectPool* pList, ModelJoint* pSkeleton) {
    int i;
    u16 jointCount = pSkeleton->jointCountOrIndex;

    for (i = 0; i < jointCount; i++) {
        if (pSkeleton->pRotationObject != 0 && pSkeleton->pRotationObject->objectType != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
            LibGearFreeJointObject(pList, pSkeleton->pRotationObject);
            pSkeleton->pRotationObject = 0;
        }

        if (pSkeleton->pTranslationObject != 0 && pSkeleton->pTranslationObject->objectType != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
            LibGearFreeJointObject(pList, pSkeleton->pTranslationObject);
            pSkeleton->pTranslationObject = 0;
        }

        if (pSkeleton->pScaleObject != 0 && pSkeleton->pScaleObject->objectType != LIBGEAR_JOINT_OBJECT_TYPE_NONE) {
            LibGearFreeJointObject(pList, pSkeleton->pScaleObject);
            pSkeleton->pScaleObject = 0;
        }

        pSkeleton++;
    }
}

void LibGearReleaseSkeletonObjectsByType(LibGearJointObjectPool* pList, ModelJoint* pSkeleton, u8 type) {
    int i;
    u16 jointCount = pSkeleton->jointCountOrIndex;

    for (i = 0; i < jointCount; i++) {
        if (pSkeleton->pRotationObject != 0 && pSkeleton->pRotationObject->objectType == type) {
            LibGearFreeJointObject(pList, pSkeleton->pRotationObject);
            pSkeleton->pRotationObject = 0;
        }

        if (pSkeleton->pTranslationObject != 0 && pSkeleton->pTranslationObject->objectType == type) {
            LibGearFreeJointObject(pList, pSkeleton->pTranslationObject);
            pSkeleton->pTranslationObject = 0;
        }

        if (pSkeleton->pScaleObject != 0 && pSkeleton->pScaleObject->objectType == type) {
            LibGearFreeJointObject(pList, pSkeleton->pScaleObject);
            pSkeleton->pScaleObject = 0;
        }

        pSkeleton++;
    }
}

void* LibGearInitializeTrailPool(LibGearTrailPool* pQuadPool, u32 capacity) {
    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);
    pQuadPool->capacity = capacity;
    pQuadPool->curIndex = 0;
    pQuadPool->pQuads = HeapAlloc((capacity + 1) * sizeof(LibGearTrailQuad), 0x0);
    
    if (pQuadPool->pQuads) {
        LibGearInitializeTrailQuads(pQuadPool);
        return pQuadPool;
    }
    
    return NULL;
}

void LibGearFreeTrailPool(LibGearTrailPool* pQuadPool) {
    pQuadPool->capacity = 0;
    pQuadPool->curIndex = 0;
    if (pQuadPool->pQuads != NULL) {
        HeapFree(pQuadPool->pQuads);
    }
    pQuadPool->pQuads = NULL;
}

void LibGearInitializeTrailQuads(LibGearTrailPool* pQuadPool) {
    int i;
    int j;
    LibGearTrailQuad* pQuad;

    pQuad = pQuadPool->pQuads;
    for (i = 0; i < pQuadPool->capacity + 1; i++) {
        pQuad->age = LIBGEAR_TRAIL_QUAD_AGE_FREE;
        pQuad->lifetime = 0;
        
        for (j = 0; j < 2; j++) {
            SetPolyFT4(&pQuad->polys[j]);
            SetSemiTrans(&pQuad->polys[j], 1);
            
            pQuad->polys[j].clut = GetClut(0, 0x1CD);
            pQuad->polys[j].tpage = GetTPage(0, 1, 0x340, 0x100);

            setUV4(
                &pQuad->polys[j],
                0x0, 0xBD,
                0x0, 0xBD,
                0xF, 0xBD,
                0xF, 0xBD
            );
        }

        pQuad++;
    }
}

void* LibGearAllocTrailQuad(LibGearTrailPool* pQuadPool, short isSemiTrans) {
    LibGearTrailQuad* pQuad;
    
    if (pQuadPool->curIndex < pQuadPool->capacity) {
        pQuad = &pQuadPool->pQuads[pQuadPool->curIndex];
        if (pQuad->age == LIBGEAR_TRAIL_QUAD_AGE_FREE) {
            for (
                pQuadPool->curIndex++; 
                pQuadPool->curIndex < pQuadPool->capacity; 
                pQuadPool->curIndex++
            ) {
                if (pQuadPool->pQuads[pQuadPool->curIndex].age == LIBGEAR_TRAIL_QUAD_AGE_FREE) {
                    break;
                }
            }
            
            SetSemiTrans(&pQuad->polys[0], isSemiTrans);
            SetSemiTrans(&pQuad->polys[1], isSemiTrans);
            return pQuad;
        }
    }
    
    return &pQuadPool->pQuads[pQuadPool->capacity];
}

int LibGearFreeTrailQuad(LibGearTrailPool* pQuadPool, LibGearTrailQuad* pQuad) {
    int index;

    index = ((mem_addr)pQuad - (mem_addr)pQuadPool->pQuads) / sizeof(LibGearTrailQuad);
    if (pQuadPool->curIndex >= index) {
        pQuadPool->curIndex = index;
    }
    
    pQuad->age = LIBGEAR_TRAIL_QUAD_AGE_FREE;
    return index;
}

void LibGearRenderTrailQuads(LibGearTrailPool* pQuadPool, MATRIX* pViewMatrix, s32 numFrames, u_long* pOT, s32 packetIndex) {
    long otz;
    int i;
    LibGearTrailQuad* pQuad;

    SetRotMatrix(pViewMatrix);
    SetTransMatrix(pViewMatrix);
    
    pQuad = pQuadPool->pQuads;
    for (i = 0; i < pQuadPool->capacity; i++, pQuad++) {
        if (pQuad->age == LIBGEAR_TRAIL_QUAD_AGE_FREE) {
            continue;
        }
        
        if (pQuad->age >= pQuad->lifetime) {
            LibGearFreeTrailQuad(pQuadPool, pQuad);
            continue;
        }

        // Does not match w/ setRGB0 macro
        pQuad->polys[packetIndex].r0 = pQuad->red >> 6;
        pQuad->polys[packetIndex].g0 = pQuad->green >> 6;
        pQuad->polys[packetIndex].b0 = pQuad->blue >> 6;
        
        if (pQuad->is3D == 0) {
            setXY4(
                &pQuad->polys[packetIndex],
                pQuad->x0, pQuad->y0,
                pQuad->x1, pQuad->y1,
                pQuad->x2, pQuad->y2,
                pQuad->x3, pQuad->y3
            );
            addPrim(pOT, &pQuad->polys[packetIndex]);
        } else {
            // RotTransPers3
            gte_ldv3(
                (SVECTOR*) &pQuad->x0,
                (SVECTOR*) &pQuad->x1,
                (SVECTOR*) &pQuad->x2
            );
            gte_rtpt();
            gte_stsxy3(
                (long*) &pQuad->polys[packetIndex].x0,
                (long*) &pQuad->polys[packetIndex].x1,
                (long*) &pQuad->polys[packetIndex].x2
            );
            gte_stszotz(&otz);
            otz >>= g_GfxOTDepthShift;

            // RotTransPers
            gte_ldv0((SVECTOR*) &pQuad->x3);
            gte_rtps();
            gte_stsxy((long*) &pQuad->polys[packetIndex].x3);

            addPrim(&pOT[otz], &pQuad->polys[packetIndex]);
        }
        
        pQuad->age += numFrames;
        pQuad->red -= pQuad->redDelta * numFrames;
        pQuad->green -= pQuad->greenDelta * numFrames;
        pQuad->blue -= pQuad->blueDelta * numFrames;
    }
}

s32 LibGearInitializeTrail(LibGearTrail* pEntry, LibGearTrailPool* pQuadPool, u16 jointIndex, u8 is3D, s16 numFrames, u16 lifetime, u8 red, u8 green, u8 blue, u8 endRed, u8 endGreen, u8 endBlue, u16 sourceAX, u16 sourceAY, u16 sourceAZ, u16 sourceBX, u16 sourceBY, u16 sourceBZ, u16 isSemiTrans) {
    s16 duration;

    if (pEntry != NULL) {
        pEntry->isSemiTrans = isSemiTrans;
        pEntry->age = -1;
        pEntry->jointIndex = jointIndex;
        pEntry->is3D = is3D;
        pEntry->pQuadPool = pQuadPool;
        pEntry->sourceA.vx = sourceAX;
        pEntry->sourceA.vy = sourceAY;
        pEntry->sourceA.vz = sourceAZ;
        pEntry->sourceB.vx = sourceBX;
        pEntry->sourceB.vy = sourceBY;
        pEntry->sourceB.vz = sourceBZ;
        pEntry->slot = 0;
        if (numFrames < LIBGEAR_TRAIL_FRAME_MAX) {
            pEntry->numFrames = numFrames;
        } else {
            pEntry->numFrames = LIBGEAR_TRAIL_FRAME_MAX;
        }

        pEntry->red = red << 6;
        pEntry->green = green << 6;
        pEntry->blue = blue << 6;
        duration = (s16)lifetime;
        pEntry->redDelta = (pEntry->red - (endRed << 6)) / duration;
        pEntry->greenDelta = (pEntry->green - (endGreen << 6)) / duration;
        pEntry->blueDelta = (pEntry->blue - (endBlue << 6)) / duration;

        pEntry->lifetime = lifetime;
        pEntry->pQuad = 0;

        return 0;
    }
}

void LibGearStopTrail(short* pJointIndex, s32 unused) {
    *pJointIndex = LIBGEAR_TRAIL_JOINT_NONE;
}

s16 LibGearInterpolateSine(s16 angle, s16 divisor, s16 offset) {
    return offset + (rsin(angle) + 0x1000) / divisor;
}

s16 LibGearInterpolateRise(s16 frame, s16 divisor, s16 offset) {
    s16 result = offset + frame / divisor;

    if (result > LIBGEAR_INTERPOLATE_FRAME_MAX) {
        return -1;
    } else {
        return result;
    }
}

s16 LibGearInterpolateFall(s16 frame, s16 divisor, s16 offset) {
    return offset - frame / divisor;
}

s16 LibGearInterpolateFallClamped(s16 frame, s16 divisor, s16 minimum) {
    s16 result = LIBGEAR_INTERPOLATE_FRAME_MAX - frame / divisor;

    if (result < minimum) {
        result = minimum;
    }

    return result;
}

// One row of an animated texture's region
typedef struct {
    u16 pixels[3];
} TextureRow; // Size: 0x6

// Sets up an animated texture: picks which of the three pixel buffers it needs from flags, fills
// them from VRAM, from pRows or with a flat colour, and stores the interpolation parameters.
LibGearTextureAnimation* LibGearInitializeTextureAnimation(LibGearTextureAnimation* pTexture, LibGearTextureAnimation* pTarget, u16 mode, u32 flags, s16* pRows, s16 x0, s16 y0,
                     s16 colour0, s16 x1, s16 y1, s16 colour1, s16 x, s16 y, u32 argWidth, u32 argHeight,
                     s16 angleStep, s16 divisor, s16 offset, s16 (*pInterpolate)(u_short, s16, s16)) {
    RECT rect;
    u16 modeSel = mode;
    u16 w = argWidth;
    u16 h = argHeight;
    u16 colour;
    u16 fill;
    u16 mask = flags;
    int half;
    int row;
    int col;

    if (pTexture->isLoaded != 0) {
        return NULL;
    }

    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);

    pTexture->isLoaded = 1;
    pTexture->mode = modeSel;
    pTexture->isDirty = 0;
    pTexture->pTarget = pTarget;
    pTexture->angle = 0;
    pTexture->prevFrame = 0xFFFF;
    pTexture->angleStep = angleStep;
    pTexture->divisor = divisor;
    pTexture->offset = offset;
    pTexture->pInterpolate = pInterpolate;
    pTexture->pRows = pRows;

    if ((mode & 1) == 0) {
        mask = flags & 0xFD0F;
    }
    if (mode & 4) {
        mask &= 0xFEFF;
    }
    if ((s16)argWidth == 0) {
        w = 0x100;
    }
    if ((s16)argHeight == 0) {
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
            if (mask & LIBGEAR_TEXTURE_ALLOC_RESULT) {
                pTexture->pResultPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            if (mask & LIBGEAR_TEXTURE_ALLOC_START) {
                pTexture->pStartPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            if (mask & LIBGEAR_TEXTURE_ALLOC_PIXELS) {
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
                    fill = (((colour0 & 0x3F) << 10) + ((y0 & 0x1F) << 5)) | (x0 & 0x1F);
                    for (row = 0; row < (s16)w * (s16)h; row++) {
                        pTexture->pPixels[row] = fill;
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
                    fill = (((colour1 & 0x3F) << 10) + ((y1 & 0x1F) << 5)) | (x1 & 0x1F);
                    for (row = 0; row < (s16)w * (s16)h; row++) {
                        pTexture->pStartPixels[row] = fill;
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
            if (mask & LIBGEAR_TEXTURE_ALLOC_RESULT) {
                pTexture->pResultPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            if (mask & LIBGEAR_TEXTURE_ALLOC_START) {
                pTexture->pStartPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            if (mask & LIBGEAR_TEXTURE_ALLOC_PIXELS) {
                pTexture->pPixels = HeapAlloc((s16)w * (s16)h * 2, HEAP_CONTENT_NULL);
            }
            switch (mask & 0xF) {
                case 1:
                    for (row = 0; row < (s16)h; row++) {
                        for (col = 0; col < (s16)w; col++) {
                            pTexture->pPixels[row * (s16)w + col] = ((TextureRow*)pRows)[(s16)y0 + row].pixels[(s16)x0 + col];
                        }
                    }
                    break;
                case 2:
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
                            pTexture->pPixels[row * (s16)w + col] = colour;
                        }
                    }
                    break;
            }
            switch ((mask >> 4) & 0xF) {
                case 1:
                    for (row = 0; row < (s16)h; row++) {
                        for (col = 0; col < (s16)w; col++) {
                            pTexture->pStartPixels[row * (s16)w + col] = ((TextureRow*)pRows)[(s16)y1 + row].pixels[(s16)x1 + col];
                        }
                    }
                    break;
                case 2:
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
                            pTexture->pStartPixels[row * (s16)w + col] = colour;
                        }
                    }
                    break;
            }
            break;
    }

    return pTexture;
}

// Advances an animated texture and redraws it when the interpolated frame changed, then copies the
// part of it that overlaps pSource into that texture's pixels. Returns the frame, -1 when unused.
s32 LibGearUpdateTextureAnimation(LibGearTextureAnimation* pTexture, s32 frameStep) {
    LibGearTextureAnimation* pTarget;
    RECT srcRect;
    RECT dstRect;
    s16 frame;
    s16 pixelCount;
    s32 result;
    int x;
    int y;
    u16* pDstBase;
    u16* pSrcBase;

    if (pTexture->isLoaded == 0) {
        return -1;
    }

    pTexture->angle += pTexture->angleStep * (frameStep + 1);
    frame = pTexture->pInterpolate(pTexture->angle, pTexture->divisor, pTexture->offset);
    if (frame < 0) {
        LibGearFreeTextureAnimation(pTexture);
        return frame;
    }

    result = pTexture->prevFrame;
    if (frame != result) {
        pTexture->prevFrame = frame;

        switch (pTexture->mode) {
            case 0:
                GfxFadePalette(pTexture->pixelCount, frame, pTexture->pResultPixels, pTexture->pPixels);
                if (pTexture->pTarget == NULL) {
                    LoadImage(&pTexture->rect, (u_long*)pTexture->pResultPixels);
                }
                break;
            case 1:
                pixelCount = pTexture->pixelCount;
                GfxBlendPalette(pixelCount, frame, pTexture->pResultPixels, pTexture->pStartPixels, pTexture->pPixels);
                if (pTexture->pTarget == NULL) {
                    LoadImage(&pTexture->rect, (u_long*)pTexture->pResultPixels);
                }
                break;
            case 4:
                LibGearFadeColorMatrix(pTexture, frame);
                break;
            case 5:
                LibGearBlendColorMatrix(pTexture, frame);
                break;
        }

        pTarget = pTexture->pTarget;
        if (pTarget == NULL) {
            return frame;
        }
        if (pTarget->isLoaded == 0) {
            return frame;
        }

        // Clip the copy to the overlap of the two regions
        if (pTarget->rect.x < pTexture->rect.x) {
            dstRect.x = pTexture->rect.x - pTarget->rect.x;
            srcRect.x = 0;
            dstRect.w = pTarget->rect.x + pTarget->rect.w - pTexture->rect.x;
        } else {
            dstRect.x = 0;
            srcRect.x = pTarget->rect.x - pTexture->rect.x;
            dstRect.w = pTexture->rect.x + pTexture->rect.w - pTarget->rect.x;
        }

        if (pTarget->rect.y < pTexture->rect.y) {
            dstRect.y = pTexture->rect.y - pTarget->rect.y;
            srcRect.y = 0;
            dstRect.h = pTarget->rect.y + pTarget->rect.h - pTexture->rect.y;
        } else {
            dstRect.y = 0;
            srcRect.y = pTarget->rect.y - pTexture->rect.y;
            dstRect.h = pTexture->rect.y + pTexture->rect.h - pTarget->rect.y;
        }

        if (dstRect.w > 0 && dstRect.h > 0) {
            pTarget->isDirty = 1;
            pDstBase = pTarget->pPixels;

            if (pTarget->mode < 4) {
                pSrcBase = pTexture->pResultPixels;
                for (y = 0; y < dstRect.h; y++) {
                    for (x = 0; x < dstRect.w; x++) {
                        (pDstBase + dstRect.x + x)[(dstRect.y + y) * pTarget->rect.w] =
                            (pSrcBase + srcRect.x + x)[(srcRect.y + y) * pTexture->rect.w];
                    }
                }
            } else {
                for (y = 0; y < dstRect.h; y++) {
                    for (x = 0; x < dstRect.w; x++) {
                        (pDstBase + dstRect.x + x)[(dstRect.y + y) * pTarget->rect.w] =
                            ((TextureRow*)pTexture->pRows)[srcRect.y + y].pixels[srcRect.x + x];
                    }
                }
            }
        }

        result = frame;
    }

    return result;
}













void LibGearFreeTextureAnimation(LibGearTextureAnimation* pTexture) {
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

void LibGearFadeColorMatrix(LibGearTextureAnimation* pTexture, s16 scale) {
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

void LibGearBlendColorMatrix(LibGearTextureAnimation* pTexture, s16 scale) {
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
void LibGearTransformLights(Model** pModels) {
    MATRIX* pMatrix = (MATRIX*)PSX_SCRATCH;
    Model* pModel;
    u_short position[6];
    int i;

    for (i = 0; i < 2; i++) {
        if (g_LibGearLights[i].strength != 0) {
            if (g_LibGearLights[i].modelSlot >= 0 && (pModel = pModels[g_LibGearLights[i].modelSlot]) != NULL) {
                CompMatrix(
                    &pModel->pSkeleton[0].localTransform,
                    &pModel->pSkeleton[g_LibGearLights[i].jointIndex + 1].globalTransform,
                    pMatrix
                );
                SetRotMatrix(pMatrix);
                SetTransMatrix(pMatrix);

                gte_ldv0((SVECTOR*)&g_LibGearLights[i].offsetX);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(position);

                g_LibGearLights[i].x0 = position[0];
                g_LibGearLights[i].y0 = position[2];
                g_LibGearLights[i].z0 = position[4];
            } else {
                g_LibGearLights[i].x0 = g_LibGearLights[i].offsetX;
                g_LibGearLights[i].y0 = g_LibGearLights[i].offsetY;
                g_LibGearLights[i].z0 = g_LibGearLights[i].offsetZ;
            }
        }
    }
}

// Builds one hanging strip: its points from the resource, two textured triangles per cell between
// neighbouring point columns, and the spheres it is kept out of.
void LibGearInitializeCloth(LibGearCloth* pCloth, u16* pCur, s32 gravityBase, s32 scale, s16 offsetX, s16 offsetY, s16 offsetZ,
                   s32 numSpheres, s16 texX, s16 texY, s16 uWidth, s16 vHeight, s16 clutX, s16 clutY, u8 red0,
                   u8 green0, u8 blue0, u8 red1, u8 green1, u8 blue1) {
    SVECTOR* pVector;
    LibGearClothPoint** pPoints;
    LibGearClothPoint* pPointData;
    LibGearClothPoint* pPoint;
    LibGearClothTriangle* pTriangle;
    LibGearClothSphere* pSphere;
    u16* pNumLinks;
    u16* pLength;
    u8* pGravity;
    s16 pageX;
    s16 pageY;
    s16 texU;
    s16 texV;
    s32 firstPoint;
    u16 tpage;
    u16 clut;
    s16 vStep;
    s16 uStep;
    u16 numLinks;
    s32 numCells;
    s32 i;
    s32 j;
    s32 buffer;

    pCloth->numVectors = *pCur++;
    pCloth->numTriangles = *pCur++ << 1;
    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);

    pVector = HeapAlloc(pCloth->numVectors * sizeof(SVECTOR), 0);
    if (pVector == NULL) {
        pCloth->pVectors = NULL;
        return;
    }
    pCloth->pVectors = pVector;
    for (i = 0; i < pCloth->numVectors; i++) {
        pVector->vx = (*pCur++ + offsetX) * scale / 4096;
        pVector->vy = (*pCur++ + offsetY) * scale / 4096;
        pVector->vz = (*pCur++ + offsetZ) * scale / 4096;
        pVector++;
    }

    numLinks = pCur[pCloth->numVectors];
    pCloth->numPoints = numLinks + pCloth->numVectors;
    pPoints = HeapAlloc(pCloth->numVectors * sizeof(LibGearClothPoint*), 0);
    if (pPoints == NULL) {
        pCloth->pVectors = NULL;
        HeapFree(NULL);
        return;
    }
    pCloth->pPoints = pPoints;

    pNumLinks = pCur;
    pLength = pNumLinks + pCloth->numVectors + 1;
    pGravity = (u8*)(pLength + numLinks);
    pPoint = HeapAlloc((numLinks + pCloth->numVectors) * sizeof(LibGearClothPoint), 0);
    if (pPoint == NULL) {
        pCloth->pVectors = NULL;
        HeapFree(NULL);
        HeapFree(pCloth->pPoints);
        return;
    }
    pPointData = pPoint;

    pVector = pCloth->pVectors;
    for (i = 0; i < pCloth->numVectors; i++) {
        *pPoints = pPoint;
        for (j = 0; j < *pNumLinks; j++) {
            pPoint->linkLength = *pLength++ * scale / 4096;
            pPoint->gravity = *pGravity++ + gravityBase;
            pPoint->x = pVector->vx;
            pPoint->y = pVector->vy;
            pPoint->z = pVector->vz;
            pPoint++;
        }
        pPoint->linkLength = 0;
        pPoint->gravity = 0;
        pPoint->x = pVector->vx;
        pPoint->y = pVector->vy;
        pPoint->z = pVector->vz;
        pPoint++;
        pPoints++;
        pNumLinks++;
        pVector++;
    }

    pNumLinks = pCur;
    pTriangle = HeapAlloc(pCloth->numTriangles * sizeof(LibGearClothTriangle), 0);
    if (pTriangle == NULL) {
        pCloth->pVectors = NULL;
        HeapFree(NULL);
        HeapFree(pCloth->pPoints);
        HeapFree(pPointData);
        return;
    }
    pCloth->pTriangles = pTriangle;

    pageX = texX / 64 * 64;
    pageY = texY / 256 * 256;
    tpage = GetTPage(0, 1, pageX, pageY);
    clut = GetClut(clutX, clutY);
    texU = (texX - pageX) * 4;
    texV = texY - pageY;
    uStep = uWidth / (pCloth->numVectors - 1);
    firstPoint = 0;
    for (i = 0; i < pCloth->numVectors - 1; i++) {
        numCells = pNumLinks[0] < pNumLinks[1] ? pNumLinks[0] : pNumLinks[1];
        vStep = vHeight / numCells;
        for (j = 0; j < numCells; j++) {
            pTriangle->pointIndex0 = firstPoint + j;
            pTriangle->pointIndex1 = firstPoint + j + *pNumLinks + 1;
            pTriangle->pointIndex2 = firstPoint + j + 1;
            for (buffer = 0; buffer < 2; buffer++) {
                SetPolyGT3(&pTriangle->polys[buffer]);
                pTriangle->polys[buffer].tpage = tpage;
                pTriangle->polys[buffer].clut = clut;
                setUV3(&pTriangle->polys[buffer], texU + uStep * i, texV + vStep * j, texU + uStep * (i + 1), texV + vStep * j, texU + uStep * i,
                       texV + vStep * (j + 1));
            }
            pTriangle++;
            pTriangle->pointIndex0 = firstPoint + j + *pNumLinks + 1;
            pTriangle->pointIndex1 = firstPoint + j + *pNumLinks + 2;
            pTriangle->pointIndex2 = firstPoint + j + 1;
            for (buffer = 0; buffer < 2; buffer++) {
                SetPolyGT3(&pTriangle->polys[buffer]);
                pTriangle->polys[buffer].tpage = tpage;
                pTriangle->polys[buffer].clut = clut;
                setUV3(&pTriangle->polys[buffer], texU + uStep * (i + 1), texV + vStep * j, texU + uStep * (i + 1), texV + vStep * (j + 1), texU + uStep * i,
                       texV + vStep * (j + 1));
            }
            pTriangle++;
        }
        firstPoint += *pNumLinks + 1;
        pNumLinks++;
    }

    pCloth->red0 = red0;
    pCloth->green0 = green0;
    pCloth->blue0 = blue0;
    pCloth->red1 = red1;
    pCloth->green1 = green1;
    pCloth->blue1 = blue1;
    pCloth->numSpheres = numSpheres;
    if ((s16)numSpheres > 0) {
        pSphere = HeapAlloc((s16)numSpheres * sizeof(LibGearClothSphere), 0);
        if (pSphere == NULL) {
            pCloth->numSpheres = 0;
        }
        pCloth->pSpheres = pSphere;
        for (i = 0; i < pCloth->numSpheres; i++) {
            pSphere->vector.vx = 0;
            pSphere->vector.vy = 0;
            pSphere->vector.vz = 0;
            pSphere->vector.pad = 0;
            pSphere->x = 0;
            pSphere->y = 0;
            pSphere->z = 0;
            pSphere->radius = 0;
            pSphere++;
        }
    } else {
        pCloth->pSpheres = NULL;
    }
}

// Swings one hanging strip's points, keeps them out of its spheres and above the ground, then
// lights and draws the triangles between them. battle/main/misc23 BattleUpdateAndDrawCloth is the same body.
void LibGearUpdateAndDrawCloth(LibGearCloth* pCloth, SVECTOR* pSway, MATRIX* pViewMatrix, u_long* pOt, s32 packetIndex, s32 scale,
                   s16 ground) {
    VECTOR delta;
    SVECTOR normal;
    VECTOR edgeA;
    VECTOR edgeB;
    VECTOR cross;
    SVECTOR unused; // never read; its 8 bytes are part of the frame
    CVECTOR color;
    s32 flag;
    s32 winding;
    s32 otz;
    LibGearClothPoint* pPoint;
    LibGearClothTriangle* pTriangle;
    LibGearClothSphere* pSphere;
    s32 i;
    s32 len;
    s16 radius;

    if (pCloth->pVectors == NULL) {
        return;
    }
    color.cd = pCloth->pTriangles->polys[0].code;
    for (i = 0; i < pCloth->numVectors; i++) {
        for (pPoint = pCloth->pPoints[i]; pPoint->linkLength != 0; pPoint++) {
            delta.vx = pPoint[1].x - pPoint->x + pSway->vx;
            delta.vy = pPoint[1].y - pPoint->y + pSway->vy + pPoint->gravity;
            delta.vz = pPoint[1].z - pPoint->z + pSway->vz;
            len = SquareRoot0(delta.vx * delta.vx + delta.vy * delta.vy + delta.vz * delta.vz);
            if (len != 0) {
                delta.vx = (delta.vx << 8) / len;
                delta.vy = (delta.vy << 8) / len;
                delta.vz = (delta.vz << 8) / len;
            } else {
                delta.vx = 0;
                delta.vy = 0;
                delta.vz = 0;
            }
            pPoint[1].x = pPoint->x + pPoint->linkLength * delta.vx * scale / 0x100000;
            pPoint[1].y = pPoint->y + pPoint->linkLength * delta.vy * scale / 0x100000;
            pPoint[1].z = pPoint->z + pPoint->linkLength * delta.vz * scale / 0x100000;
            if (ground < pPoint[1].y) {
                pPoint[1].y = ground;
            }
            for (flag = 0, pSphere = pCloth->pSpheres; flag < pCloth->numSpheres; flag++, pSphere++) {
                delta.vx = pPoint[1].x - pSphere->x;
                delta.vy = pPoint[1].y - pSphere->y;
                delta.vz = pPoint[1].z - pSphere->z;
                len = SquareRoot0(delta.vx * delta.vx + delta.vy * delta.vy + delta.vz * delta.vz);
                radius = pSphere->radius * scale / 4096;
                if (len < radius) {
                    if (len != 0) {
                        delta.vx = pSphere->x + radius * delta.vx / len;
                        delta.vy = pSphere->y + radius * delta.vy / len;
                        delta.vz = pSphere->z + radius * delta.vz / len;
                    } else {
                        delta.vx = pSphere->x;
                        delta.vy = pSphere->y;
                        delta.vz = pSphere->z;
                    }
                    delta.vx -= pPoint->x;
                    delta.vy -= pPoint->y;
                    delta.vz -= pPoint->z;
                    len = SquareRoot0(delta.vx * delta.vx + delta.vy * delta.vy + delta.vz * delta.vz);
                    if (len != 0) {
                        delta.vx = (delta.vx << 8) / len;
                        delta.vy = (delta.vy << 8) / len;
                        delta.vz = (delta.vz << 8) / len;
                    } else {
                        delta.vx = 0;
                        delta.vy = 0;
                        delta.vz = 0;
                    }
                    pPoint[1].x = pPoint->x + pPoint->linkLength * delta.vx * scale / 0x100000;
                    pPoint[1].y = pPoint->y + pPoint->linkLength * delta.vy * scale / 0x100000;
                    pPoint[1].z = pPoint->z + pPoint->linkLength * delta.vz * scale / 0x100000;
                }
            }
        }
    }

    pPoint = pCloth->pPoints[0];
    for (i = 0; i < pCloth->numPoints; pPoint++, i++) {
        pPoint->numNormals = 0;
        pPoint->nx = 0;
        pPoint->ny = 0;
        pPoint->nz = 0;
    }

    pTriangle = pCloth->pTriangles;
    pPoint = pCloth->pPoints[0];
    for (i = 0; i < pCloth->numTriangles; i++, pTriangle++) {
        edgeA.vx = pPoint[pTriangle->pointIndex0].x - pPoint[pTriangle->pointIndex1].x;
        edgeA.vy = pPoint[pTriangle->pointIndex0].y - pPoint[pTriangle->pointIndex1].y;
        edgeA.vz = pPoint[pTriangle->pointIndex0].z - pPoint[pTriangle->pointIndex1].z;
        edgeB.vx = pPoint[pTriangle->pointIndex0].x - pPoint[pTriangle->pointIndex2].x;
        edgeB.vy = pPoint[pTriangle->pointIndex0].y - pPoint[pTriangle->pointIndex2].y;
        edgeB.vz = pPoint[pTriangle->pointIndex0].z - pPoint[pTriangle->pointIndex2].z;
        gte_ldopv1_gpr(&edgeA);
        gte_ldopv2(&edgeB);
        gte_nop();
        gte_nop();
        gte_op0_b();
        gte_stlvnl(&cross);
        cross.vx /= 8;
        cross.vy /= 8;
        cross.vz /= 8;
        VectorNormal(&cross, &edgeA);
        pPoint[pTriangle->pointIndex0].nx += edgeA.vx;
        pPoint[pTriangle->pointIndex0].ny += edgeA.vy;
        pPoint[pTriangle->pointIndex0].nz += edgeA.vz;
        pPoint[pTriangle->pointIndex0].numNormals++;
        pPoint[pTriangle->pointIndex1].nx += edgeA.vx;
        pPoint[pTriangle->pointIndex1].ny += edgeA.vy;
        pPoint[pTriangle->pointIndex1].nz += edgeA.vz;
        pPoint[pTriangle->pointIndex1].numNormals++;
        pPoint[pTriangle->pointIndex2].nx += edgeA.vx;
        pPoint[pTriangle->pointIndex2].ny += edgeA.vy;
        pPoint[pTriangle->pointIndex2].nz += edgeA.vz;
        pPoint[pTriangle->pointIndex2].numNormals++;
    }

    pPoint = pCloth->pPoints[0];
    for (i = 0; i < pCloth->numPoints; i++, pPoint++) {
        pPoint->nx /= pPoint->numNormals;
        pPoint->ny /= pPoint->numNormals;
        pPoint->nz /= pPoint->numNormals;
    }

    SetRotMatrix(pViewMatrix);
    SetTransMatrix(pViewMatrix);
    pTriangle = pCloth->pTriangles;
    pPoint = pCloth->pPoints[0];
    for (i = 0; i < pCloth->numTriangles; i++) {
        gte_ldv3((SVECTOR*)&pPoint[pTriangle->pointIndex0].x, (SVECTOR*)&pPoint[pTriangle->pointIndex1].x,
                 (SVECTOR*)&pPoint[pTriangle->pointIndex2].x);
        gte_rtpt();
        flag = 0;
        gte_stflg(&flag);
        if (!(flag & 0x40000)) {
            gte_nclip();
            gte_stopz(&winding);
            gte_stsxy3(&pTriangle->polys[packetIndex].x0, &pTriangle->polys[packetIndex].x1, &pTriangle->polys[packetIndex].x2);
            gte_nop();
            gte_nop();
            gte_avsz3_b();
            gte_stotz(&otz);
            otz >>= g_GfxOTDepthShift;
            if (winding < 0) {
                color.r = pCloth->red0;
                color.g = pCloth->green0;
                color.b = pCloth->blue0;
                normal.vx = pPoint[pTriangle->pointIndex0].nx;
                normal.vy = pPoint[pTriangle->pointIndex0].ny;
                normal.vz = pPoint[pTriangle->pointIndex0].nz;
            } else {
                color.r = pCloth->red1;
                color.g = pCloth->green1;
                color.b = pCloth->blue1;
                normal.vx = -pPoint[pTriangle->pointIndex0].nx;
                normal.vy = -pPoint[pTriangle->pointIndex0].ny;
                normal.vz = -pPoint[pTriangle->pointIndex0].nz;
            }
            gte_ldv0(&normal);
            gte_ldrgb(&color);
            gte_nop();
            gte_nop();
            gte_nccs_b();
            gte_strgb(&pTriangle->polys[packetIndex].r0);
            if (winding < 0) {
                normal.vx = pPoint[pTriangle->pointIndex1].nx;
                normal.vy = pPoint[pTriangle->pointIndex1].ny;
                normal.vz = pPoint[pTriangle->pointIndex1].nz;
            } else {
                normal.vx = -pPoint[pTriangle->pointIndex1].nx;
                normal.vy = -pPoint[pTriangle->pointIndex1].ny;
                normal.vz = -pPoint[pTriangle->pointIndex1].nz;
            }
            gte_ldv0(&normal);
            gte_nop();
            gte_nop();
            gte_nccs_b();
            gte_strgb(&pTriangle->polys[packetIndex].r1);
            if (winding < 0) {
                normal.vx = pPoint[pTriangle->pointIndex2].nx;
                normal.vy = pPoint[pTriangle->pointIndex2].ny;
                normal.vz = pPoint[pTriangle->pointIndex2].nz;
            } else {
                normal.vx = -pPoint[pTriangle->pointIndex2].nx;
                normal.vy = -pPoint[pTriangle->pointIndex2].ny;
                normal.vz = -pPoint[pTriangle->pointIndex2].nz;
            }
            gte_ldv0(&normal);
            gte_nop();
            gte_nop();
            gte_nccs_b();
            gte_strgb(&pTriangle->polys[packetIndex].r2);
            addPrim(&pOt[otz], &pTriangle->polys[packetIndex]);
            pTriangle++;
        }
    }
}

void LibGearFreeCloth(LibGearCloth* pCloth) {
    if (pCloth->pVectors != NULL) {
        HeapFree(pCloth->pVectors);
        HeapFree(pCloth->pPoints[0]);
        HeapFree(pCloth->pPoints);
        HeapFree(pCloth->pTriangles);

        if (pCloth->pSpheres != NULL) {
            HeapFree(pCloth->pSpheres);
        }

        pCloth->pVectors = NULL;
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

// Resets a model's script state and points it at its animation tables.
// (battle/misc24 BattleResetActorScriptState is the twin).
void LibGearResetModelScriptState(Model* pModel, s32 pPool, u32 pScriptTable, u32 pAnimations) {
    pModel->pScriptTable = (u32*)pScriptTable;
    pModel->pSecondaryWad = 0;
    pModel->pScript = 0;
    pModel->pEntryTableLow = (LibGearAnimation**)pAnimations;
    pModel->pEntryTableHigh = NULL;
    pModel->commandCount = 0;
    pModel->frame = -1;
    pModel->targetModelSlot = 0;
    pModel->unk35 = 0;
    pModel->useScaledMatrices = 0;
    pModel->isBusy = 0;
    pModel->animationBitMask = -1;
    pModel->objectType = 0xFFFF;
    pModel->parentModelSlot = LIBGEAR_MODEL_SLOT_NONE;
    pModel->depthShade = LIBGEAR_DEPTH_SHADE_MAX;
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
    pModel->targetX = 0;
    pModel->targetY = 0;
    pModel->targetZ = 0;
    pModel->moveDistance = 1;
    pModel->skipGroundSnap = 0;
    pModel->groundTriangleIndex = -1;
}









void LibGearStartOrQueueAnimation(Model* pModel, Model* pSource, s32 pPool, s32 animId) {
    if ((pModel != NULL) && (pSource != NULL)) {
        if (pModel->commandCount != 0) {
            if (pModel->commandCount < LIBGEAR_MODEL_COMMAND_COUNT_MAX) {
                pModel->commandCount++;
            }

            pModel->queuedModelSlots[pModel->commandCount - 2] = pSource->modelSlot;
            pModel->queuedAnimIds[pModel->commandCount - 2] = animId;
        } else {
            if (animId < LIBGEAR_ANIM_ID_WAD_BASE) {
                pModel->pScript = pSource->pScriptTable[animId];
            } else {
                pModel->pScript = ((u32*)pSource->pSecondaryWad->entries[0])[animId - LIBGEAR_ANIM_WAD_INDEX_OFFSET];
            }

            pModel->repeatCount = 0;
            pModel->frameTimer = 0;
            pModel->pWaitScript = 0;
            pModel->pGroundScript = 0;
            pModel->pArrivalScript = 0;
            pModel->modelBitMask = g_LibGearModelBitMask;
            pModel->isModelLoading = 0;
            LibGearRunModelScript(pModel, (LibGearJointObjectPool *)pPool, -1, 1, 0);
        }
    }
}

s32 LibGearStepModelAnimation(Model* pModel, s32 pPool, s32 numFrames, s32 packetIndex, s32 steps) {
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

            for (i = 0; i < numFrames; i++) {
                result |= LibGearUpdateJointObjects((LibGearJointObjectPool *)pPool, pModel->pSkeleton, pModel->objectType, pModel->scale);
                LibGearStepAnimationCommands(pModel, pPool, packetIndex);
            }
        }

        LibGearRunModelScript(pModel, (LibGearJointObjectPool *)pPool, result, numFrames, steps);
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
void LibGearUpdateModelTarget(Model* pModel);
void LibGearStopAnimationScript(Model* pModel);
void LibGearPlayAnimationScript(Model* pModel, LibGearAnimation* pAnimation, s32 isLooping);
int LibGearResolveModelSlot(Model* pModel, int type, s16* pMask);
void* LibGearGetAnimationEntry(Model* pModel, u8 index, s32* pFlags);
void LibGearAllocateTrails(Model* pModel);
void LibGearTransferJointSubtree(LibGearJointObjectPool* pList, s32 jointIndex, ModelJoint* pSkeleton, ModelJoint* pTargetSkeleton);
void LibGearTransferJointRenderFlags(ModelJoint* pSkeleton, ModelJoint* pTargetSkeleton);
void LibGearQueueJointTransformCommand(Model* pModel, LibGearJointObjectPool* pList, ModelJoint* pJoint, u8 flags,
                   u8 mode, u8 objectType, u8 loops, s16 startX, s16 startY, s16 startZ,
                   s16 endX, s16 endY, s16 endZ, s16 numFrames);
void LibGearSetJointVisibility(Model* pModel, ModelJoint* pJoint, s32 flags);
s16 LibGearProjectOntoAxis(VECTOR* pDelta, VECTOR* pAxisA, VECTOR* pAxisB, s32 scale);
void LibGearTurnJointToPoint(LibGearJointObjectPool* pList, ModelJoint* pJoint, s32 yawOnly, s32 minTurn, s32 turnGain, s32 turnGainStep, s32 x, s32 y, s32 z);
s32 LibGearGetSoundBankId(Model* pModel, s32 type);
void LibGearSetJointRotation(LibGearJointObjectPool* pList, ModelJoint* pJoint, s32 numFrames, s32 x, s32 y, s32 z);
int LibGearGetModelRadius(int modelIndex);
void LibGearSetJointTransform(Model* pModel, ModelJoint* pJoint, u8 flags, s16 x, s16 y, s16 z);

s32 LibGearSetupPoseTween(LibGearJointObjectPool* pList, ModelJoint* pSkeleton, KeyframeBlock* pBlock, s32 numFrames,
                  s32 absolute, s32 loops, s32 objectType);
s32 LibGearSetupKeyframeObjectsKeepPose(LibGearJointObjectPool* pList, ModelJoint* pSkeleton, u16* pFrame, s32 loops, s32 objectType);

// The model animation script interpreter: resumes the script whose condition was met, then
// runs opcodes until one has to wait. A cut-down copy of battle's BattleRunActorScript; opcodes that
// only make sense there are kept as empty cases.
// in the field overlay, which is resident beside this library
extern void FieldNoOp2(void);

void LibGearRunModelScript(Model* pModel, LibGearJointObjectPool* pPool, s32 result, s32 frames, s32 steps) {
    VECTOR moved;
    SVECTOR offset;
    s32 i;
    s16 param;
    Model* pSelf;
    s32 isRunning;
    s32 tickState;
    s16* pScript;
    s16* pStart;
    LibGearAnimation* pEntry;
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
    if (frames == 0 || pModel->pScript == 0) {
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
    pScript = (s16*)pModel->pScript;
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
        ground.vy = pModel->groundY;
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
    if (pModel->targetModelSlot != 0) {
        LibGearUpdateModelTarget(pModel);
    }
    while (isRunning) {
        pStart = pScript;
        param = *pScript++;
        opcode = param;
        arg = param >> 8;
        switch (opcode) {
        case LIBGEAR_OP_END:
            pScript = pStart;
            isRunning = FALSE;
            break;
        case LIBGEAR_OP_WAIT_FRAMES:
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
        case LIBGEAR_OP_RELEASE_OBJECTS:
            LibGearReleaseSkeletonObjects(pPool, pModel->pSkeleton);
            LibGearStopAnimationScript(pModel);
            break;
        case 0x09:
            break;
        case LIBGEAR_OP_RELEASE_JOINT:
            LibGearReleaseJointObjects(pPool, pModel->pSkeleton, arg,
                                       LIBGEAR_JOINT_RELEASE_ROTATION | LIBGEAR_JOINT_RELEASE_TRANSLATION | LIBGEAR_JOINT_RELEASE_SCALE);
            break;
        case LIBGEAR_OP_RESET_POSE: {
            ModelJoint* pJoint = pModel->pSkeleton;
            s32 count;
            s32 n;

            LibGearReleaseSkeletonObjects(pPool, pJoint);
            count = pJoint->jointCountOrIndex - 1;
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
        case LIBGEAR_OP_CLEAR_OFFSETS:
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
        case LIBGEAR_OP_RELEASE_JOINT_ROTATION:
            LibGearReleaseJointObjects(pPool, pModel->pSkeleton, arg, LIBGEAR_JOINT_RELEASE_ROTATION);
            break;
        case LIBGEAR_OP_RELEASE_JOINT_TRANSLATION:
            LibGearReleaseJointObjects(pPool, pModel->pSkeleton, arg, LIBGEAR_JOINT_RELEASE_TRANSLATION);
            break;
        case 0x0F:
            break;
        case LIBGEAR_OP_APPLY_KEYFRAME: {
            LibGearAnimation* pEntry = LibGearGetAnimationEntry(pModel, arg, &i);

            LibGearApplyKeyframeFrame(pModel->pSkeleton, pEntry);
            break;
        }
        case LIBGEAR_OP_PLAY_ANIMATION:
            pEntry = LibGearGetAnimationEntry(pModel, arg, &i);
            param = *pScript++;
            if (i == 0) {
                u8 flags = param >> 8;

                LibGearSetupKeyframeObjectsKeepPose(pPool, pModel->pSkeleton, pEntry, flags, (u8)param);
                result = -1;
                pModel->moveDistance = abs(pEntry->moveDistance * (pModel->scale * pModel->pSkeleton->scale.vz >> 12) >> 12);
                LibGearPlayAnimationScript(pModel, pEntry, flags);
            }
            break;
        case 0x12:
            break;
        case LIBGEAR_OP_TWEEN_TO_POSE:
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
                LibGearSetupPoseTween(pPool, pModel->pSkeleton, pEntry, high2, arg, low2, high);
            }
            result = -1;
            LibGearStopAnimationScript(pModel);
            break;
        case LIBGEAR_OP_ANIMATE_MODELS: {
            u8 sourceId;

            param = *pScript++;
            sourceId = param;
            high = param >> 8;
            high2 = LibGearResolveModelSlot(pModel, sourceId, &param);
            LibGearResolveModelSlot(pModel, arg, &param);
            low2 = pModel->commandCount;
            if (arg == LIBGEAR_SLOT_ARG_OWN) {
                pModel->commandCount = 0;
            }
            for (i = 0; i < LIBGEAR_BASE_MODEL_SLOT_COUNT; i++) {
                if ((param >> i) & 1) {
                    if (sourceId == 0xFF) {
                        LibGearStartOrQueueAnimation(g_LibGearModels[i], g_LibGearModels[i], (s32)pPool, high);
                    } else {
                        LibGearStartOrQueueAnimation(g_LibGearModels[i], g_LibGearModels[high2], (s32)pPool, high);
                    }
                }
            }
            pModel->commandCount = low2;
            if (arg == LIBGEAR_SLOT_ARG_OWN) {
                return;
            }
            break;
        }
        case LIBGEAR_OP_SPLIT_MODEL: {
            Model* pNew;
            ModelJoint* pNewSkeleton;

            param = *pScript++;
            for (i = LIBGEAR_BASE_MODEL_SLOT_COUNT; i < MAX_MODELS; i++) {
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
            pNew->targetModelSlot = 0;
            pNew->textureOffsetX = -1;
            pNew->hasSedsEntry = 0;
            pNew->pModelFile = 0;
            pNew->pModelSource = 0;
            pNew->depthShade = 0x6B;
            pNew->pScript = 0;
            pNew->linkedModelSlot = pModel->modelSlot;
            pNew->modelSlot = i;
            pNew->numCloths = 0;
            pNew->numTextures = 0;
            LibGearAllocateTrails(pNew);
            pNewSkeleton = HeapAlloc(pModel->pSkeleton->jointCountOrIndex * sizeof(ModelJoint), 1);
            pNew->pSkeleton = pNewSkeleton;
            for (i = 0; i < pModel->pSkeleton->jointCountOrIndex; i++) {
                pNewSkeleton[i] = pModel->pSkeleton[i];
                if (pModel->pSkeleton[i].pParent != NULL) {
                    pNewSkeleton[i].pParent =
                        &pNewSkeleton[((u32)pModel->pSkeleton[i].pParent - (u32)pModel->pSkeleton) / sizeof(ModelJoint)];
                }
                pNewSkeleton[i].doRender = 0;
                pNewSkeleton[i].pRotationObject = NULL;
                pNewSkeleton[i].pTranslationObject = NULL;
            }
            LibGearTransferJointSubtree(pPool, param, pModel->pSkeleton, pNewSkeleton);
            if (arg != 0xFF) {
                LibGearStartOrQueueAnimation(pNew, pNew, (s32)pPool, arg);
            }
            break;
        }
        case LIBGEAR_OP_REJOIN_MODEL:
            LibGearTransferJointRenderFlags(pModel->pSkeleton, g_LibGearModels[pModel->linkedModelSlot]->pSkeleton);
            LibGearFreeModel(pModel->modelSlot);
            if (arg != 0xFF) {
                LibGearStartOrQueueAnimation(g_LibGearModels[pModel->linkedModelSlot],
                                    g_LibGearModels[pModel->linkedModelSlot], (s32)pPool, arg);
            }
            return;
        case LIBGEAR_OP_FREE_MODEL:
            LibGearFreeModel(pModel->modelSlot);
            return;
        case LIBGEAR_OP_PLAY_COMMANDS: {
            LibGearAnimation* pEntry = LibGearGetAnimationEntry(pModel, arg, &i);

            LibGearPlayAnimationScript(pModel, pEntry, *pScript++);
            break;
        }
        case LIBGEAR_OP_STOP_COMMANDS:
            LibGearStopAnimationScript(pModel);
            break;
        case LIBGEAR_OP_MOVE_IMAGE: {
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
        case LIBGEAR_OP_QUEUE_JOINT_TRANSFORM:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            LibGearQueueJointTransformCommand(pModel, pPool, &pModel->pSkeleton[arg], low, high, (u8)param, param >> 8,
                                              *pScript++, *pScript++, *pScript++, *pScript++, *pScript++, *pScript++,
                                              *pScript++);
            result = -1;
            break;
        case LIBGEAR_OP_SET_SCALED_MATRICES:
            pModel->useScaledMatrices = arg;
            break;
        case LIBGEAR_OP_SELECT_MODEL: {
            Model* pOther = g_LibGearModels[(u8)LibGearResolveModelSlot(pSelf, arg, &param)];

            if (pOther != NULL) {
                pModel = pOther;
            }
            break;
        }
        case LIBGEAR_OP_WAIT_JOINTS_ANY:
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
        case LIBGEAR_OP_WAIT_JOINTS:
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
        case LIBGEAR_OP_WAIT_LOOPS:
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
        case LIBGEAR_OP_SET_JOINT_VISIBILITY:
            LibGearSetJointVisibility(pModel, &pModel->pSkeleton[*pScript++], arg);
            break;
        case LIBGEAR_OP_SET_UPDATE:
            if (pModel != NULL) {
                pModel->doUpdate = arg & 1;
            }
            break;
        case LIBGEAR_OP_ATTACH_MODELS: {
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
                            LibGearProjectOntoAxis(&delta, &axisY, &axisZ, pModel->scale);
                        g_LibGearModels[i]->attachOffsetY =
                            LibGearProjectOntoAxis(&delta, &axisZ, &axisX, pModel->scale);
                        g_LibGearModels[i]->attachOffsetZ =
                            LibGearProjectOntoAxis(&delta, &axisX, &axisY, pModel->scale);
                    } else {
                        g_LibGearModels[i]->attachOffsetX = x;
                        g_LibGearModels[i]->attachOffsetY = y;
                        g_LibGearModels[i]->attachOffsetZ = z;
                    }
                }
            }
            break;
        }
        case LIBGEAR_OP_DETACH_MODELS:
            LibGearResolveModelSlot(pModel, arg, &param);
            for (i = 0; i < 8; i++) {
                // No braces: their block note alone makes loop.c hoist the 0xFF out of the main loop
                if (((param >> i) & 1) && g_LibGearModels[i] != NULL)
                    g_LibGearModels[i]->parentModelSlot = LIBGEAR_MODEL_SLOT_NONE;
            }
            break;
        case LIBGEAR_OP_COMPUTE_MATRICES:
            if (pModel->useScaledMatrices != 0) {
                LibGearComputeScaledJointMatrices(pModel->pSkeleton, pModel->scale);
            } else {
                LibGearComputeJointMatrices(pModel->pSkeleton, pModel->scale);
            }
            break;
        case LIBGEAR_OP_WAIT_JOINT_FRAME_NEAR:
        case LIBGEAR_OP_WAIT_JOINT_FRAME_FAR: {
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
                if (opcode == LIBGEAR_OP_WAIT_JOINT_FRAME_NEAR) {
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
        case LIBGEAR_OP_WAIT_UNTIL_NEAR:
            if (LibGearGetModelDistance(pModel) >= pModel->moveDistance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case LIBGEAR_OP_WAIT_UNTIL_FAR:
            if (LibGearGetModelDistance(pModel) <= pModel->moveDistance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x2C:
        case 0x2D:
            break;
        case LIBGEAR_OP_SET_ARRIVAL_SCRIPT:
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
        case LIBGEAR_OP_RESET_LOOP_COUNT:
            *pScript++ = 0;
            break;
        case LIBGEAR_OP_LOOP: {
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
        case LIBGEAR_OP_JUMP:
            param = *pScript;
            pScript = (s16*)((s32)pStart + param);
            break;
        case LIBGEAR_OP_JUMP_RANDOM:
            param = *pScript++;
            if (rand() >= 0x4000) {
                pScript = (s16*)((s32)pStart + param);
            }
            break;
        case LIBGEAR_OP_SET_WAIT_SCRIPT:
            pModel->waitTimer = 0;
            pModel->waitFrames = *pScript++;
            param = *pScript++;
            if (arg != 0) {
                pModel->pWaitScript = (s32)pStart + param;
            } else {
                pModel->pWaitScript = 0;
            }
            break;
        case LIBGEAR_OP_SET_GROUND_SCRIPT:
            param = *pScript++;
            if (arg != 0) {
                pModel->pGroundScript = (s32)pStart + param;
            } else {
                pModel->pGroundScript = 0;
            }
            break;
        case LIBGEAR_OP_TURN_JOINT_TO_TARGET:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            LibGearTurnJointToPoint(pPool, pModel->pSkeleton, 0, arg, low, high, pModel->targetX,
                                    pModel->targetY, pModel->targetZ);
            break;
        case LIBGEAR_OP_TURN_JOINT_TO_TARGET_YAW:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            LibGearTurnJointToPoint(pPool, pModel->pSkeleton, 1, arg, low, high, pModel->targetX,
                                    pModel->targetY, pModel->targetZ);
            break;
        case 0x3A:
            break;
        case 0x33:
        case 0x34:
        case 0x3B:
            param = *pScript++;
            break;
        case LIBGEAR_OP_FADE_OUT_SOUND:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            SoundFadeElementVolumeById(low + LibGearGetSoundBankId(pModel, arg), 0, high);
            break;
        case LIBGEAR_OP_RUN_QUEUED_IF_QUEUED:
            param = pModel->commandCount;
            if (param >= 2) {
                for (i = 1; i < param; i++) {
                    if (pModel->queuedAnimIds[i - 1] == arg) {
                        goto runQueuedCommands;
                    }
                }
            }
            break;
        case 0x3E:
        case 0x3F:
            break;
        case LIBGEAR_OP_ROTATE: {
            s16 x = *pScript++;
            s16 y = *pScript++;
            s16 z = *pScript++;

            LibGearSetJointRotation(pPool, pModel->pSkeleton, arg, x, y, z);
            result = -1;
            break;
        }
        case LIBGEAR_OP_ROTATE_BY: {
            s16 x = pModel->pSkeleton->rotation.vx + *pScript++;
            s16 y = pModel->pSkeleton->rotation.vy + *pScript++;
            s16 z = pModel->pSkeleton->rotation.vz + *pScript++;

            LibGearSetJointRotation(pPool, pModel->pSkeleton, arg, x, y, z);
            result = -1;
            break;
        }
        case LIBGEAR_OP_FACE_TARGET:
        case LIBGEAR_OP_FACE_TARGET_YAW: {
            s32 dx = pModel->targetX - pModel->pSkeleton->translation.x;
            s32 dy = pModel->targetY - pModel->pSkeleton->translation.y;
            s32 dz = pModel->targetZ - pModel->pSkeleton->translation.z;
            s16 pitch;
            s16 yaw;
            s16 roll;

            if (opcode == LIBGEAR_OP_FACE_TARGET_YAW) {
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
        case LIBGEAR_OP_SET_ROTATION_OFFSET:
            pModel->rotOffset[0] = *pScript++;
            pModel->rotOffset[1] = *pScript++;
            pModel->rotOffset[2] = *pScript++;
            break;
        case LIBGEAR_OP_ADD_ROTATION_OFFSET:
            pModel->rotOffset[0] += *pScript++;
            pModel->rotOffset[1] += *pScript++;
            pModel->rotOffset[2] += *pScript++;
            break;
        case LIBGEAR_OP_SET_ROTATION_STEP:
            pModel->rotStep[0] = *pScript++;
            pModel->rotStep[1] = *pScript++;
            pModel->rotStep[2] = *pScript++;
            break;
        case LIBGEAR_OP_ADD_ROTATION_STEP:
            pModel->rotStep[0] += *pScript++;
            pModel->rotStep[1] += *pScript++;
            pModel->rotStep[2] += *pScript++;
            break;
        case LIBGEAR_OP_SET_SKIP_GROUND_SNAP:
            pModel->skipGroundSnap = arg;
            break;
        case LIBGEAR_OP_SET_POSITION:
            pModel->pSkeleton->translation.x = *pScript++;
            pModel->pSkeleton->translation.y = *pScript++;
            pModel->pSkeleton->translation.z = *pScript++;
            break;
        case LIBGEAR_OP_KEEP_DISTANCE:
            if (arg == 0xFB) {
                s32 dx = pModel->pSkeleton->translation.x - pModel->targetX;
                s32 dy = pModel->pSkeleton->translation.y - pModel->targetY;
                s32 dz = pModel->pSkeleton->translation.z - pModel->targetZ;
                s32 distance = SquareRoot0(dx * dx + dy * dy + dz * dz) + 1;

                pModel->pSkeleton->translation.x = pModel->targetX + dx * pModel->moveDistance / distance;
                pModel->pSkeleton->translation.y = pModel->targetY + dy * pModel->moveDistance / distance;
                pModel->pSkeleton->translation.z = pModel->targetZ + dz * pModel->moveDistance / distance;
            }
            break;
        case LIBGEAR_OP_SET_POSITION_OFFSET:
            pModel->posOffset[0] = *pScript++;
            pModel->posOffset[1] = *pScript++;
            pModel->posOffset[2] = *pScript++;
            break;
        case LIBGEAR_OP_ADD_POSITION_OFFSET:
            pModel->posOffset[0] += *pScript++;
            pModel->posOffset[1] += *pScript++;
            pModel->posOffset[2] += *pScript++;
            break;
        case LIBGEAR_OP_SET_POSITION_STEP:
            pModel->posStep[0] = *pScript++;
            pModel->posStep[1] = *pScript++;
            pModel->posStep[2] = *pScript++;
            break;
        case LIBGEAR_OP_ADD_POSITION_STEP:
            pModel->posStep[0] += *pScript++;
            pModel->posStep[1] += *pScript++;
            pModel->posStep[2] += *pScript++;
            break;
        case LIBGEAR_OP_APPROACH_TARGET: {
            s32 dx = pModel->targetX - pModel->pSkeleton->translation.x;
            s32 dy = pModel->targetY - pModel->pSkeleton->translation.y;
            s32 dz = pModel->targetZ - pModel->pSkeleton->translation.z;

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
        case LIBGEAR_OP_SET_TARGET:
            pModel->targetModelSlot = 0;
            pModel->targetX = *pScript++;
            pModel->targetY = *pScript++;
            pModel->targetZ = *pScript++;
            break;
        case 0x51:
        case 0x52:
        case 0x53:
            break;
        case LIBGEAR_OP_SET_MOVE_DISTANCE:
            pModel->moveDistance = *pScript++ * (pModel->scale * pModel->pSkeleton->scale.vz >> 12) >> 12;
            break;
        case LIBGEAR_OP_ADD_MOVE_DISTANCE:
            pModel->moveDistance += *pScript++ * (pModel->scale * pModel->pSkeleton->scale.vz >> 12) >> 12;
            break;
        case LIBGEAR_OP_ADD_MOVE_DISTANCE_UNSCALED:
            pModel->moveDistance += *pScript++;
            break;
        case LIBGEAR_OP_ADD_MODEL_RADIUS:
            i = (u8)LibGearResolveModelSlot(pModel, arg, &param);
            pModel->moveDistance += LibGearGetModelRadius(i);
            break;
        case 0x58:
        case 0x59:
        case 0x5A:
            break;
        case LIBGEAR_OP_SET_COMMAND_QUEUE:
            param = pModel->commandCount;
            if (arg != 1 || param < 2) {
                pModel->commandCount = arg;
                if (arg == 2) {
                runQueuedCommands:
                    pModel->commandCount = 0;
                    if (param >= 2) {
                        for (i = 1; i < param; i++) {
                            LibGearStartOrQueueAnimation(pModel, g_LibGearModels[pModel->queuedModelSlots[i - 1]], (s32)pPool,
                                                pModel->queuedAnimIds[i - 1]);
                        }
                        return;
                    }
                }
            }
            break;
        case LIBGEAR_OP_JUMP_IF_AT_TARGET:
            param = *pScript++;
            if (pModel->targetX == pModel->pSkeleton->translation.x && pModel->targetY == pModel->pSkeleton->translation.y &&
                pModel->targetZ == pModel->pSkeleton->translation.z) {
                pScript = (s16*)((s32)pStart + param);
            }
            break;
        case 0x5D:
            param = *pScript++;
            pModel->pSkeleton[param].scale.pad = arg;
            break;
        case LIBGEAR_OP_SET_SCALE:
            param = *pScript++;
            pModel->scale = param;
            break;
        case LIBGEAR_OP_SET_FLAGS:
            param = *pScript++;
            pModel->flags = param;
            break;
        case 0x60:
        case 0x61:
            break;
        case LIBGEAR_OP_SET_JOINT_TRANSFORM:
            LibGearSetJointTransform(pModel, &pModel->pSkeleton[*pScript++], arg, *pScript++, *pScript++, *pScript++);
            break;
        case LIBGEAR_OP_PLAY_INLINE_COMMANDS:
            param = *pScript++;
            pModel->frame = 0;
            pModel->frameCount = -1;
            pModel->commandIndex = 0;
            pModel->numCommands = arg;
            pModel->pScriptCursor = (u8*)pScript;
            pScript = (s16*)((s32)pStart + param);
            break;
        case LIBGEAR_OP_SET_SWING_OFFSET_Y:
            pModel->swingOffsetY = *pScript++;
            break;
        case 0x65:
        case 0x66:
        case 0x67:
        case 0x68:
        case 0x69:
        case 0x6A:
            break;
        case LIBGEAR_OP_SET_JOINT_ROTATION_ORDER:
            param = *pScript++;
            pModel->pSkeleton[param].useRotOrderYXZ = arg;
            break;
        case LIBGEAR_OP_WAIT_ARCHIVE:
            if (ArchiveDataSync() != 0) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case LIBGEAR_OP_SET_BUSY:
            pModel->isBusy = arg & 1;
            break;
        case LIBGEAR_OP_WAIT_BUSY: {
            u8 slot = LibGearResolveModelSlot(pModel, arg, &param);

            param = *pScript++;
            if (g_LibGearModels[slot] != NULL && g_LibGearModels[slot]->isBusy == (param & 1)) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        }
        case LIBGEAR_OP_SET_ANIMATION_BIT_MASK:
            if (arg != 0) {
                pModel->animationBitMask = g_LibGearModelBitMask;
            } else {
                pModel->animationBitMask = -1;
            }
            break;
        case LIBGEAR_OP_JUMP_IF_BIT_MASK:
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
    pModel->pScript = (u32)pScript;
    if (tickState != 0) {
        FieldNoOp2();
    }
}

void LibGearSetJointRotation(LibGearJointObjectPool* pList, ModelJoint* pJoint, s32 numFrames, s32 x, s32 y, s32 z) {
    LibGearJointObject* pObject;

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
        pObject->objectType = 0xFE;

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

void LibGearTurnJointToPoint(LibGearJointObjectPool* pList, ModelJoint* pJoint, s32 yawOnly, s32 minTurn, s32 turnGain, s32 turnGainStep, s32 x, s32 y, s32 z) {
    LibGearJointObject* pObject;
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
        pObject->opcode = yawOnly + LIBGEAR_JOINT_OPCODE_MOVE_BASE;
        pObject->objectType = 0xFE;

        dx = x - pJoint->translation.x;
        dy = y - pJoint->translation.y;
        dz = z - pJoint->translation.z;

        pObject->startX = SquareRoot0(dx * dx + dy * dy + dz * dz) + 1;
        pObject->startY = minTurn;
        pObject->startZ = turnGain;
        pObject->targetX = x;
        pObject->targetY = y;
        pObject->targetZ = z;
        pObject->curFrame = 0;
        pObject->endFrame = turnGainStep;

        pJoint->pRotationObject = pObject;
    }
}

void LibGearPlayAnimationScript(Model* pModel, LibGearAnimation* pAnimation, s32 isLooping) {
    if (pAnimation->numCommands != 0) {
        pModel->frame = 0;
        if (isLooping != 0) {
            pModel->frameCount = pAnimation->frameCount;
        } else {
            pModel->frameCount = -1;
        }
        pModel->commandIndex = 0;
        pModel->numCommands = pAnimation->numCommands;
        pModel->pScriptCursor = (u8*)pAnimation + pAnimation->dataOffset;
        pModel->pScriptStart = pModel->pScriptCursor;
    } else {
        pModel->frame = LIBGEAR_SCRIPT_FRAME_STOPPED;
    }
}

// Returns the SEDS id of the sound bank `type` selects, 0
// being the global main bank. There is NO default return: retail's `li v0,2` for the
// last compare is what an unknown type returns, and adding `return 2;` both shifts
// this arm order (the type == 1 arm must be the else, so its body is emitted last)
// and lets cc1 fill the unknown-type branch's delay slot with arm 2's pointer load.
s32 LibGearGetSoundBankId(Model* pModel, s32 type) {
    SoundFile* pBank;

    if (type == 0) {
        return g_BattleSoundBankMain->sedId << 16;
    } else if (type != 1) {
        if (type == 2) {
            pBank = pModel->pSoundBank2->entries[1];
            return pBank->sedId << 16;
        }
    } else {
        pBank = pModel->pSoundBank1->entries[1];
        return pBank->sedId << 16;
    }
}

// ModelScriptCommand::type, of the types with a known use
#define LIBGEAR_COMMAND_LIGHT 2
#define LIBGEAR_COMMAND_JOINT_VISIBILITY 7
#define LIBGEAR_COMMAND_ANIMATION 8
#define LIBGEAR_COMMAND_TEXTURE 9

// One command of the per-frame animation script that Model::pScriptCursor walks.
// The frame index at 0x0 is compared against Model::frame, the id at 0x2 selects the
// handler and also decides the command's length (0x14, 0x12, 0x1C, 0xA, 8, 6, 4).
typedef struct {
    /* 0x0  */ s16 frame;
    /* 0x2  */ u8 type;
    /* 0x3  */ u8 index;
    union {
        /* 0x4 */ u8 enable; // types 2, 3, 4 and 9: 0 is the short form that turns the thing off
        // type 2: sets g_LibGearLights[index]
        struct {
            /* 0x4  */ u8 enable;
            /* 0x5  */ u8 isDetached; // the light follows no model
            /* 0x6  */ u8 jointIndex;
            /* 0x7  */ u8 red; // 8-bit colour, 16 times that in the colour matrix
            /* 0x8  */ u8 green;
            /* 0x9  */ u8 blue;
            /* 0xA  */ u16 offsetX;
            /* 0xC  */ u16 offsetY;
            /* 0xE  */ u16 offsetZ;
            /* 0x10 */ u16 strength;
        } light;
        // type 7
        struct {
            /* 0x4  */ u8 jointIndex;
            /* 0x5  */ u8 doRender; // bit 0
        } joint;
        // type 8
        struct {
            /* 0x4  */ u8 unk4;
            /* 0x5  */ u8 animId; // for every model of Model::modelBitMask; 0 = none
        } animation;
        // type 9: the arguments of LibGearInitializeTextureAnimation for Model::pTextures[index]
        struct {
            /* 0x4  */ u8 enable;
            /* 0x5  */ u8 targetIndex; // Model::pTextures entry, 0xFF = none
            /* 0x6  */ u8 mode; // bit 0x80: the coordinates are relative to the model's CLUT
            /* 0x7  */ u8 interpolation; // LibGearGetInterpolationFunc
            /* 0x8  */ u16 x0;
            /* 0xA  */ u16 y0;
            /* 0xC  */ u16 x1;
            /* 0xE  */ u16 y1;
            /* 0x10 */ u16 colour1;
            /* 0x12 */ u8 flags;
            /* 0x13 */ u8 width;
            /* 0x14 */ u8 height;
            /* 0x15 */ u8 pad15;
            /* 0x16 */ s16 angleStep;
            /* 0x18 */ s16 divisor;
            /* 0x1A */ s16 offset;
        } texture;
    } args;
} ModelScriptCommand; // Size: 0x1C


LibGearTextureAnimation* LibGearInitializeTextureAnimation(LibGearTextureAnimation* pTexture, LibGearTextureAnimation* pTarget, u16 mode, u32 flags, s16* pRows, s16 x0, s16 y0,
                     s16 colour0, s16 x1, s16 y1, s16 colour1, s16 x, s16 y, u32 argWidth, u32 argHeight,
                     s16 angleStep, s16 divisor, s16 offset, s16 (*pInterpolate)(u_short, s16, s16));
void LibGearStepAnimationCommands(Model* pModel, s32 pPool, s32 packetIndex) {
    ModelScriptCommand* pCmd;
    ModelScriptCommand* pCommand;
    ModelScriptCommand* pLightCommand;
    LibGearTextureAnimation* pTarget;
    s16* pColorMatrix;
    s16 (*pInterpolate)(s16, s16, s16);
    s16 x0;
    s16 y0;
    s16 x1;
    s16 y1;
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
            case LIBGEAR_COMMAND_LIGHT:
                if (pCmd->args.enable != 0) {
                    u32 index = pCmd->index;
                    if (index < 2) {
                        pLightCommand = pCmd;
                        if (pCmd->args.light.isDetached != 0) {
                            g_LibGearLights[index].modelSlot = -1;
                        } else {
                            g_LibGearLights[index].modelSlot = pModel->modelSlot;
                        }
                        g_LibGearLights[pLightCommand->index].jointIndex = pLightCommand->args.light.jointIndex;
                        ((MATRIX*)g_LibGearColorMatrix)->m[0][pLightCommand->index + 1] = pLightCommand->args.light.red * 16;
                        ((MATRIX*)g_LibGearColorMatrix)->m[1][pLightCommand->index + 1] = pLightCommand->args.light.green * 16;
                        ((MATRIX*)g_LibGearColorMatrix)->m[2][pLightCommand->index + 1] = pLightCommand->args.light.blue * 16;
                        g_LibGearLights[pLightCommand->index].offsetX = pLightCommand->args.light.offsetX;
                        g_LibGearLights[pLightCommand->index].offsetY = pLightCommand->args.light.offsetY;
                        g_LibGearLights[pLightCommand->index].offsetZ = pLightCommand->args.light.offsetZ;
                        g_LibGearLights[pLightCommand->index].strength = pLightCommand->args.light.strength;
                    }
                    pModel->pScriptCursor += 0x12;
                } else {
                    g_LibGearLights[pCmd->index].strength = 0;
                    pModel->pScriptCursor += 6;
                }
                break;
            case 3:
            case 4:
                LibGearStopTrail((short*)&pModel->pTrails[pCmd->index], packetIndex);
                if (pCmd->args.enable != 0) {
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
            case LIBGEAR_COMMAND_JOINT_VISIBILITY:
                pModel->pSkeleton[pCmd->args.joint.jointIndex].doRender = pCmd->args.joint.doRender & 1;
                pModel->pScriptCursor += 6;
                break;
            case LIBGEAR_COMMAND_ANIMATION: {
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
                        count = pCommand->args.animation.animId;
                        if (g_LibGearModels[i] != NULL && count > 0) {
                            if (isFrom != 0) {
                                LibGearSetModelAnimationFrom((s32)pModel, (u16)i, (u16)modelBit, count);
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
            case LIBGEAR_COMMAND_TEXTURE:
                if (pCmd->args.enable != 0) {
                    if (pCmd->index < pModel->numTextures) {
                        if (pCmd->args.texture.targetIndex != 0xFF && pCmd->args.texture.targetIndex < pModel->numTextures) {
                            pTarget = &pModel->pTextures[pCmd->args.texture.targetIndex];
                        } else {
                            pTarget = NULL;
                        }
                        pColorMatrix = NULL;
                        if ((pCmd->args.texture.mode & 0x7F) >= 4) {
                            pColorMatrix = g_LibGearColorMatrix;
                        }
                        pInterpolate = LibGearGetInterpolationFunc(pCmd->args.texture.interpolation);
                        x0 = pCmd->args.texture.x0;
                        y0 = pCmd->args.texture.y0;
                        x1 = pCmd->args.texture.x1;
                        y1 = pCmd->args.texture.y1;
                        colour1 = pCmd->args.texture.colour1;
                        if (pCmd->args.texture.mode & 0x80) {
                            if (pModel->textureOffsetX < 0) {
                                break;
                            }
                            x0 += pModel->clutOffsetX;
                            y0 += pModel->clutOffsetY;
                            if ((pCmd->args.texture.flags >> 4) == 1) {
                                x1 += pModel->clutOffsetX;
                                y1 += pModel->clutOffsetY;
                            }
                        }
                        LibGearInitializeTextureAnimation(&pModel->pTextures[pCmd->index], pTarget, pCmd->args.texture.mode & 0x7F,
                                      pCmd->args.texture.flags | (LIBGEAR_TEXTURE_ALLOC_RESULT | LIBGEAR_TEXTURE_ALLOC_START | LIBGEAR_TEXTURE_ALLOC_PIXELS), pColorMatrix, x0, y0, 0, x1, y1, colour1, x0, y0,
                                      pCmd->args.texture.width, pCmd->args.texture.height, pCmd->args.texture.angleStep, pCmd->args.texture.divisor, pCmd->args.texture.offset,
                                      (s16 (*)(u_short, s16, s16))pInterpolate);
                    }
                    pModel->pScriptCursor += 0x1C;
                } else {
                    LibGearFreeTextureAnimation(&pModel->pTextures[pCmd->index]);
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
    int dx = pModel->targetX - pModel->pSkeleton->translation.x;
    int dy = pModel->targetY - pModel->pSkeleton->translation.y;
    int dz = pModel->targetZ - pModel->pSkeleton->translation.z;

    return SquareRoot0(dx * dx + dy * dy + dz * dz);
}

void LibGearUpdateModelTarget(Model* pModel) {
    Model* pTarget;
    MATRIX* pMatrix;
    long targetPos[4];
    s32 slot;
    s32 jointIndex;
    LibGearJointObject* pObject;

    slot = 0;
    if (pModel->targetModelSlot == LIBGEAR_SLOT_ARG_FIRST_OF_MASK) {
        for (slot = 0; slot < LIBGEAR_BASE_MODEL_SLOT_COUNT; slot++) {
            if ((pModel->modelBitMask >> slot) & 0x1) {
                break;
            }
        }
    }

    if (pModel->targetModelSlot == LIBGEAR_SLOT_ARG_CURRENT) {
        slot = g_LibGearCurrentModelIndex;
    }
    if (pModel->targetModelSlot == LIBGEAR_SLOT_ARG_OWN) {
        slot = pModel->modelSlot;
    }
    if (pModel->targetModelSlot == LIBGEAR_SLOT_ARG_LINKED) {
        slot = pModel->linkedModelSlot;
    }
    if (pModel->targetModelSlot == LIBGEAR_SLOT_ARG_FIXED) {
        slot = LIBGEAR_FIXED_MODEL_SLOT;
    }
    if (pModel->targetModelSlot > 0 && pModel->targetModelSlot < 0x80) {
        slot = pModel->targetModelSlot - 1;
    }

    pTarget = g_LibGearModels[slot];
    if (pTarget == NULL) {
        return;
    }

    if (slot == pModel->modelSlot) {
        return;
    }

    jointIndex = pModel->targetJointIndex;
    pMatrix = (MATRIX*)0x1F800000;

    if (jointIndex != 0) {
        CompMatrix(
            &pTarget->pSkeleton[0].localTransform,
            &pTarget->pSkeleton[jointIndex].globalTransform,
            pMatrix
        );
    } else {
        pMatrix = &pTarget->pSkeleton[0].localTransform;
    }

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);

    gte_ldv0((SVECTOR*)&pModel->targetOffsetX);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(targetPos);

    pModel->targetX = targetPos[0];
    pModel->targetY = targetPos[1];
    pModel->targetZ = targetPos[2];

    pObject = pModel->pSkeleton->pRotationObject;
    if (pObject != NULL) {
        if ((u32)(pObject->opcode - LIBGEAR_JOINT_OPCODE_MOVE_BASE) < 2) {
            pObject->targetX = targetPos[0];
            pObject->targetY = targetPos[1];
            pObject->targetZ = targetPos[2];
        }
    }
}



void LibGearTransferJointSubtree(LibGearJointObjectPool* pList, s32 jointIndex, ModelJoint* pSkeleton, ModelJoint* pTargetSkeleton) {
    ModelJoint* pChild;
    s32 jointCount;
    s32 i;

    pChild = pSkeleton;
    jointCount = pSkeleton->jointCountOrIndex;
    pSkeleton[jointIndex].doRender = 0;
    pTargetSkeleton[jointIndex].doRender = 1;
    LibGearFreeJointObject(pList, pSkeleton[jointIndex].pRotationObject);
    pSkeleton[jointIndex].pRotationObject = NULL;
    LibGearFreeJointObject(pList, pSkeleton[jointIndex].pTranslationObject);
    pSkeleton[jointIndex].pTranslationObject = NULL;
    LibGearFreeJointObject(pList, pSkeleton[jointIndex].pScaleObject);
    pSkeleton[jointIndex].pScaleObject = NULL;
    for (i = 1; i < jointCount; i++) {
        pChild++;
        if (pChild->pParent == &pSkeleton[jointIndex]) {
            LibGearTransferJointSubtree(pList, pChild->jointCountOrIndex, pSkeleton, pTargetSkeleton);
        }
    }
}

void LibGearTransferJointRenderFlags(ModelJoint* pSkeleton, ModelJoint* pTargetSkeleton) {
    int i;
    u_short jointCount = pSkeleton->jointCountOrIndex;

    for (i = 1; i < jointCount; i++) {
        pSkeleton++;
        pTargetSkeleton++;

        if (pSkeleton->doRender != 0) {
            pSkeleton->doRender = 0;
            pTargetSkeleton->doRender = 1;
        }
    }
}

s16 LibGearProjectOntoAxis(VECTOR* pDelta, VECTOR* pAxisA, VECTOR* pAxisB, s32 scale) {
    VECTOR axis;
    s32 dot;
    s32 length;

    OuterProduct12(pAxisA, pAxisB, &axis);
    dot = axis.vx * pDelta->vx + axis.vy * pDelta->vy + axis.vz * pDelta->vz;
    length = SquareRoot0(axis.vx * axis.vx + axis.vy * axis.vy + axis.vz * axis.vz) + 1;
    return ((dot << 4) / length << 8) / scale;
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
    if ((type & 0xFF) == LIBGEAR_SLOT_ARG_FIRST_OF_MASK) {
        type = LibGearGetFirstModelIndex();
    } else if ((type & 0xFF) == LIBGEAR_SLOT_ARG_CURRENT) {
        type = (u8)g_LibGearCurrentModelIndex;
    } else if ((type & 0xFF) == LIBGEAR_SLOT_ARG_OWN || (type & 0xFF) == LIBGEAR_SLOT_ARG_OWN_ALSO) {
        type = pModel->modelSlot;
    } else if ((type & 0xFF) == LIBGEAR_SLOT_ARG_LINKED) {
        type = pModel->linkedModelSlot;
    } else if ((type & 0xFF) == LIBGEAR_SLOT_ARG_FIXED) {
        type = LIBGEAR_FIXED_MODEL_SLOT;
    } else if ((type & 0xFF) == LIBGEAR_SLOT_ARG_SPLIT_FIRST) {
        type = pModel->modelSlot * 2 + LIBGEAR_BASE_MODEL_SLOT_COUNT;
    } else if ((type & 0xFF) == LIBGEAR_SLOT_ARG_SPLIT_SECOND) {
        type = pModel->modelSlot * 2 + LIBGEAR_BASE_MODEL_SLOT_COUNT + 1;
    }

    *pMask = 1 << (type & 0xFF);
    return type & 0xFF;
}


void* LibGearGetAnimationEntry(Model* pModel, u8 index, s32* pFlags) {
    void* pResult;

    *pFlags = 0;
    if (index >= LIBGEAR_ANIM_ID_DEFAULT_BASE) {
        u8 entry = pModel->defaultAnimation;

        index = entry & LIBGEAR_DEFAULT_ANIM_ID_MASK;
        *pFlags = entry & LIBGEAR_DEFAULT_ANIM_FLAG;
    }

    if (index >= LIBGEAR_ANIM_ID_HIGH_BASE) {
        pResult = pModel->pEntryTableHigh[index - LIBGEAR_ANIM_ID_HIGH_INDEX_OFFSET];
    } else {
        pResult = pModel->pEntryTableLow[index + 1];
    }

    return pResult;
}

void LibGearQueueJointTransformCommand(Model* pModel, LibGearJointObjectPool* pList, ModelJoint* pJoint, u8 flags,
                   u8 mode, u8 objectType, u8 loops, s16 startX, s16 startY, s16 startZ,
                   s16 endX, s16 endY, s16 endZ, s16 numFrames) {
    u8 channel;
    LibGearJointObject* pObject;
    ModelJoint* pChild;
    u16 baseX;
    u16 baseY;
    u16 baseZ;
    u16 endBaseX;
    u16 endBaseY;
    u16 endBaseZ;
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
        pObject->loops = loops;
        pObject->opcode = mode + LIBGEAR_JOINT_OPCODE_INTERPOLATE;
        pObject->objectType = objectType;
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
                endBaseX = pJoint->rotation.vx;
                endBaseY = pJoint->rotation.vy;
                endBaseZ = pJoint->rotation.vz;
            } else if (channel == LIBGEAR_JOINT_CHANNEL_TRANSLATION) {
                endBaseX = pJoint->translation.x;
                endBaseY = pJoint->translation.y;
                endBaseZ = pJoint->translation.z;
            } else {
                endBaseX = pJoint->scale.vx;
                endBaseY = pJoint->scale.vy;
                endBaseZ = pJoint->scale.vz;
            }
        } else {
            endBaseX = 0;
            endBaseY = 0;
            endBaseZ = 0;
        }
        pObject->startX = startX + baseX;
        pObject->startY = startY + baseY;
        pObject->startZ = startZ + baseZ;
        if (mode == 0) {
            pObject->targetX = endX + endBaseX - pObject->startX;
            pObject->targetY = endY + endBaseY - pObject->startY;
            pObject->targetZ = endZ + endBaseZ - pObject->startZ;
        } else {
            pObject->targetX = endX + endBaseX;
            pObject->targetY = endY + endBaseY;
            pObject->targetZ = endZ + endBaseZ;
        }
        pObject->curFrame = 0;
        pObject->endFrame = numFrames;
        if (channel == LIBGEAR_JOINT_CHANNEL_ROTATION) {
            if (mode < 2) {
                pJoint->rotation.vx = pObject->startX;
                pJoint->rotation.vy = pObject->startY;
                pJoint->rotation.vz = pObject->startZ;
            }
            pJoint->pRotationObject = pObject;
        } else if (channel == LIBGEAR_JOINT_CHANNEL_TRANSLATION) {
            if (mode < 2) {
                pJoint->translation.x = pObject->startX;
                pJoint->translation.y = pObject->startY;
                pJoint->translation.z = pObject->startZ;
            }
            pJoint->pTranslationObject = pObject;
        } else {
            if (mode < 2) {
                pJoint->scale.vx = pObject->startX;
                pJoint->scale.vy = pObject->startY;
                pJoint->scale.vz = pObject->startZ;
            }
            pJoint->pScaleObject = pObject;
        }
    }
    if (flags & LIBGEAR_JOINT_FLAG_RECURSE) {
        pChild = pModel->pSkeleton;
        for (i = 1; i < pModel->pSkeleton->jointCountOrIndex; i++) {
            pChild++;
            if (pChild->pParent == pJoint) {
                LibGearQueueJointTransformCommand(pModel, pList, pChild, flags & 0xFF, mode, objectType, loops,
                              startX, startY, startZ, endX, endY, endZ, numFrames);
            }
        }
    }
}

void LibGearSetJointVisibility(Model* pModel, ModelJoint* pJoint, s32 flags) {
    ModelJoint* pChild;
    int i;

    pJoint->doRender = flags & LIBGEAR_JOINT_FLAG_RENDER;

    if (flags & LIBGEAR_JOINT_FLAG_RECURSE) {
        pChild = pModel->pSkeleton;
        for (i = 1; i < pModel->pSkeleton->jointCountOrIndex; i++) {
            pChild++;
            if (pChild->pParent == pJoint) {
                LibGearSetJointVisibility(pModel, pChild, flags);
            }
        }
    }
}

// Appended block of the per-joint task AnimTaskSpawnAt allocates. Its byte offset
// is the s16 at 0xBE of the task (spriteData.allocatedDataSize).
typedef struct {
    /* 0x0  */ u8 pad0[0x4];
    /* 0x4  */ WorkListCallback_t pChainCallback; // replaced by LibGearSpriteFollowJointTask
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
    /* 0x13 */ u8 followJoint; // non-zero: LibGearSpriteFollowJointTask drives the sprite position
} LibGearJointInfo; // Size: 0x14

// Allocates a work list task plus a LibGearJointTask; returns the task
extern void LibGearSpriteFollowJointTask(void* pTask);

void LibGearCreateJointTask(void* pAnimFile, s32 animIndex, s32 pOffset, s16 direction, s16 scale, LibGearJointInfo* pInfo, Model* pModel) {
    AnimTask* pTask;
    SpriteData* pSpriteData;
    LibGearJointTask* pJointTask;

    pTask = AnimTaskSpawnAt(animIndex, pAnimFile, (ActorRotation *)pOffset, sizeof(LibGearJointTask));
    pSpriteData = &pTask->spriteData;
    SpriteSetDirection(pSpriteData, direction);
    SpriteSetFacing(pSpriteData, direction);
    SpriteSetScale(pSpriteData, scale);

    pJointTask = (LibGearJointTask*)((u8*)pTask + pSpriteData->allocatedDataSize);
    pJointTask->pModel = pModel;
    pJointTask->jointIndex = pInfo->jointIndex;

    if (pInfo->followJoint != 0) {
        pJointTask->pChainCallback = WorkListTaskGetTaskCallback(&pTask->task1);
        TimerWorkListSetTaskCallback(&pTask->task1, &LibGearSpriteFollowJointTask);
        pJointTask->offset.vx = pInfo->offsetX;
        pJointTask->offset.vy = pInfo->offsetY;
        pJointTask->offset.vz = pInfo->offsetZ;
        pJointTask->useGroundY = pInfo->useGroundY;
    }
}

void LibGearSpriteFollowJointTask(void* pTaskRaw) {
    AnimTask* pTask = pTaskRaw;
    LibGearJointTask* pJointTask;
    LVEC3 position;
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
    gte_stlvnl(&position);

    if (pJointTask->useGroundY != 0) {
        position.y = pJointTask->pModel->groundY;
    }

    pTask->spriteData.position.x = CONV_FROM_GTE(position.x);
    pTask->spriteData.position.y = CONV_FROM_GTE(position.y);
    pTask->spriteData.position.z = CONV_FROM_GTE(position.z);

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
        for (i = 1; i < pModel->pSkeleton->jointCountOrIndex; i++) {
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

    offset.vy = pModel->groundY;
    if (pModel->skipGroundSnap == 0) {
        pModel->pSkeleton->translation.y = offset.vy;
    }
}

// Computes the global transform matrix for a certain joint?
void LibGearGetJointMatrix(MATRIX* pMatrix, void* pUnused, int modelSlot, int jointIndex) {
    MATRIX _mat;
    Model* pModel;

    pModel = g_LibGearModels[modelSlot];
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

void LibGearSetDirectKeyframes(u32 isEnabled) {
    g_LibGearDirectKeyframes = isEnabled & 0x1;
}

void LibGearInitialize(int capacity) {
    int i;

    g_LibGearPendingFrameCount = 0;
    g_LibGearSwingAngle = 0;
    
    LibGearInitializeJointObjectPool(&g_LibGearJointObjectPool, capacity);
    LibGearInitializeTrailPool(&g_LibGearTrailPool, LIBGEAR_VERTEX_BUFFER_CAPACITY);

    for (i = 0; i < MAX_MODELS; i++) {
        g_LibGearModels[i] = NULL;
    }

    for (i = 0; i < MAX_MODEL_MESHES; i++) {
        g_LibGearMeshes[i].pParts = NULL;
    }

    for (i = 0; i < 2; i++) {
        g_LibGearLights[i].strength = 0;
    }
}

// A gear model's resource record: a 0x14 byte header that describes the model,
// followed by numCloths 0x24 byte material records.
typedef struct {
    u16 unk0; // 0x00
    u16 height; // 0x02
    u16 width; // 0x04
    u16 depth; // 0x06
    u16 scale; // 0x08
    u8 defaultAnimation; // 0x0A
    u8 padB; // 0x0B
    u16 flags; // 0x0C
    u8 numTrails; // 0x0E
    u8 padF; // 0x0F
    u8 numTextures; // 0x10
    u8 pad11; // 0x11
    u8 numCloths; // 0x12
    u8 pad13; // 0x13
} ModelResource; // Size: 0x14

void LibGearAllocateTrails(Model* pModel);
void LibGearInitializeCloth(LibGearCloth* pCloth, u16* pCur, s32 gravityBase, s32 scale, s16 offsetX, s16 offsetY, s16 offsetZ, s32 numSpheres, s16 texX, s16 texY, s16 uWidth, s16 vHeight, s16 clutX, s16 clutY, u8 red0, u8 green0, u8 blue0, u8 red1, u8 green1, u8 blue1);

// The heap copy of the model file being created, and the mesh slot it takes
extern ModelFileHeader* g_LibGearModelFile;
extern s32 g_LibGearMeshSlot;

// Builds a gear model from its archive entry into g_LibGearModels[modelIndex]. offsetX..offsetW
// shift the material records' texture coordinates; pPosition, when given, places the root joint.
void LibGearCreateModel(s32 modelSlot, u16 flags, ModelSource* pSource, ModelArchive* pArchive, s16 texX, s16 texY, s16 clutX, s16 clutY, SVECTOR* pPosition) {
    Model* pModel;
    ModelResource* pResource;
    ModelFileHeader* pModelFile;
    ResolvedArchive* pSoundBank;
    u32* pAnimTables;
    void* pImageData;
    u8* pModelStart;
    ModelJointEntry* pJointEntries;
    u32* pWadTable;
    u16* pCur;
    s32 pPool;
    LibGearCloth* pCloth;
    s32 size;
    s32 i;
    s32 j;
    s32 numSpheres;
    u16 resourceFlags;

    HeapChangeCurrentUser(HEAP_USER_MASA, HEAP_CONTENT_NULL);

    if (modelSlot >= MAX_MODELS || g_LibGearModels[modelSlot] != NULL) {
        return;
    }

    pModel = HeapAlloc(sizeof(Model), 0x0);

    if (!(flags & LIBGEAR_CREATE_SHARED_MESH)) {
        ResolveArchiveEntryPointers(pArchive);
        ResolveArchiveEntryPointers(pArchive->pWadTable);
    }

    pModel->hasSedsEntry = 0;
    pModel->hasSedsEntry2 = 0;

    if (!(flags & LIBGEAR_CREATE_NO_SOUND)) {
        ResolveArchiveEntryPointers(pSource);
        ResolveArchiveEntryPointers(pSource->pSoundBank);
        pAnimTables = pSource->pAnimTables;
        ResolveArchiveEntryPointers(pAnimTables);
        ResolveArchiveEntryPointers((void*)pAnimTables[1]);
        pSoundBank = pSource->pSoundBank;
        if (pSoundBank->entries[2] != pSoundBank->entries[1]) {
            if (SoundFindSedsEntry(pSoundBank->entries[1], 0) == 0) {
                SoundAddSedsEntry(pSoundBank->entries[1]);
                pModel->hasSedsEntry = 1;
            }
        }
    }

    pWadTable = pArchive->pWadTable;
    pCur = (u16*)pWadTable[1];
    pImageData = pArchive->pImageData;
    pModelStart = (u8*)pArchive->pModelFile;
    pJointEntries = pArchive->pJointEntries;
    size = (u8*)pJointEntries - pModelStart;
    g_LibGearModels[modelSlot] = pModel;

    pModel->height = ((ModelResource*)pCur)->height;
    pModel->width = ((ModelResource*)pCur)->width;
    pModel->depth = ((ModelResource*)pCur)->depth;
    pModel->defaultAnimation = ((ModelResource*)pCur)->defaultAnimation;
    resourceFlags = ((ModelResource*)pCur)->flags;
    pModel->flags = resourceFlags;
    if (resourceFlags & LIBGEAR_RESOURCE_ENV_MAP) {
        ModelSetEnvMapUvTransform(2, 2, 0x40, 0x40);
    }

    if (!(flags & LIBGEAR_CREATE_SHARED_MESH)) {
        if (flags & LIBGEAR_CREATE_NO_ANIMATION) {
            i = 0;
        } else {
            i = 1;
            if (pModel->flags & LIBGEAR_RESOURCE_KEEP_TEXTURE_COORDS) {
                i = 0;
            }
        }
        ModelLoadImageList(pImageData, i, texX, texY, i, clutX, clutY);

        g_LibGearModelFile = HeapAlloc(size, 1);
        memcpy(g_LibGearModelFile, pModelStart, size);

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

    if (!(flags & LIBGEAR_CREATE_NO_ANIMATION)) {
        if (pModel->flags & LIBGEAR_RESOURCE_KEEP_TEXTURE_COORDS) {
            pModel->pSkeleton = LibGearInitializeSkeleton(pModel->pMesh, pJointEntries, 2, 0, 0, 0, 0, 0);
        } else {
            pModel->pSkeleton = LibGearInitializeSkeleton(pModel->pMesh, pJointEntries, 2, 1, (s16)texX, (s16)texY, (s16)clutX, (s16)clutY);
        }
    } else {
        pModel->pSkeleton = LibGearInitializeSkeleton(pModel->pMesh, pJointEntries, 0, 0, 0, 0, 0, 0);
    }

    if (pPosition != NULL) {
        pModel->pSkeleton->translation.x = pPosition->vx;
        pModel->pSkeleton->translation.y = pPosition->vy;
        pModel->pSkeleton->translation.z = pPosition->vz;
    }

    if (!(flags & LIBGEAR_CREATE_SHARED_MESH)) {
        pModel->textureOffsetX = texX;
        pModel->textureOffsetY = texY;
        pModel->clutOffsetX = clutX;
        pModel->clutOffsetY = clutY;
    } else {
        pModel->textureOffsetX = -1;
    }

    if (!(flags & LIBGEAR_CREATE_NO_SOUND) && !(flags & LIBGEAR_CREATE_DROP_SOURCE)) {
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
    pModel->numTrails = ((ModelResource*)pCur)->numTrails;
    LibGearAllocateTrails(pModel);
    pModel->numTextures = ((ModelResource*)pCur)->numTextures;

    if (pModel->numTextures != 0) {
        pModel->pTextures = HeapAlloc(pModel->numTextures * sizeof(LibGearTextureAnimation), 0x0);
        for (i = 0; i < pModel->numTextures; i++) {
            pModel->pTextures[i].isLoaded = 0;
            pModel->pTextures[i].pPixels = NULL;
            pModel->pTextures[i].pStartPixels = NULL;
            pModel->pTextures[i].pResultPixels = NULL;
        }
    }

    pModel->numCloths = ((ModelResource*)pCur)->numCloths;

    if (pModel->numCloths != 0) {
        pCur += 10;
        pModel->pCloths = HeapAlloc(pModel->numCloths * sizeof(LibGearCloth), 0x0);

        pCloth = pModel->pCloths;
        i = 0;
        while (i < pModel->numCloths) {
            numSpheres = (s16)pCur[0x11];
            pCloth->jointIndex = *pCur++;

            LibGearInitializeCloth(
                pCloth,
                (void*)pWadTable[i + 2],
                *(s16*)pCur++,
                *(s16*)pCur++,
                *(s16*)pCur++,
                *(s16*)pCur++,
                *(s16*)pCur++,
                numSpheres,
                (s16)(texX + *pCur++),
                (s16)(texY + *pCur++),
                *(s16*)pCur++,
                *(s16*)pCur++,
                (s16)(clutX + *pCur++),
                (s16)clutY,
                *(u8*)pCur++,
                *(u8*)pCur++,
                *(u8*)pCur++,
                *(u8*)pCur++,
                *(u8*)pCur++,
                *(u8*)pCur
            );
            pCur += 2;

            for (j = 0; j < numSpheres; j++) {
                pCloth->pSpheres[j].vector.pad = *pCur++;
                pCloth->pSpheres[j].radius = *pCur++;
                pCloth->pSpheres[j].vector.vx = *pCur++;
                pCloth->pSpheres[j].vector.vy = *pCur++;
                pCloth->pSpheres[j].vector.vz = *pCur++;
            }
            i++;
            pCloth++;
        }
    }

    pModel->modelSlot = modelSlot;
    pModel->unk22[0] = 0;
    pModel->doUpdate = 1;

    if (!(flags & LIBGEAR_CREATE_NO_ANIMATION)) {
        pPool = (s32)&g_LibGearJointObjectPool;
        pAnimTables = pSource->pAnimTables;
        pModel->pSoundBank1 = pSource->pSoundBank;
        LibGearResetModelScriptState(pModel, pPool, (u32)&pAnimTables[2], pAnimTables[1]);
        LibGearStartOrQueueAnimation(pModel, pModel, pPool, 0);
    }

    if (!(flags & LIBGEAR_CREATE_KEEP_MODEL_FILE)) {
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



















void LibGearRenderFrame(MATRIX* pViewMatrix, MATRIX* pLightMatrix, u_long* pOT, s32 packetIndex, s32 frameSkip) {
    int i;
    int numSteps;
    u16 angle;
    RECT rect;

    numSteps = 0;
    g_LibGearPendingFrameCount += frameSkip + 1;
    if (g_LibGearPendingFrameCount >= LIBGEAR_PENDING_FRAME_MAX + 1) {
        g_LibGearPendingFrameCount = LIBGEAR_PENDING_FRAME_MAX;
    }

    while (g_LibGearPendingFrameCount >= 2) {
        g_LibGearPendingFrameCount -= 2;
        numSteps++;
    }

    angle = g_LibGearSwingAngle + numSteps * LIBGEAR_SWING_ANGLE_STEP;
    g_LibGearSwingAngle = angle;
    g_LibGearSwingScale = (rsin((s16)angle) + 0x1000) / 800 + 4;

    for (i = 0; i < MAX_MODELS; i++) {
        if (g_LibGearModels[i] != NULL) {
            g_LibGearModels[i]->prevPosX = g_LibGearModels[i]->pSkeleton->translation.x;
            g_LibGearModels[i]->prevPosY = g_LibGearModels[i]->pSkeleton->translation.y;
            g_LibGearModels[i]->prevPosZ = g_LibGearModels[i]->pSkeleton->translation.z;
            LibGearStepModelAnimation(g_LibGearModels[i], (s32)&g_LibGearJointObjectPool, numSteps, packetIndex, 1);
        }
    }

    for (i = 0; i < MAX_MODELS; i++) {
        if (g_LibGearModels[i] != NULL && g_LibGearModels[i]->parentModelSlot < LIBGEAR_MODEL_SLOT_NONE) {
            LibGearUpdateModelAttachment(g_LibGearModels[i]);
        }
    }

    LibGearTransformLights(g_LibGearModels);
    SetColorMatrix(g_LibGearColorMatrix);

    for (i = 0; i < MAX_MODELS; i++) {
        if (g_LibGearModels[i] != NULL) {
            g_LibGearModels[i]->posDeltaX = g_LibGearModels[i]->prevPosX - g_LibGearModels[i]->pSkeleton->translation.x;
            g_LibGearModels[i]->posDeltaY = g_LibGearModels[i]->prevPosY - g_LibGearModels[i]->pSkeleton->translation.y;
            g_LibGearModels[i]->posDeltaZ = g_LibGearModels[i]->prevPosZ - g_LibGearModels[i]->pSkeleton->translation.z;
            LibGearRenderModelWithEffects(g_LibGearModels[i], pViewMatrix, pLightMatrix, 1, 1, pOT, packetIndex);
        }
    }

    LibGearRenderTrailQuads(&g_LibGearTrailPool, pViewMatrix, numSteps, pOT, packetIndex);
}

void LibGearShutdown(void) {
    int i;

    for (i = 0; i < MAX_MODELS; i++) {
        LibGearFreeModel(i);
    }

    LibGearFreeJointObjectPool(&g_LibGearJointObjectPool);
    LibGearFreeTrailPool(&g_LibGearTrailPool);
}

// Frees every resource a model owns and clears its slot. The texture and list
// entries are arrays of LibGearTextureAnimation / LibGearCloth structs, not byte blobs.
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
        SoundRemoveSedsEntry(g_LibGearModels[modelIndex]->pSoundBank1->entries[1]);
    }

    if (g_LibGearModels[modelIndex]->pModelSource != NULL) {
        HeapFree(g_LibGearModels[modelIndex]->pModelSource);
    }

    if ((u32)(modelIndex - MAX_MODEL_MESHES) >= MAX_MODELS - MAX_MODEL_MESHES) {
        if (g_LibGearModels[modelIndex]->pSkeleton != NULL) {
            LibGearJointObjectPool* pPool = &g_LibGearJointObjectPool;

            LibGearReleaseSkeletonObjects(pPool, g_LibGearModels[modelIndex]->pSkeleton);
            LibGearReleaseSkeletonObjectsByType(pPool, g_LibGearModels[modelIndex]->pSkeleton, LIBGEAR_JOINT_OBJECT_TYPE_NONE);
            LibGearFreeModelSkeleton(g_LibGearModels[modelIndex]->pSkeleton);
            g_LibGearModels[modelIndex]->pMesh = NULL;
            g_LibGearModels[modelIndex]->pSkeleton = NULL;
        }
    } else {
        if (g_LibGearModels[modelIndex]->pSkeleton != NULL) {
            LibGearJointObjectPool* pPool = &g_LibGearJointObjectPool;

            LibGearReleaseSkeletonObjects(pPool, g_LibGearModels[modelIndex]->pSkeleton);
            LibGearReleaseSkeletonObjectsByType(pPool, g_LibGearModels[modelIndex]->pSkeleton, LIBGEAR_JOINT_OBJECT_TYPE_NONE);
            HeapFree(g_LibGearModels[modelIndex]->pSkeleton);
        }
    }

    if (g_LibGearModels[modelIndex]->numTrails != 0) {
        HeapFree(g_LibGearModels[modelIndex]->pTrails);
    }

    if (g_LibGearModels[modelIndex]->numTextures != 0) {
        for (i = 0; i < g_LibGearModels[modelIndex]->numTextures; i++) {
            LibGearFreeTextureAnimation(&g_LibGearModels[modelIndex]->pTextures[i]);
        }
        HeapFree(g_LibGearModels[modelIndex]->pTextures);
    }

    if (g_LibGearModels[modelIndex]->numCloths != 0) {
        for (i = 0; i < g_LibGearModels[modelIndex]->numCloths; i++) {
            LibGearFreeCloth(&g_LibGearModels[modelIndex]->pCloths[i]);
        }
        HeapFree(g_LibGearModels[modelIndex]->pCloths);
    }

    HeapFree(g_LibGearModels[modelIndex]);
    g_LibGearModels[modelIndex] = NULL;
}

void LibGearSetModelAnimation(u16 modelIndex, u16 bits, s32 animId) {
    Model* pModel = g_LibGearModels[modelIndex];

    g_LibGearCurrentModelIndex = modelIndex;
    g_LibGearModelBitMask = bits;
    pModel->unk35 = 0;

    if (g_LibGearModels[modelIndex] != NULL) {
        LibGearStartOrQueueAnimation(g_LibGearModels[modelIndex], g_LibGearModels[modelIndex], (s32)&g_LibGearJointObjectPool, animId);
    }
}

void LibGearSetModelAnimationFrom(s32 pSource, u16 modelSlot, u16 bits, s32 animId) {
    g_LibGearCurrentModelIndex = modelSlot;
    g_LibGearModelBitMask = bits;
    g_LibGearModels[modelSlot]->unk35 = 0;

    if (g_LibGearModels[modelSlot] != NULL) {
        if (modelSlot != LibGearGetFirstModelIndex()) {
            LibGearStartOrQueueAnimation(g_LibGearModels[modelSlot], (Model *)pSource, (s32)&g_LibGearJointObjectPool, animId);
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

int LibGearGetModelRadius(int modelIndex) {
    int size;
    int jointScale;
    int result = 0;

    if (g_LibGearModels[modelIndex] != NULL) {
        if (g_LibGearModels[modelIndex]->flags & LIBGEAR_MODEL_FLAG_USE_WIDTH) {
            jointScale = g_LibGearModels[modelIndex]->pSkeleton->scale.vx;
            size = g_LibGearModels[modelIndex]->width;
        } else {
            jointScale = g_LibGearModels[modelIndex]->pSkeleton->scale.vz;
            size = g_LibGearModels[modelIndex]->depth;
        }

        result = size * ((g_LibGearModels[modelIndex]->scale * jointScale) >> 0xC) >> 0xC;
    }

    return result;
}

void LibGearAllocateTrails(Model* pModel) {
    int i;
    LibGearTrail* pEntries;

    if (pModel->numTrails) {
        pEntries = HeapAlloc(pModel->numTrails * sizeof(LibGearTrail), 0x0);
        for (i = 0; i < pModel->numTrails; i++) {
            pEntries[i].jointIndex = LIBGEAR_TRAIL_JOINT_NONE;
            pEntries[i].pQuad = 0;
        }
        pModel->pTrails = pEntries;
    }
}
