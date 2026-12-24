#ifndef __LIBGEAR_MAIN_H__
#define __LIBGEAR_MAIN_H__

#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "system/archive.h"
#include "system/math.h"
#include "system/model.h"

// Sentinel values for the fields below that carry a state rather than a quantity
#define LIBGEAR_TRAIL_QUAD_AGE_FREE (-1)        // LibGearTrailQuad::age: the slot is free
#define LIBGEAR_TRAIL_JOINT_NONE (-1) // LibGearTrail::jointIndex: the entry is free
#define LIBGEAR_SCRIPT_FRAME_STOPPED (-1)   // Model::frame: nothing to run
// LibGearJointObject::opcode, the value LibGearSetJointRotation / LibGearTurnJointToPoint queue
#define LIBGEAR_JOINT_OPCODE_INTERPOLATE 3
#define LIBGEAR_JOINT_OPCODE_MOVE_BASE 7
// ModelJoint::doRender / LibGearSetJointVisibility's other bits
#define LIBGEAR_JOINT_FLAG_RENDER 0x1
#define LIBGEAR_JOINT_FLAG_ADD 0x20    // add to the joint's value instead of setting it
#define LIBGEAR_JOINT_FLAG_RECURSE 0x80 // apply to the joint's children too

// Queued joint object (LibGearAllocJointObject); defined with the pool below
struct _LibGearJointObject;
typedef struct _LibGearJointObject LibGearJointObject;

// Psy-Q angles wrap at LIBGEAR_ANGLE_FULL_TURN, so this offset into rsin/rcos is a quarter turn
#define LIBGEAR_QUARTER_TURN 0x400
// A turn and its half: a difference of two angles is masked to a turn and folded into -half..+half
#define LIBGEAR_ANGLE_MASK 0xFFF
#define LIBGEAR_ANGLE_HALF_TURN 0x800
#define LIBGEAR_ANGLE_FULL_TURN 0x1000

struct _ModelJoint;
typedef struct _ModelJoint ModelJoint;
struct _ModelJoint {
    /* 0x00 */ ModelJoint* pParent;
    /* 0x04 */ u_char doTransform;
    /* 0x05 */ u_char doRotate;
    /* 0x06 */ u_char useRotOrderYXZ;
    /* 0x07 */ u_char doRender; // non-zero: the joint's packets are drawn (LibGearSetJointVisibility's bit 0)
    /* 0x08 */ u_short partIndex;
    /* 0x0A */ u_short jointCountOrIndex; // the root holds the joint count, every other joint its own index
    /* 0x0c */ MATRIX localTransform;

    // Global transform matrix, where we've taken into account the
    // local transform matrices of the parent joints
    /* 0x2c */ MATRIX globalTransform;

    // Local transform matrix is computed based on these values
    /* 0x4C */ SVECTOR scale;
    /* 0x54 */ SVECTOR rotation;
    /* 0x5C */ LVEC3 translation;
    
    /* 0x68 */ void* pModelPacketBuffer;
    /* 0x6c */ void* pCurModelPacket;

    // Queued joint objects (LibGearAllocJointObject) that interpolate this
    // joint, one per transform channel; NULL = none queued
    /* 0x70 */ LibGearJointObject* pRotationObject;
    /* 0x74 */ LibGearJointObject* pTranslationObject;
    /* 0x78 */ LibGearJointObject* pScaleObject;
}; // Size: 0x7C

// Joint entry
typedef struct {
    /* 0x0 */ u_short partIndex;
    /* 0x2 */ u_short parentIndex;
} ModelJointEntry; // Size: 0x4

