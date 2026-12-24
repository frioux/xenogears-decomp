#ifndef _XENO_FIELD_ACTOR_H
#define _XENO_FIELD_ACTOR_H

// ActorData::soundState once the handler released the actor's sound slot: no proximity sound
#define FIELD_ACTOR_SOUND_STATE_NONE 0xFF

// ActorData::scriptFlags bits (FieldScriptSetPlayerActor, FieldScriptSetActorMovementFlag)
#define FIELD_SCRIPT_FLAG_PLAYER_ACTOR 0x4000
#define FIELD_SCRIPT_FLAG_ROTATION_LOCKED 0x8000

// Set while the player is being walked to another map; cleared again when the walk did not
// get the player there (FieldPlayerSetMapTransitionFlag, FieldScriptVMHandlerMapTransition)
#define FIELD_SCRIPT_FLAG_MAP_TRANSITION 0x80

// Further ActorData::scriptFlags bits (see ActorScriptFlags)
#define FIELD_SCRIPT_FLAG_DISABLED 0x1
// walkmesh.move: the field debug page prints these as "People", "Robo" and "Play"
#define FIELD_SCRIPT_FLAG_TYPE_PEOPLE 0x100
#define FIELD_SCRIPT_FLAG_TYPE_ROBOT 0x200
#define FIELD_SCRIPT_FLAG_TYPE_PLAYER 0x400
#define FIELD_SCRIPT_FLAG_JUMPING 0x800
#define FIELD_SCRIPT_FLAG_OFF_WALKMESH 0x10000
#define FIELD_SCRIPT_FLAG_NO_DIALOG 0x20000
#define FIELD_SCRIPT_FLAG_SCRIPT_Y_POS 0x40000
#define FIELD_SCRIPT_FLAG_AWAITING_LANDING 0x400000
#define FIELD_SCRIPT_FLAG_NO_TOUCH 0x800000
#define FIELD_SCRIPT_FLAG_ANIMATION_LOCKED 0x2000000
#define FIELD_SCRIPT_FLAG_NOT_PUSHABLE 0x10    // an actor walking into it never moves it
#define FIELD_SCRIPT_FLAG_BOX_COLLISION 0x2000 // collides as its width/zWidth box, not a circle

// ActorData::flags bits
#define ACTOR_FLAG_NO_MATERIALS_MASK 0x38     // bit 3 + N: walkmesh set N's materials are ignored
#define ACTOR_FLAG_OFFSCREEN 0x200            // set by FieldRenderActorSprites
#define ACTOR_FLAG_UPDATE_OFFSCREEN 0x400     // moves even while offscreen
#define ACTOR_FLAG_HIDDEN 0x800
#define ACTOR_FLAG_GEAR_MODEL 0x2000          // drawn as the gear model of its slot
#define ACTOR_FLAG_ANIMATION_ENDED 0x10000
#define ACTOR_FLAG_MODEL_DRIVEN_MOTION 0x20000
#define ACTOR_FLAG_TALK_NEEDS_FACING 0x40000  // the player must face it to talk
#define ACTOR_FLAG_KEEP_SPRITE_DIRECTION 0x80000 // moving does not turn the sprite
#define ACTOR_FLAG_SPRITE_HIDDEN 0x2000000 // the sprite is not drawn
#define ACTOR_FLAG_TALK_DISABLED 0x4000000

#include "psyq/libgte.h"
#include "system/model.h"
#include "system/sprite.h"
#include "field/main.h"

#define ACTOR_ID_INVALID 0xFF

// Set in a heading (ActorData::rotation) while the actor is not walking along it
#define ACTOR_HEADING_STOPPED 0x8000

// FieldActor::status bits
#define ACTOR_STATUS_INVISIBLE 0x20
#define ACTOR_STATUS_SPRITE 0x40            // a sprite, with no 3D model to load or free
#define ACTOR_STATUS_MORPHING_MODEL 0x2000  // the model has a pose to morph
#define ACTOR_STATUS_USE_OT2 0x8000

