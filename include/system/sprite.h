#ifndef _XENO_SYSTEM_SPRITE_H
#define _XENO_SYSTEM_SPRITE_H

// The sprite system: src/slus_006.64/system/{temp1,temp2,rendering,work_list,animation_scripts}.c

#include "psyq/libgte.h"

typedef struct {
    short x, y;
} SVEC2;

typedef struct {
    short x, y, z;
} SVEC;

typedef struct {
    int x;
    int y;
    int z;
} IVEC3;

// The file format containing sprite animations for an actor
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ u32 animationsOffset;
    /* 0x8 */ u32 framesOffset;
    /* 0xC */ u32 paletteOffset;
    // ...
} SpriteAnimPackageFileHeader;

typedef struct {
    /* 0x0 */ u16 flags; // Mask 0x3F = num animations
    /* 0x2 */ //u16 animationOffsets[num animations];
    /* 0xN */ // AnimationData[]
} SpriteAnimPackageFileAnimationsData;

typedef struct {
    /* 0x0 */ u16 oneDirectional: 1;
    /* 0x0 */ u16 fourDirectional: 1;
    /* 0x0 */ u16 eightDirectional: 1;
    /* 0x0 */ u16 flags: 3;
    /* 0x0 */ u16 numAnimations: 6;
    /* 0x0 */ u16 flags_2: 4;
    /* 0x2 */ u16 scriptOffset;
    /* 0x4 */ u16 unkOffset;
} SpriteAnimPackageFileAnimation;

// An animation package which has been parsed and possibly loaded in memory
typedef struct {
    /* 0x0  */ void* pFrames;
    /* 0x4  */ SVEC2 tex;
    /* 0x8  */ SVEC2 clut;
    /* 0xC  */ void* pPalette;
    /* 0x10 */ void* pAnimations;
} SpriteAnimPackage;

typedef struct {
    /* 0x0 */ u8 translationX;
    /* 0x1 */ u8 translationY;
    /* 0x2 */ s16 rotationX;
    /* 0x4 */ s16 rotationY;
    /* 0x6 */ s16 rotationZ;
} SpriteDirectionTransform;

#define SPRITE_DIR_TRANSFORM_COUNT 8

// SpriteData.type, what the sprite is drawn from
#define SPRITE_TYPE_NONE 0
#define SPRITE_TYPE_FRAMES 1 // frames of quads
#define SPRITE_TYPE_MODEL 2

// SpriteData.animType values with behaviour of their own
#define SPRITE_ANIM_TYPE_INHERIT 3 // a spawned child takes its parent's
#define SPRITE_ANIM_TYPE_COUNTED 7 // ticks through AnimTaskCountedTimerTick
#define SPRITE_ANIM_TYPE_TILE_1 8 // SpriteDrawTile
#define SPRITE_ANIM_TYPE_SCALED_TILE 9 // SpriteDrawScaledTile
#define SPRITE_ANIM_TYPE_VRAM_SLOT 14 // its frames are uploaded to a moving VRAM slot
#define SPRITE_ANIM_TYPE_LIT_MODEL 15 // SpriteDrawLitModelParts

// Bits of SpriteData.prim, the GPU primitive code
#define SPRITE_PRIM_RAW_TEXTURE 0x1
#define SPRITE_PRIM_SEMI_TRANS 0x2

// frameListIndex before the script's first step to the next list entry
#define SPRITE_FRAME_LIST_BEFORE_FIRST 0x3F

// Where the texture of an animation file without its own VRAM backing is taken from
// (SpriteAnimPackageTestFlag8000 is false)
#define SPRITE_SHARED_TEX_X 0x300
#define SPRITE_SHARED_TEX_Y 0x100

typedef struct {
    /* 0x0 */ SpriteDirectionTransform dirTransforms[SPRITE_DIR_TRANSFORM_COUNT];
} SpriteDirectionTransforms;

// Three angles with no pad byte: the script VM keeps a u16 right after it (0x10A).
typedef struct {
    short vx, vy, vz;
} ActorRotation;

typedef struct {
    /* 0x0  */ SVEC rotation;
    /* 0x6  */ SVEC scale;
    /* 0xC  */ MATRIX transformMatrix;
    /* 0x2C */ void* pFramesData;
    /* 0x30 */ void* pCurRenderFramesData;
    /* 0x34 */ SpriteDirectionTransforms* pDirTransforms;
    /* 0x38 */ void* pNextSpriteData;
    /* 0x3C */ u8 offsetX;
    /* 0x3D */ u8 offsetY;
    /* 0x3E */ s16 pad3E;
} SpriteDataI1;