typedef struct {
    // Four SVECTORs, which the GTE loads as they are: it ignores the fourth halfword of
    // each, and three of those hold the quad's own state.
    /* 0x0  */ u_short x0;
    /* 0x2  */ u_short y0;
    /* 0x4  */ u_short z0;
    /* 0x6  */ u16 pad6; // read and written by nothing

    /* 0x8  */ u_short x1;
    /* 0xA  */ u_short y1;
    /* 0xC  */ u_short z1;
    /* 0xE  */ short is3D; // 0: x0..x3/y0..y3 are screen coordinates, otherwise 3D points to project
    
    /* 0x10 */ u_short x2;
    /* 0x12 */ u_short y2;
    /* 0x14 */ u_short z2;
    /* 0x16 */ short age; // frames survived, -1 = free entry
    
    /* 0x18 */ u_short x3;
    /* 0x1A */ u_short y3;
    /* 0x1C */ u_short z3;
    /* 0x1E */ short lifetime; // freed once age reaches it
    
    /* 0x20 */ u_short red;
    /* 0x22 */ u_short green;
    /* 0x24 */ u_short blue;
    /* 0x26 */ short redDelta;
    /* 0x28 */ short greenDelta;
    /* 0x2A */ short blueDelta;
    /* 0x2C */ POLY_FT4 polys[2];
} LibGearTrailQuad; // Size: 0x7C

typedef struct {
    /* 0x0 */ LibGearTrailQuad* pQuads;
    /* 0x4 */ short capacity;
    /* 0x6 */ short curIndex;
} LibGearTrailPool;

// LibGearJointObject::type of a joint object with no queued command: LibGearReleaseSkeletonObjects
// releases a component only when its type is not this, and LibGearFreeModel's by-type
// sweep passes it.
#define LIBGEAR_JOINT_OBJECT_TYPE_NONE 0xFF

/* Unknown list */
struct _LibGearJointObject {
    /* 0x0  */ u8 inUse;
    /* 0x1  */ u8 loops; // non-zero: the object restarts when its interpolation ends instead of being released
    /* 0x2  */ u8 opcode; // command code plus 3 (plus 7 for a move); the joint update dispatches on it & 0xF
    /* 0x3  */ u8 objectType;
    /* 0x4  */ s16 startX; // the component's value when the interpolation was queued
    /* 0x6  */ s16 startY;
    /* 0x8  */ s16 startZ;
    /* 0xA  */ s16 targetX; // where the interpolation ends, or the per-step delta
    /* 0xC  */ s16 targetY;
    /* 0xE  */ s16 targetZ;
    /* 0x10 */ s16 curFrame; // counted up to endFrame by the joint update
    /* 0x12 */ s16 endFrame; // frame the interpolation runs to
}; // Size: 0x14

// LibGearJointObject::opcode & this mask is the command the joint update dispatches on
#define LIBGEAR_JOINT_OPCODE_MASK 0xF
// LibGearJointObject::opcode below the interpolation walks a byte script through the value at 0x4
#define LIBGEAR_JOINT_OBJECT_SET 0
#define LIBGEAR_JOINT_OBJECT_RELATIVE 1
#define LIBGEAR_JOINT_OBJECT_ADD 2
// ...and from the interpolation up interpolates that value
#define LIBGEAR_JOINT_OBJECT_STEP 4
#define LIBGEAR_JOINT_OBJECT_ACCUMULATE 5

// LibGearJointObject::opcode bits that say the command leaves that channel alone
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

// LibGearJointObject::curFrame stops accumulating before it reaches this
#define LIBGEAR_JOINT_FRAME_ACCUMULATE_MAX 0x7D00