#define NUM_8DIR_MOVEMENT_DIRECTIONS 0x8
#define MASK_8DIR_MOVEMENT_NUM_DIRECTIONS 0x7

#define SCRIPT_MAX_STACK_SIZE 0x4

#define SCRIPT_STATE_IDLE 0x0
// The wait-for-start and wait-for-end instructions: the started script has not begun
// yet, or has not finished
#define SCRIPT_STATE_AWAITING_START 1
#define SCRIPT_STATE_AWAITING_END 2

// ActorScriptSlot::moveMode, what the move instruction's arguments give
#define FIELD_MOVE_MODE_POSITION 0
#define FIELD_MOVE_MODE_OFFSET 1
#define FIELD_MOVE_MODE_ACTOR 2
#define FIELD_MOVE_MODE_ANGLE 3

// ActorScriptSlot::moveFramesLeft before a move loads its frame limit, which the
// unbounded moves keep it at
#define FIELD_MOVE_FRAMES_UNSET 0xFFFF

// ActorData::animationOverride while the movement picks the animation
#define FIELD_ANIMATION_OVERRIDE_NONE 0xFF
// ActorData::curAnimationId while none is applied, so that the next one set takes
#define FIELD_ANIMATION_ID_NONE 0xFF
// Animation ids the movement code picks: stand when stopped, run while cross is held
#define FIELD_ANIMATION_STAND 0
#define FIELD_ANIMATION_WALK 1
#define FIELD_ANIMATION_RUN 2
// ActorData scaleX/Y/Z of 1.0, and the sprite scale that goes with it
#define FIELD_ACTOR_SCALE_ONE 0x1000
#define FIELD_ACTOR_SPRITE_SCALE_ONE 0xC00
// ActorData::attachedGearJoint of an actor on no gear
#define FIELD_GEAR_JOINT_NONE 0xFFFF

#define ACTOR_SCRIPT_EXISTS -1

#define ACTOR_MAX_NUM_SCRIPTS 0x8

typedef struct {
    u_short currentIP; // Instruction Pointer
    u_char waitTimer; // Used for sleep() logic in scripts
    u_char scriptId;
    u_int moveFramesLeft: 16; // Frames a move may still take, 0xFFFF = not loaded yet
    u_int state: 2; // Execution state
    u_int priority: 4; // The lowest runs first; ACTOR_SCRIPT_PRIORITY_NONE = free
    u_int isInUse: 1;
    u_int moveMode: 2; // What the move's arguments give: 0 a position, 1 an offset, 2 an actor, 3 an angle
    u_int unk19: 7;
} ActorScriptSlot;

typedef union {
    u_int flags;
    struct {
        u_int isDisabled: 1; // Its scripts do not run, and other actors neither collide with it nor talk to it
        u_int unk1: 7;
        u_int blockedByMaterialP: 1; // Bit 0 of walkmesh.move
        u_int unk9: 7; // move, layer and the FIELD_SCRIPT_FLAG_* bits
        u_int isOffWalkmesh: 1; // A script moves it through the air; cleared when it is placed on the walkmesh
        u_int isDialogActivationDisabled: 1; // Neither talking to it nor touching it starts a routine
        u_int hasScriptYPos: 1; // scriptYPos overrides the walkmesh height
        u_int unk13: 1;
        u_int isDoorOpen: 1; // The door step handlers ran the opening to its end
        u_int unk15: 1;
        u_int isAwaitingLanding: 1; // Set by scripted moves, cleared once it stands on the ground
        u_int isTouchActivationDisabled: 1; // Touching it does not start its routine 3
        u_int unk18: 1;
        u_int isAnimationLocked: 1; // Moving does not change curAnimationId
        u_int unk1A: 6;
    } fields;
    // Overlapping views of bits 8-10
    struct {
        u_int : 8;
        u_int move: 3; // Compared with bits 5-7 of the walkmesh triangle material (P, G, C)
        u_int : 21;
    } walkmesh;
    struct {
        u_int : 9;
        u_int layer: 2;
        u_int : 21;
    } layers;
} ActorScriptFlags;