typedef struct {
    /* 0x0  */ s32 stepYOverride; // when set, script op 0xA1 takes its vertical speed from here
    /* 0x4  */ s32 gravityOverride; // the same for the gravity op 0xA3 sets
    /* 0x8  */ s32 commandKind; // battle: the kind the sprite's queued command has for its target
    /* 0xC  */ s16 signal; // set by animation script ops 0xC6/0xC9 and read by field scripts; battle keeps the actor's status effect bits here
    /* 0xE  */ s16 texX;
    /* 0x10 */ s16 texY;
    /* 0x12 */ s16 unk12;
    /* 0x14 */ s16 entityId;
    /* 0x16 */ s16 unk16;
    /* 0x18 */ SVEC2* pTexPositions; // VRAM positions a quad can take its texture from; [0] is the package's own (SpriteAllocTexPositions)
} SpriteDataI3;

typedef struct {
    /* 0x0  */ s16 tileX;
    /* 0x2  */ s16 tileY;
    /* 0x4  */ u8 texX;
    /* 0x5  */ u8 texY;
    /* 0x6  */ u8 width;
    /* 0x7  */ u8 height;
    /* 0x8  */ u8 deltaWidth;
    /* 0x9  */ u8 deltaHeight;
    /* 0xA  */ s16 texPage;
    /* 0xC  */ s16 clutID;
    /* 0xE  */ s16 unkE;
    /* 0x10 */ u32 colorAndCode;
    /* 0x14 */ u32 direction : 3; // indexes dirTransforms and g_SpritePlaneMasks
    /* 0x14 */ u32 is8Bit : 1; // 8 bits per pixel texture, else 4
    /* 0x14 */ u32 swapX : 1;
    /* 0x14 */ u32 swapY : 1;
} SpriteFrameData; // Size: 0x18

// SpriteData's two animation flag words are read and written whole by most
// callers, but a few set a single byte of one: the animation id is byte 3 of
// flags_0xAC and the animation flag byte is byte 0 of flags_0xB0.
typedef union {
    /* 0x0 */ s32 flags;
    /* 0x0 */ u8 bytes[4];
} SpriteFlagWord;