// A joint's queued object (LibGearJointObject) as the joint update reads it. Bytes 0x4..0xE are a
// byte script while opcode & 0xF is below LIBGEAR_JOINT_OBJECT_STEP and an
// interpolation from LIBGEAR_JOINT_OPCODE_INTERPOLATE up, so they share one
// union: the script holds its start and its cursor, the interpolation its start
// and target values.
typedef struct {
    /* 0x0 */ u8* pScript;
    /* 0x4 */ u8* pCursor;
} JointObjectScript;
typedef struct {
    /* 0x0 */ s16 startX;
    /* 0x2 */ s16 startY;
    /* 0x4 */ s16 startZ;
    /* 0x6 */ s16 targetX;
    /* 0x8 */ s16 targetY;
    /* 0xA */ s16 targetZ;
} JointObjectLerp;
typedef union {
    JointObjectScript script;
    JointObjectLerp lerp;
} JointObjectValue;
typedef struct {
    /* 0x0  */ u8 inUse;
    /* 0x1  */ u8 loops;
    /* 0x2  */ u8 opcode;
    /* 0x3  */ u8 objectType;
    /* 0x4  */ JointObjectValue value;
    /* 0x10 */ s16 curFrame;
    /* 0x12 */ s16 endFrame;
} JointObject; // Size: 0x14

typedef struct {
    /* 0x0 */ LibGearJointObject* pObjects;
    /* 0x4 */ u16 freeIndex; // lowest index that may be free; the alloc scan starts here
    /* 0x6 */ u16 numObjects;
} LibGearJointObjectPool;
/* -------------- */

typedef struct {
    /* 0x0 */ ModelPart** pParts;
    /* 0x4 */ u_int numParts;
} ModelMesh; // Size: 0x8



// A light carried by a model joint: offsetX/Y/Z is rotated into x0/y0/z0
typedef struct {
    /* 0x0  */ u_short x0;
    /* 0x2  */ u_short y0;
    /* 0x4  */ u_short z0;
    /* 0x6  */ s16 strength; // 0 = the light is off
    /* 0x8  */ u_short offsetX;
    /* 0xA  */ u_short offsetY;
    /* 0xC  */ u_short offsetZ;
    /* 0xE  */ s16 padE;
    /* 0x10 */ s16 modelSlot;
    /* 0x12 */ s16 jointIndex;
} LibGearLight; // Size: 0x14

// Per-model texture upload state, Model::pTextures entries.
struct _LibGearTextureAnimation;
typedef struct _LibGearTextureAnimation {
    /* 0x0  */ struct _LibGearTextureAnimation* pTarget; // a second region the result is copied over, or NULL
    /* 0x4  */ u16* pPixels; // the region's own pixels: what a fade or blend reads, and what the upload writes back
    /* 0x8  */ u16* pStartPixels; // the colours a blend starts from; the fourth argument of GfxBlendPalette
    /* 0xC  */ u16* pResultPixels; // where a fade or blend writes: the third argument of GfxFadePalette/80026FE8, and what LoadImage uploads
    /* 0x10 */ u8 mode; // 0/1 raw copy, 4 fade, 5 blend
    /* 0x11 */ u8 isDirty; // set on the target once a copy has written into its pixels
    /* 0x12 */ s16 pixelCount; // pixels the upload writes; the GPF helpers loop this many times
    /* 0x14 */ u16 angle; // advanced by angleStep per frame, first argument of pInterpolate
    /* 0x16 */ u16 angleStep;
    /* 0x18 */ u16 prevFrame; // the interpolated frame last applied; the same value again skips the upload
    /* 0x1A */ u16 isLoaded; // buffers below are held; cleared by LibGearFreeTextureAnimation
    /* 0x1C */ s16* pRows; // region rows of 3 pixels, indexed by rect.y + row
    /* 0x20 */ s16 divisor; // second argument of pInterpolate
    /* 0x22 */ s16 offset; // third argument of pInterpolate
    /* 0x24 */ s16 (*pInterpolate)(u_short frame, s16 x, s16 y); // maps angle to the blend value; called with (angle, divisor, offset)
    /* 0x28 */ RECT rect;
} LibGearTextureAnimation; // Size: 0x30