// The three words at the end of ActorData: some code masks and shifts them whole, some reads the fields
typedef union {
    u_int flags;
    struct {
        u_int extraRotationAxis: 2;
        u_int portraitSlot: 3; // Tentative
        u_int isDoorMoving: 1; // Between the first door step and the last
        u_int scriptStackDepth: 3; // Keeps track of recursion level in scripts - inc on call, dec on ret
        u_int direction: 3; // Bit 9
        u_int hasScriptArgs: 1;
        u_int gearModelSlot: 3; // g_LibGearModels slot
        u_int altTexCount: 2; // positions the script gave the sprite besides its package's own (SpriteDataI3.pTexPositions[1], [2])
        u_int altTexX0: 10;
        u_int unk1C: 4;
    } fields;
} ActorFlags12C;

typedef union {
    int flags;
    struct {
        u_int altTexY0: 9;
        u_int altTexX1: 10;
        u_int altTexY1: 9;
        u_int modelKind: 2;
        u_int unk1E: 2;
    } fields;
} ActorFlags130;

typedef union {
    int flags;
    struct {
        u_int clutIndex: 4;
        u_int skipAnimTick: 1;
        u_int spriteClipMode: 2; // Which side of spriteClipY is drawn: 1 the top, 2 the bottom in the second colour
        u_int hasTargetTrack: 1; // pTargetTrack is allocated
        u_int unk8: 24;
    } fields;
} ActorFlags134;

// ActorData::pTargetTrack: 0xC bytes holding the copy of the tracked actor's rotation
// the deltas below are taken against, then the last measured distance.
typedef struct {
    /* 0x0 */ u_short rotationX;
    /* 0x2 */ u_short rotationY;
    /* 0x4 */ u_short rotationZ;
    /* 0x6 */ u_short unk6;
    /* 0x8 */ s16 distance;
    /* 0xA */ u_short unkA;
} FieldActorTargetTrack; // Size: 0xC

// Snapshot of the script arguments, allocated on the heap behind
// ActorData::pScriptArgs by the indirect-argument handlers.
typedef struct {
    /* 0x0 */ u16 arg1;
    /* 0x2 */ u16 arg2;
    /* 0x4 */ u16 arg3;
    /* 0x6 */ u16 arg4;
    /* 0x8 */ u16 arg5;
    /* 0xA */ u16 arg6;
    /* 0xC */ u16 arg7;
    /* 0xE */ u16 arg8;
} FieldScriptArgs; // Size: 0x10

// The walkmesh triangle sets an actor keeps a triangle for
#define FIELD_WALKMESH_SET_COUNT 4

// Walkmesh triangle material bits (ActorData::curWalkmeshTriMaterial)
#define FIELD_MATERIAL_HALF_SPEED 0x100
#define FIELD_MATERIAL_CONVEYOR_AIRBORNE 0x4000 // the material's motion applies in the air
#define FIELD_MATERIAL_CONVEYOR 0x8000          // and to an actor standing on the ground
#define FIELD_MATERIAL_SLOPE 0x20000            // pushes a grounded actor downhill
#define FIELD_MATERIAL_SLIDE 0x400000           // slides it downhill, without actor contact
#define FIELD_MATERIAL_BLOCKED 0x800000         // cannot be walked onto