typedef struct {
    /* 0x0  */ IVEC3 position;
    /* 0xC  */ IVEC3 step;
    /* 0x18 */ int moveSpeed;
    /* 0x1C */ u32 gravity;
    /* 0x20 */ SpriteDataI1* pBase;
    /* 0x24 */ void* pVramData;
    /* 0x28 */ u8 red;
    /* 0x29 */ u8 green;
    /* 0x2A */ u8 blue;
    /* 0x2B */ u8 prim;
    /* 0x2C */ s16 scale;
    /* 0x2E */ s16 otDepth; // projected depth, 0 when the projection clips
    /* 0x30 */ s16 otDepthOffset; // added to that depth
    /* 0x32 */ s16 direction; // Angle
    /* 0x34 */ s16 curSpriteFrame;
    /* 0x36 */ s16 height; // the frame's fourth byte times the sprite scale
    /* 0x38 */ s16 halfHeight; // its second byte times the scale; battle sets it to height / 2
    /* 0x3A */ u16 extraScale; // 0 or a 1024-based factor on its steps, offsets and drawn size
    // word 0x3C
    /* 0x3C */ u32 type : 2; // SpriteGetTypeForAnimType: 1 frames of quads, 2 a model, 0 neither
    /* 0x3C */ u32 hasShadow : 1; // drawn with SpriteDrawShadow
    /* 0x3C */ u32 flipX : 1; // mirrored ^ frameFlipped
    /* 0x3C */ u32 flipY : 1;
    /* 0x3C */ u32 blendMode : 3; // 0 opaque, else its semi-transparency rate + 1
    /* 0x3D */ u32 hiddenPlanes : 8; // the g_SpritePlaneMasks bits whose frame quads are not drawn
    /* 0x3E */ u32 unk3C_16 : 4; // written with paletteIndex, never read
    /* 0x3E */ u32 paletteIndex : 4; // which palette of the animation file is uploaded
    /* 0x3F */ u32 ignoresBaseMatrix : 1; // drawn through its own matrix alone, not g_GfxBaseMatrix
    /* 0x3F */ u32 drawnAtBack : 1; // sorted at the far end of the ordering table whatever its depth
    /* 0x3F */ u32 ignoresGround : 1; // SpriteApplyVerticalStep does not stop it at groundY
    /* 0x3F */ u32 offsetsOtByPlane : 1; // each quad goes as many OT entries nearer as its plane's index
    /* 0x3F */ u32 transformDirty : 1; // SpriteUpdateTransformMatrix recomputes the matrix
    /* 0x3F */ u32 usesLinkedOtDepth : 1; // sorted at pLinkedSprite's depth
    /* 0x3F */ u32 paletteDirty : 1; // SpriteBuildFrame uploads the palette
    /* 0x3F */ u32 centersGeomOffset : 1; // drawn with the geometry offset at the screen's centre
    // word 0x40
    /* 0x40 */ u32 scalesBeforeRotation : 1; // SpriteComputeTransformMatrix's order of the two
    /* 0x40 */ u32 isLit : 1; // SpriteDrawLitModelParts sets up its light and colour matrices
    /* 0x40 */ u32 quadCount : 6; // entries of pCurRenderFramesData the current frame fills
    /* 0x41 */ u32 coordShift : 5; // left shift of the frame's coordinates
    /* 0x41 */ u32 animType : 4; // AnimEntryGetNumDirections; indexes g_SpriteTaskHandlers
    /* 0x42 */ u32 frameQueued : 1; // set while the sprite waits on the frame list
    /* 0x42 */ u32 isFogged : 1; // set by the field when its fog is on: render mode 4 of ModelRenderPacket
    /* 0x42 */ u32 skipsDroppedFrameTransforms : 1; // a queued frame replaced before it was built leaves the direction transforms alone
    /* 0x42 */ u32 dirTransformsClearPending : 1; // set when an animation starts: its first frame clears the direction transforms
    /* 0x42 */ u32 unk40_21 : 11;
    /* 0x44 */ void* pCurAnimFile;
    /* 0x48 */ void* pDefaultAnimFile;
    /* 0x4C */ void* pSpecialAnimFile; // used when animation id is negative
    /* 0x50 */ u32 pSedsFile; // SEDS sound bank the animation script plays from
    /* 0x54 */ u16* pFrameList; // the current direction's frames, which frameListIndex walks
    /* 0x58 */ void* pCurAnimation; // Points to animation entry in SpriteAnimPackageFileAnimationsData
    /* 0x5C */ u32 unk5C; // set to the address after a one-direction animation's frame offset, never read
    /* 0x60 */ u8* pFrameRemap; // bytes after the animation offsets: script op 0xBE maps a frame number through them
    /* 0x64 */ void* pSpriteBytecode; // IP
    /* 0x68 */ void* pCallback; // set by SpriteSetCallback; the animation script calls it when it loops or ends
    /* 0x6C */ void* pAnimTask; // the AnimTask that owns the sprite
    /* 0x70 */ void* pLinkedSprite; // the sprite script op 0x98 waits on
    /* 0x74 */ void* pTargetEntitySprite;
    /* 0x78 */ u32 groundTriangleIndex; // the stage triangle it stands on
    /* 0x7C */ SpriteDataI3* pAnimState;
    /* 0x80 */ s16 facingAngle;
    /* 0x82 */ s16 motionScale; // 4.12 factor of its step speeds
    /* 0x84 */ s16 groundY; // the y the sprite settles/bounces against: position.y is clamped to groundY << 16
    /* 0x86 */ s16 allocatedDataSize;
    /* 0x88 */ u8* pScriptVariables; // set by script op 0xCC; variable ids from 0x80 index it
    /* 0x8C */ u8 stackIndex;
    /* 0x8D */ u8 linkedAnimId; // the animation of pLinkedSprite script op 0x98 waits for
    /* 0x8E */ u8 stack[16];
    /* 0x9E */ s16 animScriptWaitTimer;
    /* 0xA0 */ s16 targetX;
    /* 0xA2 */ s16 targetY;
    /* 0xA4 */ s16 targetZ;
    /* 0xA6 */ s16 padA6;
    /* 0xA8 */ s32 flags_0xA8;
    /* 0xAC */ SpriteFlagWord flags_0xAC;
    /* 0xB0 */ SpriteFlagWord flags_0xB0;
    /* 0xB4 */ SpriteDataI1 inner1;
    /* 0xF4 */ SpriteDataI3 inner3;
    /* 0x110 */ SpriteAnimPackage i2CurPackage;
    /* 0x124 */ SpriteDirectionTransforms directionTransforms;
} SpriteData;