// Point record a LibGearCloth::pPoints entry addresses (stride 0x18); the cloth loop
// of LibGearRenderFrame writes the projected x/y/z into the first of each column and
// LibGearUpdateAndDrawCloth places the rest of the column from it.
typedef struct {
    /* 0x0  */ s16 linkLength; // the next point of the column is placed this far along the normalised direction; 0 ends the column
    /* 0x2  */ s16 gravity; // added to the direction's y before it is normalised; the builder stores a base from the resource plus one byte per point
    /* 0x4  */ s16 x;
    /* 0x6  */ s16 y;
    /* 0x8  */ s16 z;
    /* 0xA  */ s16 numNormals; // faces summed into nx/ny/nz
    /* 0xC  */ s32 nx; // vertex normal
    /* 0x10 */ s32 ny;
    /* 0x14 */ s32 nz;
} LibGearClothPoint; // Size: 0x18

// One textured cloth triangle LibGearInitializeCloth builds (stride 0x58): the indices of its three
// points in LibGearCloth::pPoints[0], then one Gouraud triangle per display buffer.
typedef struct {
    /* 0x0 */ s16 pointIndex0;
    /* 0x2 */ s16 pointIndex1;
    /* 0x4 */ s16 pointIndex2;
    /* 0x6 */ s16 pad6;
    /* 0x8 */ POLY_GT3 polys[2];
} LibGearClothTriangle; // Size: 0x58

// One sphere the cloth is kept out of (stride 0x10): the source SVECTOR,
// whose pad slot holds the joint the section rides, then the projected x/y/z.
typedef struct {
    /* 0x0 */ SVECTOR vector;
    /* 0x8 */ s16 x;
    /* 0xA */ s16 y;
    /* 0xC */ s16 z;
    /* 0xE */ s16 radius; // LibGearUpdateAndDrawCloth pushes cloth points out to radius * scale >> 12 from x/y/z; read from the resource
} LibGearClothSphere; // Size: 0x10

// Hanging cloth, Model::pCloths entries
typedef struct {
    /* 0x0  */ s16 jointIndex; // negative: the entry is free
    /* 0x2  */ s16 pad2;
    /* 0x4  */ s16 numVectors; // SVECTORs pVectors holds
    /* 0x6  */ s16 numTriangles; // records pTriangles holds, and the outer loop count of LibGearUpdateAndDrawCloth
    /* 0x8  */ s16 numPoints; // point records pPoints[0] holds; the count its smoothing loops run to
    /* 0xA  */ s16 numSpheres; // sections pSpheres holds
    // Two RGB colours; LibGearUpdateAndDrawCloth feeds one of them to NCCS as the light colour
    /* 0xC  */ u8 red0;
    /* 0xD  */ u8 green0;
    /* 0xE  */ u8 blue0;
    /* 0xF  */ u8 red1;
    /* 0x10 */ u8 green1;
    /* 0x11 */ u8 blue1;
    /* 0x12 */ u8 pad12[0x2];
    /* 0x14 */ SVECTOR* pVectors;
    /* 0x18 */ LibGearClothSphere* pSpheres;
    /* 0x1C */ LibGearClothPoint** pPoints;
    /* 0x20 */ LibGearClothTriangle* pTriangles; // numTriangles of them
} LibGearCloth; // Size: 0x24

typedef struct {
    /* 0x0  */ s16 jointIndex; // joint whose matrix projects the two sources; negative = free
    /* 0x2  */ u8 is3D; // non-zero: the sources are projected in 3D and pass through the GTE
    /* 0x3  */ u8 isSemiTrans; // handed to LibGearAllocTrailQuad
    /* 0x4  */ LibGearTrailPool* pQuadPool; // where the quad below is allocated from
    /* 0x8  */ LibGearTrailQuad* pQuad; // the quad this entry drives; NULL = none allocated yet
    /* 0xC  */ SVECTOR sourceA; // the two points the joint's matrix projects
    /* 0x14 */ SVECTOR sourceB;
    /* 0x1C */ DVECTOR screenA[8]; // where sourceA projects at each step slot; with is3D, two VECTORs instead
    /* 0x3C */ DVECTOR screenB[8];
    /* 0x5C */ s16 slot; // the quad the next projection writes; counts down and wraps at 8
    /* 0x5E */ s16 age; // frames drawn; 0 after the wrap retires the entry
    /* 0x60 */ s16 numFrames; // age the entry is driven to before it takes another quad
    /* 0x62 */ s16 lifetime; // copied into the quad
    /* 0x64 */ s16 red;
    /* 0x66 */ s16 green;
    /* 0x68 */ s16 blue;
    /* 0x6A */ s16 redDelta;
    /* 0x6C */ s16 greenDelta;
    /* 0x6E */ s16 blueDelta;
} LibGearTrail; // Size: 0x70