typedef struct {
    /* 0x0 */ ActorScriptFlags scriptFlags;

    // MFlag2
    u_int flags;

    /* 0x8  */ short walkmeshTriIds[FIELD_WALKMESH_SET_COUNT]; // Pri 0 - 3
    /* 0x10 */ short walkmeshId; // pol
    /* 0x12 */ short unk12;
    /* 0x14 */ u_int curWalkmeshTriMaterial; // ID
        // 0x20: P
        // 0x40: G
        // 0x80: C
    /* 0x18 */ u_short width; //xWidth
    /* 0x1A */ u_short height;
    /* 0x1C */ u_short zWidth;
    /* 0x1E */ u_short solidRange;
    /* 0x20 */ VECTOR position;
    /* 0x30 */ VECTOR moveModified; // Step / delta?
    /* 0x40 */ VECTOR move;
    /* 0x50 */ VECTOR curTriNormal; // Surface normal
    /* 0x60 */ SVECTOR positionOffset; // Added to position to build a target point
    /* 0x68 */ SVEC prevPosition;
    /* 0x6E  */ u_short stuckFrameCount; // Frames run without moving; gives up at 0x41
    /* 0x70  */ u_short extraRotationAngle; // Argument of the set-hide-mode script instruction
    /* 0x72  */ s_short curYPos; // retail reads it with lh (signed) in field/main/misc6 FieldScriptPlaceActorOnWalkmesh's tail
    /* 0x74  */ u_char canInteract;
    /* 0x75  */ u_char parentActorId;
    /* 0x76  */ u_short moveSpeed;
    /* 0x78  */ short scriptPointersStack[SCRIPT_MAX_STACK_SIZE];
    /* 0x80  */ u_char faceId;
    /* 0x81  */ u_char dialogCursorPosition; // Line chosen in the text box, 0xFF = none
    /* 0x82  */ u_char dialogWidth;
    /* 0x83  */ u_char dialogHeight;
    /* 0x84  */ u_int dialogFlags;
    /* 0x88  */ short dialogX;
    /* 0x8A  */ short dialogY;
    /* 0x8C  */ ActorScriptSlot scripts[ACTOR_MAX_NUM_SCRIPTS];
    /* 0xCC  */ u_short scriptInstructionPointer;
    /* 0xCE  */ u_char curScriptIndex;
    /* 0xCF  */ u_char waitScriptIndex; // Slot of the script this actor started and waits for
    /* 0xD0  */ VECTOR moveStep;
    /* 0xE0  */ short moveFrameTotal;
    /* 0xE2  */ u_char curDoorStep;
    /* 0xE3  */ u_char hitTimer; // Hit reaction ramp: +2 per frame while pushed, -1 per frame after
    /* 0xE4  */ short characterId;
    /* 0xE6  */ short defaultAnimationId;
    /* 0xE8  */ short curAnimationId;
    /* 0xEA  */ short animationOverride; // 0xFF = none; replaces the computed animation id
    /* 0xEC  */ short scriptYPos; // Y the script set; overrides the walkmesh height while hasScriptYPos is set
    /* 0xEE  */ short spriteClipY; // Y (in the frame's own space) the sprite's frames are cut off at
    /* 0xF0  */ int fallSpeed; // 16.16, accumulated by gravity and clamped to the material's limit
    /* 0xF4  */ u_short scaleX;
    /* 0xF6  */ u_short scaleY;
    /* 0xF8  */ u_short scaleZ;
    /* 0xFA  */ short padFA;
    /* 0xFC  */ u_char red;
    /* 0xFD  */ u_char green;
    /* 0xFE  */ u_char blue;
    /* 0xFF  */ u_char red2;
    /* 0x100 */ u_char green2;
    /* 0x101 */ u_char blue2;
    /* 0x102 */ short frameCounter;
    /* 0x104 */ ActorRotation rotation; // 0xFFF mask: rotation
    /* 0x10A */ u_short soundId;
    /* 0x10C */ u_char soundVolume;
    /* 0x10D */ u_char soundState; // FIELD_ACTOR_SOUND_STATE_NONE = no proximity sound for this actor
    /* 0x110 */ FieldActorTargetTrack* pTargetTrack;
    /* 0x114 */ FieldScriptArgs* pScriptArgs;
    /* 0x118 */ void* pScriptWorkWords; // One u_int work word per model script
    /* 0x11C */ short lockedRotationY; // rotation.vy frozen when movement is disabled
    /* 0x11E */ short updateAngle; // Per-frame angle step of FieldMathUpdateAngle
    /* 0x120 */ void* pSpecialAnimFile;
    /* 0x124 */ short specialAnimArchiveIndex; // -1 when no special anim file is loaded
    /* 0x126 */ u_char spriteSource; // Bit 0x80: index into g_FieldSpriteData, else a party index into g_PartyDataBuffers
    /* 0x127 */ u_char spriteId;
    /* 0x128 */ u_short attachedGearJoint; // Model slot << 12 | animation id, 0xFFFF = none
    /* 0x12A */ u_short pad12A;

    /* 0x12C */ ActorFlags12C flags12C;
    /* 0x130 */ ActorFlags130 flags130;
    /* 0x134 */ ActorFlags134 flags134;
} ActorData;