// SpriteData's words 0x3C and 0x40 as a whole or by the byte, for the reads and stores its
// bitfields do not compile to.
typedef struct {
    /* 0x00 */ u8 unk0[0x3C];
    /* 0x3C */ SpriteFlagWord flags_0x3C;
    /* 0x40 */ SpriteFlagWord flags_0x40;
} SpriteFlagWordsView; // Size: 0x44

// SpriteData's flag words at 0xA8, 0xAC and 0xB0 are bitfields in the original source:
// cast a SpriteData* to this view to read or assign one. Mask arithmetic on the whole word
// (`(x & ~m) | (y & m)`) does not compile to the same code.
typedef struct {
    /* 0x00 */ u8 unk0[0xA8];
    /* 0xA8 */ u32 hasFieldAnimState : 1; // pAnimState holds what the field keeps there (signal, the overrides, pTexPositions)
    /* 0xA8 */ u32 bounceFactor : 10; // 0.8 share of its vertical speed the sprite keeps when it lands
    /* 0xA9 */ u32 frameListIndex : 6; // position in pFrameList
    /* 0xAA */ u32 facingIndex : 3; // which of the animation's directions facingAngle picks
    /* 0xAA */ u32 directionMode : 2; // directions the animation is drawn for: 0 one, 1 four, 2 eight
    /* 0xAA */ u32 scriptIndex : 6; // timing commands run so far, stops at 63
    /* 0xAB */ u32 animScriptState : 2; // ANIM_SCRIPT_STATE_*
    /* 0xAB */ u32 slot : 4 __attribute__((packed)); // the battle actor slot; straddles 0xA8 and 0xAC
    /* 0xAC */ u32 mirrored : 1; // faces the way the animation is not drawn for
    /* 0xAC */ u32 frameFlipped : 1; // the current frame's own flip
    /* 0xAC */ u32 unkAC_4 : 1;
    /* 0xAC */ u32 ownsWorkListEntries : 1; // AnimTaskFree removes the entries added for it
    /* 0xAC */ u32 ticksTwice : 1; // AnimTaskTimerTick runs its script and motion twice
    /* 0xAC */ u32 speed : 12; // 8.8 multiplier of every wait the script asks for
    /* 0xAE */ u32 unkAC_19 : 5;
    /* 0xAF */ u32 animId : 8; // negative ones play from pSpecialAnimFile
    /* 0xB0 */ u32 nextAnimId : 8; // played when the script ends, unless negative
    /* 0xB1 */ u32 hiddenWhileSuspended : 1; // not drawn while g_BattleActorSpritesSuspended
    /* 0xB1 */ u32 childrenInheritExtraScale : 1;
    /* 0xB1 */ u32 usesSpecialAnimFile : 1; // playing from another file than pDefaultAnimFile
    /* 0xB1 */ u32 hasSpawnedChildren : 1; // AnimTaskFree clears their pLinkedSprite
    /* 0xB1 */ u32 unkB0_12 : 20;
} SpriteBitsView; // Size: 0xB4

#define SPRITE_BITS(pSprite) ((SpriteBitsView*)(pSprite))
#define SPRITE_SLOT(pSprite) (SPRITE_BITS(pSprite)->slot)

extern s32 SpriteColorAddClamp(s32 color, s32 value);

// Animation state copied in and out of a script suspension record (see SpriteRestoreAnimState).
// The offsets are the record's own, not SpriteData's.
typedef struct {
    /* 0x00 */ IVEC3 position; // SpriteData.position
    /* 0x0C */ s32 pad0C;
    /* 0x10 */ u16 facingAngle; // SpriteData.facingAngle
    /* 0x12 */ u16 animIndex; // flags_0xA8 bits 11..16
    /* 0x14 */ s16 animId; // top byte of flags_0xAC
    /* 0x16 */ s16 nextAnimId; // low byte of flags_0xB0
    /* 0x18 */ s16 scriptIndex; // flags_0xA8 bits 22..27
    /* 0x1C */ s32 stepYOverride; // pAnimState->stepYOverride
    /* 0x20 */ s32 gravityOverride; // pAnimState->gravityOverride
    /* 0x24 */ u16 scaleX; // SpriteData.pBase->scale
    /* 0x26 */ u16 scaleY;
    /* 0x28 */ u16 scaleZ;
    /* 0x2A */ u16 scale; // SpriteData.scale
    /* 0x2C */ u16 moveScale; // SpriteData.motionScale
} SpriteAnimState; // Size: 0x30

#endif