// Entry of a per-model pointer list (Model::unk14 / Model::unk18)
typedef struct {
    /* 0x0  */ u8 unk0[0x2];
    /* 0x2  */ u16 frameCount; // frames the script runs before it restarts
    /* 0x4  */ u8 unk4[0xC];
    /* 0x10 */ s16 moveDistance; // distance the animation covers per frame at scale 4096; LibGearRunModelScript multiplies it into Model::moveDistance
    /* 0x12 */ u16 numCommands; // commands the script holds
    /* 0x14 */ u32 dataOffset; // offset from the start of this entry
} LibGearAnimation; // Size: 0x18

// Animation ids below LIBGEAR_ANIM_ID_HIGH_BASE are in Model::pEntryTableLow
// (indexed id + 1), and from it up in pEntryTableHigh (indexed id - 0x3F)
#define LIBGEAR_ANIM_ID_HIGH_BASE 0x40
#define LIBGEAR_ANIM_ID_HIGH_INDEX_OFFSET (LIBGEAR_ANIM_ID_HIGH_BASE - 1)

// From this id up it is Model::defaultAnimation that names the animation
#define LIBGEAR_ANIM_ID_DEFAULT_BASE 0xFE

// Animation ids below this one index Model::pScriptTable directly; from it up they come from
// the secondary wad, at index id - LIBGEAR_ANIM_WAD_INDEX_OFFSET
#define LIBGEAR_ANIM_ID_WAD_BASE 0x50
#define LIBGEAR_ANIM_WAD_INDEX_OFFSET 0x4E

// Animations a model can have waiting
#define LIBGEAR_MODEL_COMMAND_QUEUE_LENGTH 4
// Model::commandCount with the queue full: another animation replaces the last one queued
#define LIBGEAR_MODEL_COMMAND_COUNT_MAX (LIBGEAR_MODEL_COMMAND_QUEUE_LENGTH + 1)

// Model::defaultAnimation: low 7 bits index the entry tables, bit 7 is a flag
#define LIBGEAR_DEFAULT_ANIM_ID_MASK 0x7F
#define LIBGEAR_DEFAULT_ANIM_FLAG 0x80