// FieldActor::pModelData
typedef struct {
    /* 0x00 */ undefined8 pad0[0x4];
    /* 0x04 */ ModelPart* pModelPart; // the first part of the model file
    /* 0x08 */ u8* pPrimitiveBuffers[2]; // one built-primitive buffer per g_FieldCurRenderContextIndex
    /* 0x10 */ undefined8 pad10[2];
    /* 0x12 */ s16 renderMode; // Passed to ModelRenderPacket as its 4th argument
    /* 0x14 */ ModelPoseState* pPose; // built by ModelPartCreatePose for an actor whose model morphs, else unset or NULL
    /* 0x18 */ s16 centerX;
    /* 0x1A */ s16 centerY;
    /* 0x1C */ s16 centerZ;
    /* 0x1E */ s16 pad1E; // centerX is read as one SVECTOR, so this is its pad
    /* 0x20 */ s16 size;
    /* 0x22 */ undefined16 pad22;
} FieldActorModelData; // Size: 0x24

typedef struct {
    /* 0x0  */ FieldActorModelData* pModelData;
    /* 0x4  */ SpriteData* pSpriteData;
    /* 0x8  */ Quad* pShadow;
    /* 0xC  */ MATRIX transformMatrix;
    /* 0x2C */ MATRIX childMatrix;
    /* 0x4C */ ActorData* pActorData;
    /* 0x50 */ SVEC rotation;
    /* 0x56 */ short flags;
    /* 0x58 */ short status;
    /* 0x5A */ u_short spriteFlags; // Bit 0: a sprite model is attached and must be destroyed first
} FieldActor;

typedef struct {
    short L11;
    short L12;
    short L13;
    short LR1;
    short LR2;
    short LR3;
    short L21;
    short L22;
    short L23;
    short LG1;
    short LG2;
    short LG3;
    short L31;
    short L32;
    short L33;
    short LB1;
    short LB2;
    short LB3;
    short RBK;
    short GBK;
    short BBK;
} FieldLightFileData;

typedef struct {
    u_short flags;
    u_short rotationX;
    u_short rotationY;
    u_short rotationZ;
    u_short positionX;
    u_short positionY;
    u_short positionZ;
    u_short modelID;
} FieldActorFileData; // Size: 0x10

typedef struct {

    // Decompressed sizes
    /* 0x10C */ u_int timPackageSize;
    /* 0x110 */ u_int walkmeshSize;
    /* 0x114 */ u_int modelDataSize;
    /* 0x118 */ u_int spriteDataSize;
    /* 0x11C */ u_int clutDataSize;
    /* 0x120 */ u_int scriptsSize;
    /* 0x124 */ u_int encounterRecordsSize;
    /* 0x128 */ u_int dialogsSize;
    /* 0x12C */ u_int triggersSize;

    // Offsets to compressed data
    /* 0x130 */ u_int timPackageOffset;
    /* 0x134 */ u_int walkmeshDataOffset;
    /* 0x138 */ u_int modelDataOffset;
    /* 0x13C */ u_int spriteDataOffset;
    /* 0x140 */ u_int clutDataOffset;
    /* 0x144 */ u_int scriptsOffset;
    /* 0x148 */ u_int encounterRecordsOffset;
    /* 0x14C */ u_int dialogsOffset;
    /* 0x150 */ u_int triggersOffset;
    /* 0x154 */ FieldLightFileData lightData;
    /* 0x17E */ u_char pad17E[0xE];
    /* 0x18C */ u_short numEntitites;
    /* 0x18E */ undefined16 pad18E;
    /* 0x190 */ u_short actorData[0]; // Start of entity data, FieldActorFileData sized
} ActorFile;


#define SCRIPT_OFFSET_TABLE_SIZE 0x40

typedef struct {
    u_short offsets[SCRIPT_OFFSET_TABLE_SIZE / sizeof(u_short)]; // Bytecode offset of each routine
} ScriptRoutineTable; // Size: 0x40

typedef struct {
    /* 0x00 */ u_int signBits[0x20]; // Sign bits for variables
    /* 0x80 */ u_int numScripts;
    /* 0x84 */ ScriptRoutineTable routines[0]; // numScripts entries, then the script instructions
} ScriptsFile;

extern ActorData* g_FieldScriptVMCurActor;
extern void* g_FieldScriptVMCurScriptData;
extern int g_FieldScriptMaxInstructionCount;
extern u16 g_FieldScriptMemory[0x400]; // the script variables; the first 0x200 are saved
extern ScriptsFile* g_FieldCurScriptFile;
extern int g_FieldScriptVMStopFlag; // Stop script VM exection?


#define SCRIPT_READ_U8(idx) *(u8*)&g_FieldScriptVMCurScriptData[idx]
#define SCRIPT_READ_U8_REL(idx) *(u8*)&g_FieldScriptVMCurScriptData[g_FieldScriptVMCurActor->scriptInstructionPointer + idx]

#define ARG(index) ((index * 2) - 1)
#define SCRIPT_IMM_ARG(index) (FieldScriptVMGetInstructionArgument(ARG(index)) & 0xFFFF)
#define SCRIPT_IMM_ARG_ALIGNED(index) (FieldScriptVMGetInstructionArgument(index*2) & 0xFFFF)

// ActorData::spriteSource: FieldCreateActorSprite's sprite variant, which says where
// the actor's sprite data comes from
#define FIELD_SPRITE_SOURCE_MAP 0x80 // the map's g_FieldSpriteData, else g_PartyDataBuffers
#define FIELD_SPRITE_SOURCE_INDEX_MASK 0x7F

// FieldCreateActorSprite's modelKind: a sprite placed by the scene file, or one of the
// two VRAM columns the party's sprites use
#define FIELD_SPRITE_KIND_MAP 0
#define FIELD_SPRITE_KIND_PARTY 1
#define FIELD_SPRITE_KIND_PARTY_ALT_PAGE 2

// ActorData::flags134.flags: fields.spriteClipMode and the two sides it draws
#define FIELD_ACTOR_CLIP_MODE_MASK 0x60
#define FIELD_SPRITE_CLIP_TOP 1
#define FIELD_SPRITE_CLIP_BOTTOM 2

// FieldActor::spriteFlags: a sprite is attached
#define FIELD_ACTOR_SPRITE_ATTACHED 0x1

// ActorData::flags134.flags: pTargetTrack is allocated (fields.hasTargetTrack)
#define FIELD_ACTOR_HAS_TARGET_TRACK 0x80