typedef struct {
    /* 0x0   */ ModelMesh* pMesh;
    /* 0x4   */ ModelJoint* pSkeleton; // Array of joints
    /* 0x8   */ u32* pScriptTable; // address of the entry table a queued animation id indexes
    /* 0xC   */ ResolvedArchive* pSecondaryWad; // the archive whose entries[0] is the table of animation values for ids from 0x50 up, indexed id - 0x4E
    /* 0x10  */ u32 pScript; // the table entry that id selects
    /* 0x14  */ LibGearAnimation** pEntryTableLow; // entries for animation ids below 0x40 (indexed id + 1)
    /* 0x18  */ LibGearAnimation** pEntryTableHigh; // and from 0x40 up (indexed id - 0x3F)
    /* 0x1C  */ s16 scale;
    /* 0x1E  */ s16 groundTriangleIndex; // the ground search's last hit, handed back to it as the next hint; -1 = none, which is what LibGearResetModelScriptState stores
    /* 0x20  */ u8 modelSlot; // this model's index in g_LibGearModels
    /* 0x21  */ u8 linkedModelSlot; // the g_LibGearModels slot targetModelSlot 0xFC resolves to
    /* 0x22  */ u8 unk22[0x1];
    /* 0x23  */ u8 isModelLoading; // non-zero while the model file's archive load is in flight; LibGearStartOrQueueAnimation clears it
    /* 0x24  */ s16 height;
    /* 0x26  */ s16 width;
    /* 0x28  */ s16 depth;
    /* 0x2A  */ u8 defaultAnimation; // the entry animation ids 0xFE and 0xFF stand for: low 7 bits index the entry tables, bit 7 is a flag
    /* 0x2B  */ u8 commandCount; // 0: an animation starts at once; script op 0x5B sets 1 to have them queued, and each one queued adds 1
    /* 0x2C  */ u8 queuedModelSlots[LIBGEAR_MODEL_COMMAND_QUEUE_LENGTH]; // g_LibGearModels slot whose script table the queued animation is from
    /* 0x30  */ u8 queuedAnimIds[LIBGEAR_MODEL_COMMAND_QUEUE_LENGTH];
    /* 0x34  */ u8 doUpdate; // gates the per-frame animation update and the drawing; inherited from the parent model
    /* 0x35  */ u8 unk35;
    /* 0x36  */ u8 skipGroundSnap; // non-zero: LibGearApplyGroundHeight leaves the root joint's y alone
    /* 0x37  */ u8 useScaledMatrices; // non-zero: the step uses LibGearComputeScaledJointMatrices
    /* 0x38  */ u8 isBusy; // set to a script opcode's operand bit; the opcode after it waits until the source model's copy matches
    /* 0x39  */ u8 depthShade; // written every frame from the model's OT depth (0x6B - otz / 8)
    /* 0x3A  */ s16 animationBitMask; // g_LibGearModelBitMask the current animation was started with; -1 = none
    /* 0x3C  */ u16 objectType; // joint objects whose type matches it set a bit of the step result
    /* 0x3E  */ u16 swingOffsetY; // vy of the swing offset LibGearRenderFrame displaces every cloth point by; set by a script opcode
    /* 0x40  */ s16 frameTimer; // the wait opcode's frame counter: advanced by the frame count, reset at the operand
    /* 0x42  */ u16 repeatCount; // the repeat opcode's counter: advanced per entry, reset at the operand
    /* 0x44  */ u16 waitTimer; // frames elapsed of the wait that resumes at pWaitScript
    /* 0x46  */ u16 waitFrames; // that wait's length
    /* 0x48  */ s16 arrivalDistance; // pArrivalScript resumes once LibGearGetModelDistance is within it
    /* 0x4A  */ u16 flags;
    /* 0x4C  */ u32 pArrivalScript; // script offset resumed when the model is within arrivalDistance
    /* 0x50  */ u32 pWaitScript; // script offset resumed once waitTimer reaches waitFrames
    /* 0x54  */ u32 pGroundScript; // script offset resumed when the root joint rises above ground
    /* 0x58  */ s16 targetModelSlot; // g_LibGearModels slot whose transform places the movement target; 0xFF..0xFA pick it indirectly, 1..0x7F is slot + 1
    /* 0x5A  */ s16 targetJointIndex; // joint of the model targetModelSlot selects, whose transform places the movement target
    /* 0x5C  */ u8 parentModelSlot; // g_LibGearModels slot whose transform this one inherits; 0xFF = none
    /* 0x5D  */ u8 isAttached;
    /* 0x5E  */ s16 parentJointIndex;
    /* 0x60  */ s16 groundY; // the ground height under the model: where its shadow is placed
    /* 0x62  */ u8 hasSedsEntry; // a SEDS entry is open for this model; LibGearFreeModel removes it
    /* 0x63  */ u8 hasSedsEntry2; // a SEDS entry is open for pSoundBank2; lib_gear only ever clears it
    /* 0x64  */ u16 targetOffsetX; // offset in the target joint's space, rotated into targetX/Y/Z
    /* 0x66  */ u16 targetOffsetY;
    /* 0x68  */ u16 targetOffsetZ;
    /* 0x6A  */ u16 attachOffsetX;
    /* 0x6C  */ u16 attachOffsetY;
    /* 0x6E  */ u16 attachOffsetZ;
    /* 0x70  */ u16 rotOffset[3]; // added to the root joint's rotation, >>3
    /* 0x76  */ u16 rotStep[3]; // added to rotOffset every frame
    /* 0x7C  */ s16 posOffset[3]; // scaled by the root joint's scale and rotated into its translation
    /* 0x82  */ u16 posStep[3]; // added to posOffset every frame
    /* 0x88  */ s16 targetX;
    /* 0x8A  */ s16 targetY;
    /* 0x8C  */ s16 targetZ;
    /* 0x8E  */ s16 moveDistance; // distance the model covers per frame: a script opcode divides LibGearGetModelDistance by it to get a frame count, and copies it into arrivalDistance
    /* 0x90  */ s16 textureOffsetX; // added to the material records' texture x; negative = no offset
    /* 0x92  */ u16 textureOffsetY; // and to their y
    /* 0x94  */ u16 clutOffsetX; // CLUT x of the model's image; added to the blend target's x
    /* 0x96  */ u16 clutOffsetY; // and to its y
    /* 0x98  */ s16 frame; // frame of the animation script; -1 = stopped
    /* 0x9A  */ s16 frameCount; // frame the script restarts at; -1 = never
    /* 0x9C  */ s16 commandIndex; // commands of the current frame already run
    /* 0x9E  */ s16 numCommands; // commands the script holds
    /* 0xA0  */ u8* pScriptCursor; // the command being run
    /* 0xA4  */ u8* pScriptStart; // where pScriptCursor restarts each loop
    /* 0xA8  */ void* pModelFile;
    /* 0xAC  */ void* pModelSource; // the model's source record; LibGearFreeModel releases it
    /* 0xB0  */ ResolvedArchive* pSoundBank1; // the archive whose entries[1] is the SEDS file of battle sound bank 1
    /* 0xB4  */ ResolvedArchive* pSoundBank2; // and of bank 2
    /* 0xB8  */ POLY_FT4 polys[2];
    /* 0x108 */ u8 pad108[0x2];
    /* 0x10A */ u16 modelBitMask;
    /* 0x10C */ u8 numTrails;
    /* 0x10D */ u8 numCloths;
    /* 0x10E */ u8 numTextures;
    /* 0x10F */ u8 pad10F;
    /* 0x110 */ LibGearTrail* pTrails; // 0x70 sized array, numTrails entries
    /* 0x114 */ LibGearCloth* pCloths; // numCloths entries
    /* 0x118 */ LibGearTextureAnimation* pTextures; // numTextures entries
    /* 0x11C */ s32 prevPosX; // root joint translation before the step
    /* 0x120 */ s32 prevPosY;
    /* 0x124 */ s32 prevPosZ;
    /* 0x128 */ s32 posDeltaX; // prevPos - the translation after the step
    /* 0x12C */ s32 posDeltaY;
    /* 0x130 */ s32 posDeltaZ;
} Model; // Size: 0x134