// Shared by several field units
extern void FieldActorCopyTransform(int dstActorIndex, int srcActorIndex);
extern u_int FieldActorGetWalkmeshTriMaterial(ActorData* pActor);
extern s32 FieldActorModelComputeCenterAndSize(FieldActorModelData* pModel);
extern s32 FieldActorModelIsOnScreen(FieldActorModelData* pModel);
extern int FieldActorTestMaterialScriptMask(ActorData* pActor);
extern void FieldAllocActorData(int actorIndex);
extern void FieldCreateActorSprites(void);
extern void FieldFreeActorData(int actorIndex);
extern void FieldGetTrianglePlaneHeight(SVECTOR* pA, SVECTOR* pB, SVECTOR* pC, SVECTOR* pOut, VECTOR* pNormal);
extern void FieldLoadActorAnimationFiles(void);
extern void FieldPlayerSetMapTransitionFlag(void);
extern int FieldGetVec2Angle(IVEC3* pVec);
extern void FieldGetVec2FromPolar(IVEC3* pVec, int scale, int angle);
extern int FieldProbeWalkmeshAtAngle(VECTOR* pVec, ActorData* pActor, SVECTOR* pPoints, s16 angle);
extern int FieldProbeWalkmeshSlideAlongWall(VECTOR* pVec, ActorData* pActor, SVECTOR* pPoints, s16 angle);
extern void FieldResetActor(int actorIndex);
extern void FieldRestoreActorsOnReturn(void);
extern void FieldSaveStateToSaveBlock(void);
extern void FieldSetSpriteStepFromAngle(SpriteData* pSprite, s16 angle, FieldActor* pActor);
extern void FieldUpdateDistanceLights(void);
extern s32 FieldWalkmeshTraceHeight(ActorData* pActor, s32 nSetIndex, s32* pY, VECTOR* pNormal, s16* pTriIndex, s32* pYMax);

// Who rides a gear, and the skins and models of the party
extern void FieldPartyAllocateSkinDataBuffers(void);
extern void FieldPartyApplyGearRideChanges(void);
extern void FieldPartyFreeSkinDataBuffers(void);
extern void FieldPartyRestoreGearFlags(void);
extern void FieldPartyToggleGears(void);

extern FieldActor* g_FieldScriptVMCurFieldActor;
extern s32 g_FieldPartyTrailIndices[3]; // Per party member, its entry in g_FieldPartyTrail
extern void FieldActorApplyPositionTransform(void);
extern void FieldActorCopyPlacement(int dstActorId, int srcActorId);
extern void FieldRenderActorShadows(u_long* pOtBase, s32 renderContextIndex);
extern void FieldRenderActorSprites(u_long* pOt, s32 renderContextIndex);
extern void FieldRestoreActorAnimStates(void);
extern int FieldWalkmeshTraceMoveWithFlags(VECTOR* pVec, VECTOR* pPos, ActorData* pActor, SVECTOR* pPoints, SVECTOR* pOut, int nMode, s32* pFlags);

// ActorData::flags bit 20: the actor is excluded from the routine pass entirely
#define ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE 0x100000
// A script slot that holds no script: currentIP/scriptId once the slot is idle or its script ended.
#define ACTOR_SCRIPT_CURRENT_IP_NONE 0xFFFF
#define ACTOR_SCRIPT_SCRIPT_ID_NONE 0xFF
// A script slot's priority while it holds no priority
#define ACTOR_SCRIPT_PRIORITY_NONE 0xF
// The priorities the field itself starts routines at (the lowest runs first)
#define ACTOR_SCRIPT_PRIORITY_TALK 3
#define ACTOR_SCRIPT_PRIORITY_TOUCH 4
#define ACTOR_SCRIPT_PRIORITY_UPDATE 7

// Entries of an actor's ScriptRoutineTable that the field starts by itself
#define ACTOR_ROUTINE_INIT 0
#define ACTOR_ROUTINE_UPDATE 1
#define ACTOR_ROUTINE_TALK 2
#define ACTOR_ROUTINE_TOUCH 3

// ActorData::flags12C extraRotationAxis
#define ACTOR_EXTRA_ROTATION_NONE 0
#define ACTOR_EXTRA_ROTATION_X 1
#define ACTOR_EXTRA_ROTATION_Y 2
#define ACTOR_EXTRA_ROTATION_Z 3

extern void FieldSetActorAnimation(SpriteData* pSprite, int animationId, FieldActor* pFieldActor);

extern s32 FieldUpdateActorHeight(int actorIndex, int y, FieldActor* pFieldActor, ActorData* pActor, s32 hitCount);

#endif