// Keyframe block consumed by the joint update loops: a 0x18 byte header
// followed by per-frame (rotation, translation) s16 triples.
typedef struct {
    /* 0x0  */ u16 unk0;
    /* 0x2  */ u16 endFrame; // frame the keyframes run to
    /* 0x4  */ u16 flags; // bit 0 skips the rotation channel, bit 1 the translation channel
    /* 0x6  */ u16 type; // 0: the keyframes below are interpolated; otherwise they are applied as they are
    /* 0x8  */ u16 unk8;
    /* 0xA  */ u16 unkA;
    /* 0xC  */ u16 numRotFrames; // rotation keyframes that follow the header
    /* 0xE  */ u16 numTransFrames; // translation keyframes that follow them
    /* 0x10 */ u16 moveDistance; // the same 16 bits as LibGearAnimation::moveDistance: the animation's per-frame distance
    /* 0x12 */ u16 unk12;
    /* 0x14 */ u16 unk14;
    /* 0x16 */ u16 unk16;
    /* 0x18 */ s16 keyframes[0];
} KeyframeBlock; // Size: 0x18

#define MAX_MODEL_MESHES 8
#define MAX_MODELS 10

// The animation tables and the sound bank record a gear model is built against
typedef struct {
    /* 0x0  */ u32 unk0;
    /* 0x4  */ u32* pAnimTables; // pAnimTables[1] is the entry table, pAnimTables[2] the first wad
    /* 0x8  */ ResolvedArchive* pSoundBank;
} ModelSource; // Size: 0xC

// The archive entry a gear model is built from
typedef struct {
    /* 0x0  */ u32 unk0;
    /* 0x4  */ void* pImageData;
    /* 0x8  */ ModelFileHeader* pModelFile;
    /* 0xC  */ ModelJointEntry* pJointEntries;
    /* 0x10 */ u32* pWadTable; // [1] is the ModelResource, [i + 2] the data of cloth i
} ModelArchive; // Size: 0x14

extern ModelMesh g_LibGearMeshes[MAX_MODEL_MESHES];
extern LibGearLight g_LibGearLights[2];
extern Model* g_LibGearModels[MAX_MODELS];
extern s16* g_LibGearColorMatrix;
extern LibGearJointObjectPool g_LibGearJointObjectPool;

extern void LibGearCreateModel(s32 modelSlot, u16 flags, ModelSource* pSource, ModelArchive* pArchive, s16 texX, s16 texY, s16 clutX, s16 clutY, SVECTOR* pPosition);
extern void LibGearFreeModel(s32 modelIndex);
extern void LibGearGetJointMatrix(MATRIX* pMatrix, void* pUnused, int modelSlot, int jointIndex);
extern void LibGearInitialize(int capacity);
extern void LibGearRenderFrame(); // (MATRIX* pViewMatrix, MATRIX* pLightMatrix, u_long* pOT, s32 packetIndex, s32 frameSkip); the gear shop leaves frameSkip out
extern void LibGearSetDirectKeyframes(u32 isEnabled);
extern void LibGearSetModelAnimation(u16 modelIndex, u16 bits, s32 animId);
extern void LibGearShutdown(void);

extern LibGearJointObject* LibGearAllocJointObject(LibGearJointObjectPool* pList);
extern void* LibGearAllocTrailQuad(LibGearTrailPool* pQuadPool, short isSemiTrans);
extern void LibGearApplyGroundHeight(Model* pModel);
extern void LibGearBlendColorMatrix(LibGearTextureAnimation* pTexture, s16 scale);
extern void LibGearFadeColorMatrix(LibGearTextureAnimation* pTexture, s16 scale);
extern int LibGearFreeJointObject(LibGearJointObjectPool* pList, LibGearJointObject* pObject);
extern void LibGearFreeModelSkeleton(ModelJoint* pSkeleton);
extern void LibGearFreeTextureAnimation(LibGearTextureAnimation* pTexture);
extern void LibGearInitializeTrailQuads(LibGearTrailPool* pQuadPool);
extern void LibGearReleaseSkeletonObjects(LibGearJointObjectPool* pList, ModelJoint* pSkeleton);
extern void LibGearResetJointObjectPool(LibGearJointObjectPool* pPool);
extern void LibGearRunModelScript(Model* pModel, LibGearJointObjectPool* pPool, s32 result, s32 frames, s32 steps);
extern void LibGearSetModelAnimationFrom(s32 pSource, u16 modelSlot, u16 bits, s32 animId);
extern void LibGearStepAnimationCommands(Model* pModel, s32 pPool, s32 packetIndex);

#endif