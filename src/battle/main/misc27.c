#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "battle/state.h"
#include "system/temp_stack.h"
#include "battle/menu.h"
#include "battle/model.h"
#include "system/animation.h"
#include "battle/scene.h"
#include "battle/script.h"
#include "battle/tasks.h"
#include "system/memory.h"
#include "main/game.h"

// The actor slot the sprite script's extra-actor opcodes load, command and free.
#define BATTLE_SCRIPT_ACTOR_SLOT 11

// The opcodes BattleRunSpriteScriptOp runs, the operand of the script's 0xC3/0xE8/0xEC/0xF9.
// 95 and 96 set D_800C3564, which nothing reads.
enum {
    BATTLE_SPRITE_OP_CREATE_TRAIL = 1,
    BATTLE_SPRITE_OP_REMOVE_TRAIL = 2,
    BATTLE_SPRITE_OP_START_SPRITE_FOLLOW = 3,
    BATTLE_SPRITE_OP_STOP_SPRITE_FOLLOWS = 4,
    BATTLE_SPRITE_OP_DRAW_STEP_LINE = 5,
    BATTLE_SPRITE_OP_FOCUS_CAMERA_ON_ACTING = 6,
    BATTLE_SPRITE_OP_FOCUS_CAMERA_ON_TARGET = 7,
    BATTLE_SPRITE_OP_CLEAR_DIR_TRANSFORMS = 8,
    BATTLE_SPRITE_OP_REVERSE_DIRECTION = 9,
    BATTLE_SPRITE_OP_ROTATE_Z_FROM_STEP = 10,
    BATTLE_SPRITE_OP_ROTATE_X_FROM_STEP = 11,
    BATTLE_SPRITE_OP_ROTATE_FROM_STEP = 12,
    BATTLE_SPRITE_OP_TURN_STEP_Z = 13,
    BATTLE_SPRITE_OP_SET_DIRECTION = 14,
    BATTLE_SPRITE_OP_RESET_FLIPS_AND_DIRECTION = 15,
    BATTLE_SPRITE_OP_MOVE_TO_CAMERA_LOOK_AT = 16,
    BATTLE_SPRITE_OP_SUSPEND_ACTOR_SPRITES = 17,
    BATTLE_SPRITE_OP_BLACK_OUT_STAGE = 18,
    BATTLE_SPRITE_OP_RESUME_ACTOR_SPRITES = 19,
    BATTLE_SPRITE_OP_RESTORE_STAGE = 20,
    BATTLE_SPRITE_OP_IGNORE_BASE_MATRIX = 21,
    BATTLE_SPRITE_OP_DRAW_AT_BACK = 22,
    BATTLE_SPRITE_OP_SCALE_STEP = 23,
    BATTLE_SPRITE_OP_START_SCREEN_SHATTER = 24,
    BATTLE_SPRITE_OP_CREATE_WAVE = 25,
    BATTLE_SPRITE_OP_REMOVE_TASKS = 26,
    BATTLE_SPRITE_OP_COPY_LINKED_STEP = 27,
    BATTLE_SPRITE_OP_STEP_TOWARD_TARGET = 28,
    BATTLE_SPRITE_OP_SHATTER_MODEL = 29,
    BATTLE_SPRITE_OP_DRAW_LINE_TO_LINKED = 30,
    BATTLE_SPRITE_OP_STOP_AT_GROUND = 31,
    BATTLE_SPRITE_OP_START_POLAR_MOTION = 32,
    BATTLE_SPRITE_OP_SET_STEP_Z = 33,
    BATTLE_SPRITE_OP_ADD_STEP_Z = 34,
    BATTLE_SPRITE_OP_FACE_TARGET = 35,
    BATTLE_SPRITE_OP_CREATE_SPRITE_ROW = 36,
    BATTLE_SPRITE_OP_CREATE_SPRITE_SCROLL = 37,
    BATTLE_SPRITE_OP_PLAY_SLOT_ANIMATION = 38,
    BATTLE_SPRITE_OP_OFFSET_FRAME_CLUTS = 39,
    BATTLE_SPRITE_OP_SET_STEP_X = 40,
    BATTLE_SPRITE_OP_ADD_STEP_X = 41,
    BATTLE_SPRITE_OP_SET_STEP_Y = 42,
    BATTLE_SPRITE_OP_ADD_STEP_Y = 43,
    BATTLE_SPRITE_OP_DRAW_MODEL_PARTS = 44,
    BATTLE_SPRITE_OP_SET_POSITION = 45,
    BATTLE_SPRITE_OP_SET_TARGET_POSITION = 46,
    BATTLE_SPRITE_OP_REQUEST_STAGE_ACTOR_ANIM = 47,
    BATTLE_SPRITE_OP_SET_OFFSET_FROM_PART = 48,
    BATTLE_SPRITE_OP_CENTER_GEOM_OFFSET = 49,
    BATTLE_SPRITE_OP_RESTORE_GEOM_OFFSET = 50,
    BATTLE_SPRITE_OP_PLAY_ANIMATION = 51,
    BATTLE_SPRITE_OP_SET_GRAVITY = 52,
    BATTLE_SPRITE_OP_OFFSET_OT_BY_PLANE = 53,
    BATTLE_SPRITE_OP_CLEAR_OFFSET_OT_BY_PLANE = 54,
    BATTLE_SPRITE_OP_REQUEST_IMAGE_LOAD = 55,
    BATTLE_SPRITE_OP_UPLOAD_TEXTURES = 56,
    BATTLE_SPRITE_OP_NOP = 57,
    BATTLE_SPRITE_OP_START_COLOR_TINT = 58,
    BATTLE_SPRITE_OP_USE_LINKED_OT_DEPTH = 59,
    BATTLE_SPRITE_OP_CLEAR_USE_LINKED_OT_DEPTH = 60,
    BATTLE_SPRITE_OP_COPY_FRAME_TEXTURE = 61,
    BATTLE_SPRITE_OP_NEXT_TARGET = 62,
    BATTLE_SPRITE_OP_IGNORE_GROUND = 63,
    BATTLE_SPRITE_OP_STEER_TOWARD_TARGET = 64,
    BATTLE_SPRITE_OP_FOCUS_CAMERA_ON_ACTING_AND_TARGET = 65,
    BATTLE_SPRITE_OP_DISOWN_WORK_LIST_ENTRIES = 66,
    BATTLE_SPRITE_OP_CENTER_SPRITE_GEOM_OFFSET = 67,
    BATTLE_SPRITE_OP_SET_DEBUG_SPRITE = 68,
    BATTLE_SPRITE_OP_CLEAR_DEBUG_SPRITE = 69,
    BATTLE_SPRITE_OP_LOAD_EXTRA_ACTOR_FILES = 70,
    BATTLE_SPRITE_OP_COMMAND_EXTRA_ACTOR = 71,
    BATTLE_SPRITE_OP_SCALE_BEFORE_ROTATION = 72,
    BATTLE_SPRITE_OP_ADD_ROTATION_X = 73,
    BATTLE_SPRITE_OP_ADD_ROTATION_Y = 74,
    BATTLE_SPRITE_OP_ADD_ROTATION_Z = 75,
    BATTLE_SPRITE_OP_SET_LIT = 76,
    BATTLE_SPRITE_OP_STOP_SPRITE_SOUND = 77,
    BATTLE_SPRITE_OP_STOP_BATTLE_SOUND = 78,
    BATTLE_SPRITE_OP_PLAY_SPRITE_SOUND_ON_LAST_PAIR = 79,
    BATTLE_SPRITE_OP_WAIT_EXTRA_ACTOR_TICK = 80,
    BATTLE_SPRITE_OP_FREE_EXTRA_ACTOR = 81,
    BATTLE_SPRITE_OP_PLAY_SPRITE_SOUND_ON_PAIR = 82,
    BATTLE_SPRITE_OP_RESET_FLIPS = 83,
    BATTLE_SPRITE_OP_RUN_RIPPLE_TRANSITION = 84,
    BATTLE_SPRITE_OP_FOCUS_CAMERA_ON_ACTING_AND_ACTORS = 85,
    BATTLE_SPRITE_OP_PLAY_SLOT_SOUND_ONCE = 86,
    BATTLE_SPRITE_OP_ENABLE_ACTOR_DRAW = 87,
    BATTLE_SPRITE_OP_DISABLE_ACTOR_DRAW = 88,
    BATTLE_SPRITE_OP_UNBLOCK_SCREEN_FADE = 89,
    BATTLE_SPRITE_OP_BLOCK_SCREEN_FADE = 90,
    BATTLE_SPRITE_OP_SET_BASE_VECTOR_44 = 91,
    BATTLE_SPRITE_OP_SET_BASE_VECTOR_4C = 92,
    BATTLE_SPRITE_OP_ADD_BASE_VECTOR_44 = 93,
    BATTLE_SPRITE_OP_ADD_BASE_VECTOR_4C = 94,
    BATTLE_SPRITE_OP_JUMP_BESIDE_TARGET = 97,
    BATTLE_SPRITE_OP_SHOW_COMMAND_RESULT = 98,
    BATTLE_SPRITE_OP_SCALE_TO_CAMERA_DISTANCE = 99,
    BATTLE_SPRITE_OP_SCALE_TO_CAMERA_DISTANCE_WITH_CHILDREN = 100,
    BATTLE_SPRITE_OP_FOCUS_CAMERA_ON_ACTORS = 101,
    BATTLE_SPRITE_OP_CAMERA_IGNORE_GEAR_HEIGHT = 102,
    BATTLE_SPRITE_OP_WAIT_CAMERA_SETTLED = 103,
    BATTLE_SPRITE_OP_SELECT_ANIM_FILE_BY_ANIM_ID = 104,
    BATTLE_SPRITE_OP_RELOAD_ANIM_FILE = 105,
    BATTLE_SPRITE_OP_FADE_OUT_AND_STOP_DRAWING = 106,
    BATTLE_SPRITE_OP_COPY_TEXTURE_PAGES_TO_ACTOR_SLOTS = 107,
};

// Masks of the BATTLE_SCRIPT_FLAGS word, named after SpriteData's bitfields at 0x3C.
#define BATTLE_SCRIPT_FLAG_FLIP_X 0x8
#define BATTLE_SCRIPT_FLAG_FLIP_Y 0x10
#define BATTLE_SCRIPT_FLAG_IGNORES_BASE_MATRIX 0x1000000
#define BATTLE_SCRIPT_FLAG_DRAWN_AT_BACK 0x2000000
#define BATTLE_SCRIPT_FLAG_IGNORES_GROUND 0x4000000
#define BATTLE_SCRIPT_FLAG_OFFSETS_OT_BY_PLANE 0x8000000
#define BATTLE_SCRIPT_FLAG_TRANSFORM_DIRTY 0x10000000
#define BATTLE_SCRIPT_FLAG_USES_LINKED_OT_DEPTH 0x20000000
#define BATTLE_SCRIPT_FLAG_CENTERS_GEOM_OFFSET 0x80000000
// The same for flags_0xAC and flags_0xB0 (SpriteBitsView).
#define BATTLE_SCRIPT_FLAG_AC_MIRRORED 0x4
#define BATTLE_SCRIPT_FLAG_AC_FRAME_FLIPPED 0x8
#define BATTLE_SCRIPT_FLAG_AC_OWNS_WORK_ENTRIES 0x20
#define BATTLE_SCRIPT_FLAG_B0_CHILDREN_INHERIT_SCALE 0x200
#define BATTLE_SCRIPT_FLAG_B0_SPECIAL_ANIM_FILE 0x400

// The camera distance past which a sprite is drawn scaled up to it.
#define BATTLE_SPRITE_EXTRA_SCALE_MIN_DISTANCE 512
// How near its wanted eye and look-at points the camera counts as settled.
#define BATTLE_SPRITE_CAMERA_SETTLED_DISTANCE 4

extern void BattleReadTrailPoints(SpriteData* pSpriteData, SVECTOR* pOut);
extern u8 g_BattleTrailTransformIndices[];
extern u8* g_BattleTrailArgs;
extern s16 g_BattleTrailRadius[];
extern s16 g_BattleTrailSemiTrans[];
extern s16 g_BattleTrailOtDepth[];

typedef struct {
    /* 0x0 */ u8 r;
    /* 0x1 */ s8 g;
    /* 0x2 */ s8 b;
    /* 0x3 */ u8 length;
    /* 0x4 */ u8 blendMode;
    /* 0x5 */ u8 end;
} BattleScriptOp;

// The 0xB8-byte block WorkListsAddTasks allocates for the direction-transform task: the
// timer and work entries, then the task's own fields.
typedef struct {
    /* 0x00 */ WorkListEntry timerTask;
    /* 0x1C */ WorkListEntry workTask;
    /* 0x38 */ SpriteData* pSpriteData;
    /* 0x3C */ u32 curSpriteFrame;
    /* 0x40 */ s32 animId;
    /* 0x44 */ u32 semiTrans;
    /* 0x48 */ s32 radius;
    /* 0x4C */ u8* pArgs;
    /* 0x50 */ SVECTOR targetPos[5];
    /* 0x78 */ SVECTOR curPos[5];
    /* 0xA0 */ u8 unkA0[0x18];
} BattleTrailTask; // Size: 0xB8

// One entry of the direction-transform table SpriteData.pBase points at
// (SpriteDirectionTransforms in include/field/actor.h): retail loads the translation as
// s8 and the rotations as u16, so this unit views the table with that signedness instead
// of changing the shared header, which other units depend on.
typedef struct {
    /* 0x0 */ s8 translationX;
    /* 0x1 */ s8 translationY;
    /* 0x2 */ u16 rotationX;
    /* 0x4 */ u16 rotationY;
    /* 0x6 */ u16 rotationZ;
} BattleJointTransform; // Size: 0x8

// One SVECTOR per trail corner: the direction-transform table, the corner array and the
// segment count BattleEmitTrailSegments draws are all this long.
#define BATTLE_TRAIL_SEGMENTS 5

// The radius BattleCreateTrailTask gives the task when the script passes 0,
// the argument's "use the default" value.
#define BATTLE_TRAIL_RADIUS_DEFAULT 4

// The largest g_GfxCurOT index BattleDrawTrailSegment adds a quad at: a segment whose
// depth falls outside 1..BATTLE_TRAIL_OT_DEPTH_MAX is dropped.
#define BATTLE_TRAIL_OT_DEPTH_MAX 0xFFF

// The VRAM slot the current animation frame's texture and CLUT occupy:
// BattleScriptCopyFrameTexture uploads the frame's 8x8 tile to (X,Y) and its CLUT to
// (X,CLUT_Y), and BattleDrawTrailSegment samples that pair back with GetTPage/GetClut.
#define BATTLE_FRAME_VRAM_X 0x3F0
#define BATTLE_FRAME_TEXPAGE_VRAM_Y 0x1F0
#define BATTLE_FRAME_CLUT_VRAM_Y 0x1EE

// The 0x3C flag word is read and written whole here, which the shared header's
// bitfield spelling cannot express.
#define BATTLE_SCRIPT_FLAGS(pSpriteData) (((BattleActorSprite*)(pSpriteData))->flags)

extern u8 D_800C3564;
extern u8 g_BattleSavedDrawEnvIsbg;
extern u8 g_BattleSavedDrawEnvColor[3];
extern void* g_BattleDebugSprite;

// The script opcode handlers below are called with one argument list, whatever each one's definition takes.
extern void BattleEffectRunRippleOnHeapStack();
extern void BattleScriptLoadExtraActorFiles(SpriteData* pSpriteData, u8* pArgs);
extern void BattleScriptFreeExtraActor(SpriteData* pSpriteData, u8* pArgs);
extern void BattleScriptCommandExtraActor(SpriteData* pSpriteData, u8* pArgs);
extern void BattleScriptStartColorTint(SpriteData* pSpriteData, u8* pArgs);
extern void BattleSetSpriteModelPartsDraw(SpriteData* pSpriteData, u8* pArgs);
extern void BattleActorFaceTarget(SpriteData* pSpriteData, u8* pArgs);
extern void BattleActorSetStepTowardTarget(SpriteData* pSpriteData, u8* pArgs);
extern void BattleActorCopyLinkedStep(SpriteData* pSpriteData, u8* pArgs);
extern void BattleStartScreenShatter(SpriteData* pSpriteData, u8* pArgs);
extern void SpriteSetDirection(SpriteData* pSpriteData, s32 direction);
extern void BattleSetRotationZFromVelocity(SpriteData* pSpriteData, u8* pArgs);
extern void BattleSetRotationXFromVelocity(SpriteData* pSpriteData, u8* pArgs);
extern void BattleSetRotationFromVelocity(SpriteData* pSpriteData, u8* pArgs);
extern void BattleEffectCreateSpriteRow(SpriteData* pSpriteData, u8* pArgs);
extern void BattleEffectCreateSpriteScroll(SpriteData* pSpriteData, u8* pArgs);
// The 0x18-byte block BattleCreateSpriteFollowTask adds after its timer entry: the
// actor whose joint leads, the sprite it drags along, the two direction-transform
// slots the script byte at 0x24/0x28 packs (one nibble each), and the frame and
// animation the follow started with.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ SpriteData* pSpriteData;
    /* 0x20 */ SpriteData* pTargetSprite;
    /* 0x24 */ s32 sourceJoint;
    /* 0x28 */ s32 targetJoint;
    /* 0x2C */ s32 curSpriteFrame;
    /* 0x30 */ s32 animId;
} BattleSpriteFollowTask; // Size: 0x34

extern void BattleUpdateTrailTask(WorkListEntry* pWork);
extern void BattleUpdateSpritePolarMotionTask(WorkListEntry* pWork);
extern void BattleDrawActorLinePrim(WorkListEntry* pWork);
extern void BattleDrawLinkedActorLinePrim(WorkListEntry* pWork);
extern void BattleUpdateDistanceWaitTask(WorkListEntry* pWork);
extern void BattleUpdateSpriteFollowTask(BattleSpriteFollowTask* pTask);

extern BattleSpriteFollowTask* BattleCreateSpriteFollowTask(SpriteData* pSpriteData, u8* pArgs);
extern void BattleSetLinkedSpriteLineDraw(SpriteData* pSpriteData, u8* pArgs);
extern void BattleStartSpritePolarMotionTask(SpriteData* pSpriteData);
extern void BattleSetSpriteLineDraw(SpriteData* pSpriteData, u8* pArgs);
extern void BattleClearSpriteDirectionTransforms(SpriteData* pSpriteData, u8* pArgs);

// The identity matrix a sprite carrying its own transform set draws its line
// through; the other choice is the shared g_GfxBaseMatrix.
extern MATRIX g_BattleSpriteOwnMatrix;

void BattleRunSpriteScriptOp(SpriteData* pSpriteData, s32 mode, u8* pArgs) {
    u_long scratch[10];
    SpriteData* pAnimSprite;
    SpriteDataI1* pBase;
    WorkListEntry* pWork;
    SpriteDirectionTransform* pTransform;
    SoundFile* pBank;
    VECTOR vecA;
    VECTOR vecB;
    s16 scale;
    s32 stepSpeed;
    s32 gravityStep;
    s32 value;
    s32 targetX;
    s32 targetZ;
    s32 i;

    switch (mode) {
    case BATTLE_SPRITE_OP_COPY_TEXTURE_PAGES_TO_ACTOR_SLOTS:
        BattleCopyTexturePagesToActorSlotAreas();
        break;
    case BATTLE_SPRITE_OP_FADE_OUT_AND_STOP_DRAWING:
        g_BattleFrameDrawSuppressed = 1;
        g_BattleAudioFadeStarted = 0;
        SoundSetAudioManagerVolumeWithFade(g_BattleAudioManager, 0, 120);
        break;
    case BATTLE_SPRITE_OP_RELOAD_ANIM_FILE:
        if (((u32)pSpriteData->flags_0xB0.flags >> 10) & 1) {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pSpecialAnimFile);
            pSpriteData->flags_0xB0.flags |= BATTLE_SCRIPT_FLAG_B0_SPECIAL_ANIM_FILE;
        } else {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pDefaultAnimFile);
            pSpriteData->flags_0xB0.flags &= ~BATTLE_SCRIPT_FLAG_B0_SPECIAL_ANIM_FILE;
        }
        break;
    case BATTLE_SPRITE_OP_SELECT_ANIM_FILE_BY_ANIM_ID:
        if ((s8)pSpriteData->flags_0xAC.bytes[3] < 0) {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pSpecialAnimFile);
            pSpriteData->flags_0xB0.flags |= BATTLE_SCRIPT_FLAG_B0_SPECIAL_ANIM_FILE;
        } else {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pDefaultAnimFile);
            pSpriteData->flags_0xB0.flags &= ~BATTLE_SCRIPT_FLAG_B0_SPECIAL_ANIM_FILE;
        }
        break;
    case BATTLE_SPRITE_OP_CAMERA_IGNORE_GEAR_HEIGHT:
        g_BattleCameraIgnoresGearHeight = 1;
        break;
    case BATTLE_SPRITE_OP_SCALE_TO_CAMERA_DISTANCE_WITH_CHILDREN:
        pSpriteData->flags_0xB0.flags |= BATTLE_SCRIPT_FLAG_B0_CHILDREN_INHERIT_SCALE;
    case BATTLE_SPRITE_OP_SCALE_TO_CAMERA_DISTANCE:
        if ((s16)g_BattleCameraFocusDistance > BATTLE_SPRITE_EXTRA_SCALE_MIN_DISTANCE) {
            pSpriteData->extraScale = g_BattleCameraFocusDistance;
            pSpriteData->coordShift = 3;
            BATTLE_SCRIPT_FLAGS(pSpriteData) |= BATTLE_SCRIPT_FLAG_TRANSFORM_DIRTY;
        }
        break;
    case BATTLE_SPRITE_OP_SHOW_COMMAND_RESULT:
        BattleShowSlotCommandResult(SPRITE_SLOT(pSpriteData));
        break;
    case BATTLE_SPRITE_OP_JUMP_BESIDE_TARGET: {
        BattleStateWork* pWork;
        SpriteData* pAnimSprite;
        s32 posX;
        s32 gravityStep;
        s32 value;
        pAnimSprite = pSpriteData->pTargetEntitySprite;
        pSpriteData->position.y = (pSpriteData->groundY - 1) << 16;
        value = (s8)pArgs[0] * pSpriteData->scale / 0x1000;
        posX = ((BattleActorSprite*)pAnimSprite)->position.parts.xWhole;
        pWork = &g_BattleStateWork;
        gravityStep = pWork->slots[SPRITE_SLOT(pAnimSprite)].x;
        if (posX == gravityStep) {
            if (!(((u32)pSpriteData->flags_0xAC.flags >> 2) & 1)) {
                value = -value;
            }
        } else if (posX < gravityStep) {
            value = -value;
        }
        targetX = ((BattleActorSprite*)pAnimSprite)->position.parts.xWhole + value;
        pSpriteData->targetX = targetX;
        targetZ = ((BattleActorSprite*)pAnimSprite)->position.parts.zWhole;
        pSpriteData->targetZ = targetZ;
        pSpriteData->targetY = 0;
        BattleActorUpdateFallMotion(pSpriteData);
        break;
    }
    case 95:
        D_800C3564 = 1;
        break;
    case 96:
        D_800C3564 = SPRITE_SLOT(pSpriteData) + 2;
        break;
    case BATTLE_SPRITE_OP_UNBLOCK_SCREEN_FADE:
        g_BattleScreenFadeBlocked = 0;
        break;
    case BATTLE_SPRITE_OP_BLOCK_SCREEN_FADE:
        g_BattleScreenFadeBlocked = 1;
        break;
    case BATTLE_SPRITE_OP_ENABLE_ACTOR_DRAW:
        BattleSetActorDrawEnabled(1);
        break;
    case BATTLE_SPRITE_OP_DISABLE_ACTOR_DRAW:
        BattleSetActorDrawEnabled(0);
        break;
    case BATTLE_SPRITE_OP_PLAY_SLOT_SOUND_ONCE: {
        BattleStateWork* pWork;
        s32 slotIndex;

        if (g_BattleActorArchiveReady != 0) {
            slotIndex = SPRITE_SLOT(pSpriteData);
            pWork = &g_BattleStateWork;
            value = pWork->slots[slotIndex].actorId;
            if (value == CHARACTER_ID_SHITAN2) {
                value = CHARACTER_ID_SHITAN;
            }
            if (value == CHARACTER_ID_EMERADA2) {
                value = CHARACTER_ID_EMERADA;
            }
            if (value == CHARACTER_ID_MARIA) {
                value = 0xF;
            }
            if (((g_BattleSlotSoundPlayedMask >> SPRITE_SLOT(pSpriteData)) & 1) == 0) {
                g_BattleSlotSoundPlayedMask |= 1 << SPRITE_SLOT(pSpriteData);
                SoundPlaySoundEffectOnFreePair((value + 0x52) | (g_BattleSoundBankMain->sedId << 16));
            }
        }
        break;
    }
    case BATTLE_SPRITE_OP_RUN_RIPPLE_TRANSITION:
        BattleEffectRunRippleOnHeapStack();
        break;
    case BATTLE_SPRITE_OP_PLAY_SPRITE_SOUND_ON_LAST_PAIR:
        pBank = (SoundFile*)pSpriteData->pSedsFile;
        if (pBank != NULL) {
            SoundPlaySoundEffectOnLastPair(pArgs[0] | (pBank->sedId << 16));
        }
        break;
    case BATTLE_SPRITE_OP_PLAY_SPRITE_SOUND_ON_PAIR:
        pBank = (SoundFile*)pSpriteData->pSedsFile;
        if (pBank != NULL) {
            SoundPlaySoundEffectOnPair(pArgs[0] | (pBank->sedId << 16), pArgs[1]);
        }
        break;
    case BATTLE_SPRITE_OP_STOP_SPRITE_SOUND:
        pBank = (SoundFile*)pSpriteData->pSedsFile;
        if (pBank != NULL) {
            SoundStopElementsById(pArgs[0] | (pBank->sedId << 16));
        }
        break;
    case BATTLE_SPRITE_OP_STOP_BATTLE_SOUND:
        if (g_BattleSoundBankMain != NULL) {
            SoundStopElementsById(pArgs[0] | (g_BattleSoundBankMain->sedId << 16));
        }
        break;
    case BATTLE_SPRITE_OP_SET_LIT:
        pSpriteData->isLit = 1;
        break;
    case BATTLE_SPRITE_OP_SCALE_BEFORE_ROTATION:
        pSpriteData->scalesBeforeRotation = 1;
        break;
    case BATTLE_SPRITE_OP_WAIT_CAMERA_SETTLED:
        pSpriteData->animScriptWaitTimer++;
        vecA.vx = g_BattleCamera.wantedEye.vx - g_BattleCameraEye.vx;
        vecA.vy = g_BattleCamera.wantedEye.vy - g_BattleCameraEye.vy;
        vecA.vz = g_BattleCamera.wantedEye.vz - g_BattleCameraEye.vz;
        Square0(&vecA, &vecA);
        vecB.vx = g_BattleCamera.wantedLookAt.vx - g_BattleCameraLookAt.vx;
        vecB.vy = g_BattleCamera.wantedLookAt.vy - g_BattleCameraLookAt.vy;
        vecB.vz = g_BattleCamera.wantedLookAt.vz - g_BattleCameraLookAt.vz;
        Square0(&vecB, &vecB);
        if (SquareRoot0(vecA.vx + vecA.vy + vecA.vz) < BATTLE_SPRITE_CAMERA_SETTLED_DISTANCE) {
            if (SquareRoot0(vecB.vx + vecB.vy + vecB.vz) < BATTLE_SPRITE_CAMERA_SETTLED_DISTANCE) {
                break;
            }
        }
        pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode - 2;
        break;
    case BATTLE_SPRITE_OP_WAIT_EXTRA_ACTOR_TICK:
        pSpriteData->animScriptWaitTimer++;
        if (g_BattleActorDelayCounter != 0) {
            g_BattleActorDelayCounter--;
            break;
        }
        pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode - 2;
        break;
    case BATTLE_SPRITE_OP_LOAD_EXTRA_ACTOR_FILES:
        BattleScriptLoadExtraActorFiles(pSpriteData, pArgs);
        g_BattleDelayCounter = 0;
        break;
    case BATTLE_SPRITE_OP_FREE_EXTRA_ACTOR:
        BattleScriptFreeExtraActor(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_COMMAND_EXTRA_ACTOR:
        BattleScriptCommandExtraActor(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_SET_DEBUG_SPRITE:
        if (BATTLE_DEBUG_TABLE != -1) {
            g_BattleDebugSprite = pSpriteData;
        }
        break;
    case BATTLE_SPRITE_OP_CLEAR_DEBUG_SPRITE:
        if (BATTLE_DEBUG_TABLE != -1) {
            g_BattleDebugSprite = NULL;
        }
        break;
    case BATTLE_SPRITE_OP_CENTER_SPRITE_GEOM_OFFSET:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= BATTLE_SCRIPT_FLAG_CENTERS_GEOM_OFFSET;
        break;
    case BATTLE_SPRITE_OP_NEXT_TARGET:
        BattleAdvanceToNextTarget(pSpriteData);
        break;
    case BATTLE_SPRITE_OP_COPY_FRAME_TEXTURE:
        BattleScriptCopyFrameTexture(pSpriteData);
        break;
    case BATTLE_SPRITE_OP_START_COLOR_TINT:
        BattleScriptStartColorTint(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_DISOWN_WORK_LIST_ENTRIES:
        pSpriteData->flags_0xAC.flags &= ~BATTLE_SCRIPT_FLAG_AC_OWNS_WORK_ENTRIES;
        break;
    case BATTLE_SPRITE_OP_UPLOAD_TEXTURES:
        BattleScriptUploadTextures(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_REQUEST_IMAGE_LOAD:
        g_BattleImageLoadPending = 1;
        break;
    case BATTLE_SPRITE_OP_SET_GRAVITY:
        stepSpeed = (s8)pArgs[0] * 2;
        gravityStep = stepSpeed * pSpriteData->motionScale / 0x1000;
        gravityStep <<= 5;
        pSpriteData->gravity = gravityStep;
        pSpriteData->gravity = gravityStep * ((g_AnimScriptExtraTicks + 1) * (g_AnimScriptExtraTicks + 1));
        break;
    case BATTLE_SPRITE_OP_PLAY_ANIMATION:
        if (pSpriteData->pDefaultAnimFile != NULL) {
            SpritePlayAnimation(pSpriteData, pArgs[0]);
        }
        break;
    case BATTLE_SPRITE_OP_CENTER_GEOM_OFFSET:
        SetGeomOffset(BATTLE_DISP_WIDTH / 2, BATTLE_DISP_HEIGHT / 2);
        break;
    case BATTLE_SPRITE_OP_RESTORE_GEOM_OFFSET:
        SetGeomOffset(BATTLE_GEOM_OFFSET_X, BATTLE_GEOM_OFFSET_Y);
        break;
    case BATTLE_SPRITE_OP_SET_OFFSET_FROM_PART:
        pBase = pSpriteData->pBase;
        if (pBase != NULL) {
            if (pSpriteData->type == 1) {
                if (pBase->pDirTransforms != NULL) {
                    pBase->offsetY =
                        ((BattleJointTransform*)pSpriteData->pBase->pDirTransforms)[pArgs[0]].translationY;
                    pSpriteData->pBase->offsetX =
                        ((BattleJointTransform*)pSpriteData->pBase->pDirTransforms)[pArgs[0]].translationX;
                }
            }
        }
        break;
    case BATTLE_SPRITE_OP_REQUEST_STAGE_ACTOR_ANIM:
        BattleRequestStageActorAnim(pSpriteData);
        break;
    case BATTLE_SPRITE_OP_DRAW_MODEL_PARTS:
        BattleSetSpriteModelPartsDraw(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_OFFSET_FRAME_CLUTS:
        BattleScriptOffsetFrameCluts(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_PLAY_SLOT_ANIMATION:
        BattleScriptPlaySpriteAnimation(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_SET_STEP_X:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.x = stepSpeed * pSpriteData->motionScale / 0x1000 << 8;
        break;
    case BATTLE_SPRITE_OP_ADD_STEP_X:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.x += stepSpeed * pSpriteData->motionScale / 0x1000 << 8;
        break;
    case BATTLE_SPRITE_OP_SET_STEP_Z:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.z = stepSpeed * pSpriteData->motionScale / 0x1000 << 12;
        break;
    case BATTLE_SPRITE_OP_ADD_STEP_Z:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.z += stepSpeed * pSpriteData->motionScale / 0x1000 << 8;
        break;
    case BATTLE_SPRITE_OP_SET_STEP_Y:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.y = stepSpeed * pSpriteData->motionScale / 0x1000 << 12;
        break;
    case BATTLE_SPRITE_OP_ADD_STEP_Y:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.y += stepSpeed * pSpriteData->motionScale / 0x1000 << 8;
        break;
    case BATTLE_SPRITE_OP_STOP_AT_GROUND:
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~BATTLE_SCRIPT_FLAG_IGNORES_GROUND;
        BattleActorUpdateGroundHeightAndTriangle(pSpriteData);
        break;
    case BATTLE_SPRITE_OP_IGNORE_GROUND:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= BATTLE_SCRIPT_FLAG_IGNORES_GROUND;
        break;
    case BATTLE_SPRITE_OP_USE_LINKED_OT_DEPTH:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= BATTLE_SCRIPT_FLAG_USES_LINKED_OT_DEPTH;
        break;
    case BATTLE_SPRITE_OP_CLEAR_USE_LINKED_OT_DEPTH:
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~BATTLE_SCRIPT_FLAG_USES_LINKED_OT_DEPTH;
        break;
    case BATTLE_SPRITE_OP_OFFSET_OT_BY_PLANE:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= BATTLE_SCRIPT_FLAG_OFFSETS_OT_BY_PLANE;
        break;
    case BATTLE_SPRITE_OP_CLEAR_OFFSET_OT_BY_PLANE:
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~BATTLE_SCRIPT_FLAG_OFFSETS_OT_BY_PLANE;
        break;
    case BATTLE_SPRITE_OP_FACE_TARGET:
        BattleActorFaceTarget(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_STEER_TOWARD_TARGET:
        BattleSteerActorStepTowardTarget(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_STEP_TOWARD_TARGET:
        BattleActorSetStepTowardTarget(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_COPY_LINKED_STEP:
        BattleActorCopyLinkedStep(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_REMOVE_TASKS:
        WorkListsRemoveEntriesForData(pSpriteData->pAnimTask);
        break;
    case BATTLE_SPRITE_OP_SET_POSITION:
        BattleScriptLoadFixed3(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_SET_TARGET_POSITION:
        BattleReadScriptHalfwords3(&pSpriteData->targetX, pArgs);
        break;
    case BATTLE_SPRITE_OP_SET_BASE_VECTOR_44:
        BattleReadScriptHalfwords3((s16*)((u8*)pSpriteData->pBase + 0x44), pArgs);
        break;
    case BATTLE_SPRITE_OP_SET_BASE_VECTOR_4C:
        BattleReadScriptHalfwords3((s16*)((u8*)pSpriteData->pBase + 0x4C), pArgs);
        break;
    case BATTLE_SPRITE_OP_ADD_BASE_VECTOR_44:
        BattleScriptAddHalfwords3((s16*)((u8*)pSpriteData->pBase + 0x44), pArgs);
        break;
    case BATTLE_SPRITE_OP_ADD_BASE_VECTOR_4C:
        BattleScriptAddHalfwords3((s16*)((u8*)pSpriteData->pBase + 0x4C), pArgs);
        break;
    case BATTLE_SPRITE_OP_SHATTER_MODEL:
        BattleScriptShatterModel(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_CREATE_WAVE:
        BattleScriptCreateWave(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_START_SCREEN_SHATTER:
        BattleStartScreenShatter(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_SCALE_STEP:
        scale = (s8)pArgs[0] * 4;
        pSpriteData->step.x = pSpriteData->step.x * scale / 0x100;
        pSpriteData->step.y = pSpriteData->step.y * scale / 0x100;
        pSpriteData->step.z = pSpriteData->step.z * scale / 0x100;
        break;
    case BATTLE_SPRITE_OP_DRAW_AT_BACK:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= BATTLE_SCRIPT_FLAG_DRAWN_AT_BACK;
        break;
    case BATTLE_SPRITE_OP_IGNORE_BASE_MATRIX:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= BATTLE_SCRIPT_FLAG_IGNORES_BASE_MATRIX;
        break;
    case BATTLE_SPRITE_OP_SUSPEND_ACTOR_SPRITES:
        g_BattleActorSpritesSuspended = 1;
        break;
    case BATTLE_SPRITE_OP_BLACK_OUT_STAGE:
        g_BattleStageDrawSuppressed = 1;
        g_BattleSavedDrawEnvIsbg = g_BattleStateWork.buffers[0].drawEnv.isbg;
        g_BattleSavedDrawEnvColor[0] = g_BattleStateWork.buffers[0].drawEnv.r0;
        g_BattleSavedDrawEnvColor[1] = g_BattleStateWork.buffers[0].drawEnv.g0;
        g_BattleSavedDrawEnvColor[2] = g_BattleStateWork.buffers[0].drawEnv.b0;
        g_BattleStateWork.buffers[1].drawEnv.isbg = 1;
        g_BattleStateWork.buffers[0].drawEnv.isbg = 1;
        g_BattleStateWork.buffers[0].drawEnv.r0 = 0;
        g_BattleStateWork.buffers[1].drawEnv.r0 = 0;
        g_BattleStateWork.buffers[0].drawEnv.g0 = 0;
        g_BattleStateWork.buffers[1].drawEnv.g0 = 0;
        g_BattleStateWork.buffers[0].drawEnv.b0 = 0;
        g_BattleStateWork.buffers[1].drawEnv.b0 = 0;
        break;
    case BATTLE_SPRITE_OP_RESUME_ACTOR_SPRITES:
        g_BattleActorSpritesSuspended = 0;
        break;
    case BATTLE_SPRITE_OP_RESTORE_STAGE:
        g_BattleStageDrawSuppressed = 0;
        g_BattleStateWork.buffers[1].drawEnv.isbg = g_BattleSavedDrawEnvIsbg;
        g_BattleStateWork.buffers[0].drawEnv.isbg = g_BattleSavedDrawEnvIsbg;
        g_BattleStateWork.buffers[0].drawEnv.r0 = g_BattleSavedDrawEnvColor[0];
        g_BattleStateWork.buffers[1].drawEnv.r0 = g_BattleSavedDrawEnvColor[0];
        g_BattleStateWork.buffers[0].drawEnv.g0 = g_BattleSavedDrawEnvColor[1];
        g_BattleStateWork.buffers[1].drawEnv.g0 = g_BattleSavedDrawEnvColor[1];
        g_BattleStateWork.buffers[0].drawEnv.b0 = g_BattleSavedDrawEnvColor[2];
        g_BattleStateWork.buffers[1].drawEnv.b0 = g_BattleSavedDrawEnvColor[2];
        break;
    case BATTLE_SPRITE_OP_MOVE_TO_CAMERA_LOOK_AT:
        pSpriteData->position.x = g_BattleCameraLookAt.vx << 16;
        pSpriteData->position.y = g_BattleCameraLookAt.vy << 16;
        pSpriteData->position.z = g_BattleCameraLookAt.vz << 16;
        break;
    case BATTLE_SPRITE_OP_RESET_FLIPS:
        pSpriteData->flags_0xAC.flags &= ~BATTLE_SCRIPT_FLAG_AC_FRAME_FLIPPED;
        pSpriteData->flags_0xAC.flags &= ~BATTLE_SCRIPT_FLAG_AC_MIRRORED;
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~BATTLE_SCRIPT_FLAG_FLIP_X;
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~BATTLE_SCRIPT_FLAG_FLIP_Y;
        break;
    case BATTLE_SPRITE_OP_RESET_FLIPS_AND_DIRECTION:
        pSpriteData->flags_0xAC.flags &= ~BATTLE_SCRIPT_FLAG_AC_FRAME_FLIPPED;
        pSpriteData->flags_0xAC.flags &= ~BATTLE_SCRIPT_FLAG_AC_MIRRORED;
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~BATTLE_SCRIPT_FLAG_FLIP_X;
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~BATTLE_SCRIPT_FLAG_FLIP_Y;
        SpriteSetDirection(pSpriteData, 0);
        break;
    case BATTLE_SPRITE_OP_SET_DIRECTION:
        SpriteSetDirection(pSpriteData, (s8)pArgs[0] << 4);
        break;
    case BATTLE_SPRITE_OP_TURN_STEP_Z:
        BattleActorRotateStepZ(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_ROTATE_Z_FROM_STEP:
        BattleSetRotationZFromVelocity(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_ROTATE_X_FROM_STEP:
        BattleSetRotationXFromVelocity(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_ADD_ROTATION_X:
        pBase = pSpriteData->pBase;
        if (pBase != NULL) {
            pBase->rotation.x = pBase->rotation.x + (s8)pArgs[0];
            BATTLE_SCRIPT_FLAGS(pSpriteData) |= BATTLE_SCRIPT_FLAG_TRANSFORM_DIRTY;
        }
        break;
    case BATTLE_SPRITE_OP_ADD_ROTATION_Y:
        pBase = pSpriteData->pBase;
        if (pBase != NULL) {
            pBase->rotation.y = pBase->rotation.y + (s8)pArgs[0];
            BATTLE_SCRIPT_FLAGS(pSpriteData) |= BATTLE_SCRIPT_FLAG_TRANSFORM_DIRTY;
        }
        break;
    case BATTLE_SPRITE_OP_ADD_ROTATION_Z:
        pBase = pSpriteData->pBase;
        if (pBase != NULL) {
            pBase->rotation.z = pBase->rotation.z + (s8)pArgs[0];
            BATTLE_SCRIPT_FLAGS(pSpriteData) |= BATTLE_SCRIPT_FLAG_TRANSFORM_DIRTY;
        }
        break;
    case BATTLE_SPRITE_OP_ROTATE_FROM_STEP:
        BattleSetRotationFromVelocity(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_REVERSE_DIRECTION:
        pSpriteData->direction += 0x800;
        pSpriteData->step.x = -pSpriteData->step.x;
        pSpriteData->step.y = -pSpriteData->step.y;
        pSpriteData->step.z = -pSpriteData->step.z;
        break;
    case BATTLE_SPRITE_OP_CREATE_TRAIL:
        SpriteEnsureDirTransforms(pSpriteData);
        BattleCreateTrailTask(pSpriteData, AnimScriptResolveVariablePointer(pSpriteData, pArgs));
        break;
    case BATTLE_SPRITE_OP_CREATE_SPRITE_ROW:
        BattleEffectCreateSpriteRow(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_CREATE_SPRITE_SCROLL:
        BattleEffectCreateSpriteScroll(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_REMOVE_TRAIL:
        pWork = TimerWorkListFindEntryForDataAndCallback(pSpriteData->pAnimTask, BattleUpdateTrailTask);
        if (pWork != NULL) {
            pWork->onFreeCallback(pWork);
        }
        break;
    case BATTLE_SPRITE_OP_START_SPRITE_FOLLOW:
        BattleCreateSpriteFollowTask(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_STOP_SPRITE_FOLLOWS:
        while ((pWork = TimerWorkListFindEntryByCallback(BattleUpdateSpriteFollowTask)) != NULL) {
            pWork->onFreeCallback(pWork);
        }
        break;
    case BATTLE_SPRITE_OP_DRAW_LINE_TO_LINKED:
        BattleSetLinkedSpriteLineDraw(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_START_POLAR_MOTION:
        BattleStartSpritePolarMotionTask(pSpriteData);
        break;
    case BATTLE_SPRITE_OP_DRAW_STEP_LINE:
        BattleSetSpriteLineDraw(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_FOCUS_CAMERA_ON_ACTING:
        BattleFocusCameraOnSlots(1 << SPRITE_SLOT(g_BattleActingSprite));
        break;
    case BATTLE_SPRITE_OP_FOCUS_CAMERA_ON_ACTING_AND_ACTORS:
        BattleFocusCameraOnSlots((1 << SPRITE_SLOT(g_BattleActingSprite)) | g_BattleActorSlotMask);
        break;
    case BATTLE_SPRITE_OP_FOCUS_CAMERA_ON_TARGET:
        BattleFocusCameraOnSlots(1 << SPRITE_SLOT(pSpriteData->pTargetEntitySprite));
        break;
    case BATTLE_SPRITE_OP_FOCUS_CAMERA_ON_ACTORS:
        BattleFocusCameraOnSlots(g_BattleActorSlotMask);
        break;
    case BATTLE_SPRITE_OP_FOCUS_CAMERA_ON_ACTING_AND_TARGET:
        pAnimSprite = g_BattleActingSprite;
        BattleFocusCameraOnSlots((1 << SPRITE_SLOT(pSpriteData->pTargetEntitySprite)) |
                            (1 << SPRITE_SLOT(pAnimSprite)));
        break;
    case BATTLE_SPRITE_OP_CLEAR_DIR_TRANSFORMS:
        pSpriteData->skipsDroppedFrameTransforms = 1;
        BattleClearSpriteDirectionTransforms(pSpriteData, pArgs);
        break;
    case BATTLE_SPRITE_OP_NOP:
        break;
    }
}

// Uploads the current frame's texture and CLUT into the sprite's own slots: the
// 8x8 tile at the frame descriptor's texture-page rectangle goes to (0x3F0,0x1F0)
// and its CLUT to (0x3F0,0x1EE).
void BattleScriptCopyFrameTexture(SpriteData* pSpriteData) {
    RECT rect;
    SpriteFrameData* pFrame;
    s16 texPage;
    s16 clut;

    pFrame = pSpriteData->pBase->pCurRenderFramesData;
    texPage = pFrame->texPage;
    rect.x = (pFrame->texX >> 2) + ((texPage & 0xF) << 6);
    rect.y = pFrame->texY + ((texPage << 4) & 0x100);
    rect.w = 8;
    rect.h = 8;
    MoveImage(&rect, BATTLE_FRAME_VRAM_X, BATTLE_FRAME_TEXPAGE_VRAM_Y);
    clut = pFrame->clutID;
    rect.w = 0x10;
    rect.h = 1;
    rect.x = clut & 0x3F;
    rect.y = (clut >> 6) & 0x1FF;
    MoveImage(&rect, BATTLE_FRAME_VRAM_X, BATTLE_FRAME_CLUT_VRAM_Y);
}

void BattleGetActorJointMatrix(SpriteData* pSpriteData, s32 index, MATRIX* pMatrix) {
    BattleJointTransform* pTransform;
    SVECTOR rot;
    s32 x;
    s32 y;
    s16 scale;

    if (pSpriteData->pBase == NULL) {
        return;
    }
    pTransform = (BattleJointTransform*)(index * sizeof(BattleJointTransform) +
                                             (mem_addr)pSpriteData->pBase->pDirTransforms);
    y = pTransform->translationY;
    x = pTransform->translationX;
    if (((u32)pSpriteData->flags_0xAC.flags >> 2) & 1) {
        x = -x;
    }
    scale = pSpriteData->scale;
    y = (y * scale) / 0x1000;
    x = (x * scale) / 0x1000;
    rot.vx = pTransform->rotationX;
    rot.vy = ((BattleJointTransform*)pSpriteData->pBase->pDirTransforms)[index].rotationY;
    rot.vz = ((BattleJointTransform*)pSpriteData->pBase->pDirTransforms)[index].rotationZ;
    RotMatrix(&rot, pMatrix);
    pMatrix->t[0] = pSpriteData->pBase->transformMatrix.t[0] + x;
    pMatrix->t[1] = pSpriteData->pBase->transformMatrix.t[1] + y;
    pMatrix->t[2] = pSpriteData->pBase->transformMatrix.t[2];
    SetMulMatrix(pMatrix, &pSpriteData->pBase->transformMatrix);
}
void BattleReadTrailPoints(SpriteData* pSpriteData, SVECTOR* pOut) {
    s32 i;
    s32 x;
    s32 y;
    BattleJointTransform* pTransform;

    if (pSpriteData->type != 1) {
        return;
    }
    if (pSpriteData->pBase == NULL) {
        return;
    }
    if (pSpriteData->pBase->pDirTransforms == NULL) {
        return;
    }
    for (i = 0; i != BATTLE_TRAIL_SEGMENTS; i++, pOut++) {
        pTransform = (BattleJointTransform*)(g_BattleTrailTransformIndices[i] * sizeof(BattleJointTransform) +
                                                 (mem_addr)pSpriteData->pBase->pDirTransforms);
        x = pTransform->translationX;
        y = pTransform->translationY;
        if (SPRITE_BITS(pSpriteData)->mirrored) {
            x = -x;
        }
        x = (x * pSpriteData->scale) / 0x2000;
        y = (y * pSpriteData->scale) / 0x2000;
        pOut->vx = x;
        pOut->vy = y;
        pOut->vz = 0;
    }
}

// The far screen edge of the last trail quad, which is the near edge of the next one:
// two screen pairs, one per corner of that edge.
extern u16 g_BattleTrailEdgeX0;
extern u16 g_BattleTrailEdgeY0;
extern u16 g_BattleTrailEdgeX1;
extern u16 g_BattleTrailEdgeY1;

// The trail's per-segment renderer: one LINE_F2 for the segment and one textured POLY_FT4
// for the ribbon quad, whose far corners it leaves in g_BattleTrailEdge* for the next call.
// Three spellings below are load-bearing, not style - each one is the only shape whose
// register allocation matches (the unit is -G0 cdk with instruction scheduling on):
// - `count` is read into a local before the clut store, which is what puts the count in v1
//   and the clut value in the bnez delay slot;
// - `clut` and the two edges are named locals stored after the rgb group, not inline calls;
// - xEdge and yEdge are computed in two statements (sin/cos, then the 8192 scale).
void BattleDrawTrailSegment(VECTOR* pFrom, VECTOR* pTo) {
    LINE_F2* pLine;
    POLY_FT4* pQuad;
    SVECTOR from;
    SVECTOR to;
    long sxy2;  // RotTransPers3's third screen pair, which this quad does not use;
    long flags; // it is also the depth output, so the same slot is passed twice
    s32 abr;
    s32 depth;
    s32 angle;
    s32 dy;
    s32 dx;
    s32 yEdge;
    s32 xEdge;
    s32 radius;
    u16 clut;
    s32 count;
    u8* pLineBuf;
    u8* pQuadBuf;

    if (pFrom->vx == pTo->vx && pFrom->vy == pTo->vy && pFrom->vz == pTo->vz) {
        return;
    }
    from.vx = (u16)pFrom->vx;
    from.vy = (u16)pFrom->vy;
    from.vz = (u16)pFrom->vz;
    to.vx = (u16)pTo->vx;
    to.vy = (u16)pTo->vy;
    to.vz = (u16)pTo->vz;
    pLineBuf = g_GfxCurWorkBuffer;
    if (pLineBuf + sizeof(LINE_F2) >= g_GfxCurWorkBufferEnd) {
        return;
    }
    pLine = (LINE_F2*)pLineBuf;
    g_GfxCurWorkBuffer = pLineBuf + sizeof(LINE_F2);
    SetLineF2(pLine);
    abr = g_BattleTrailSemiTrans[0];
    if (abr != 0) {
        abr--;
        SetSemiTrans(pLine, 1);
    } else {
        SetSemiTrans(pLine, 0);
    }
    pLine->r0 = 0xF0;
    pLine->g0 = 0xF0;
    pLine->b0 = 0xF0;
    if (g_BattleTrailArgs[g_BattleTrailSegmentCount.count / 8] != 0) {
        depth = 2;
    } else {
        depth = -2;
    }
    depth += g_BattleTrailOtDepth[0];
    RotTransPers3(&from, &to, &from, (long*)&pLine->x0, (long*)&pLine->x1, &sxy2, &sxy2, &flags);
    if ((u32)(depth - 1) >= BATTLE_TRAIL_OT_DEPTH_MAX) {
        return;
    }
    radius = g_BattleTrailRadius[0];
    dx = pLine->x1 - pLine->x0;
    dy = pLine->y1 - pLine->y0;
    angle = ratan2(dy, dx) + 0x400;
    xEdge = rsin(angle);
    xEdge = (xEdge * radius) / 0x2000;
    yEdge = rcos(angle);
    yEdge = (yEdge * radius) / 0x2000;
    pQuadBuf = g_GfxCurWorkBuffer;
    if (pQuadBuf + sizeof(POLY_FT4) >= g_GfxCurWorkBufferEnd) {
        return;
    }
    pQuad = (POLY_FT4*)pQuadBuf;
    g_GfxCurWorkBuffer = pQuadBuf + sizeof(POLY_FT4);
    SetPolyFT4(pQuad);
    SetShadeTex(pQuad, 1);
    pQuad->u0 = (g_BattleTrailSegmentCount.bytes[0] & 7) - 0x40;
    pQuad->v0 = 0xF0;
    pQuad->u1 = (g_BattleTrailSegmentCount.bytes[0] & 7) - 0x3F;
    pQuad->v1 = 0xF0;
    pQuad->u2 = (g_BattleTrailSegmentCount.bytes[0] & 7) - 0x40;
    pQuad->v2 = 0xF7;
    pQuad->u3 = (g_BattleTrailSegmentCount.bytes[0] & 7) - 0x3F;
    pQuad->v3 = 0xF7;
    pQuad->tpage = GetTPage(0, abr, BATTLE_FRAME_VRAM_X, BATTLE_FRAME_TEXPAGE_VRAM_Y);
    clut = GetClut(BATTLE_FRAME_VRAM_X, BATTLE_FRAME_CLUT_VRAM_Y);
    pQuad->r0 = 0xF0;
    pQuad->g0 = 0xF0;
    pQuad->b0 = 0xF0;
    count = g_BattleTrailSegmentCount.count;
    pQuad->clut = clut;
    if (count == 0) {
        pQuad->x0 = (u16)pLine->x0 - xEdge;
        pQuad->y0 = (u16)pLine->y0 - yEdge;
        pQuad->x1 = (u16)pLine->x0 + xEdge;
        pQuad->y1 = (u16)pLine->y0 + yEdge;
    } else {
        pQuad->x0 = g_BattleTrailEdgeX0;
        pQuad->y0 = g_BattleTrailEdgeY0;
        pQuad->x1 = g_BattleTrailEdgeX1;
        pQuad->y1 = g_BattleTrailEdgeY1;
    }
    pQuad->x2 = (u16)pLine->x1 - xEdge;
    g_BattleTrailEdgeX0 = pQuad->x2;
    pQuad->y2 = (u16)pLine->y1 - yEdge;
    g_BattleTrailEdgeY0 = pQuad->y2;
    pQuad->x3 = (u16)pLine->x1 + xEdge;
    g_BattleTrailEdgeX1 = pQuad->x3;
    pQuad->y3 = (u16)pLine->y1 + yEdge;
    g_BattleTrailEdgeY1 = pQuad->y3;
    AddPrim(&g_GfxCurOT[depth], pQuad);
    g_BattleTrailSegmentCount.count++;
}

// The trail renderer's per-frame tick: it publishes the direction-transform task's state
// through the four globals the trail quads read back, re-fills the cached corners when the
// sprite's animation frame changed, and lerps the last four corners halfway to the target.
// The head reads the two sprite halfwords BEFORE the first store on purpose - cdk's
// scheduler only keeps them above it when the source reads them there.
void BattleUpdateTrailTask(WorkListEntry* pWork) {
    BattleTrailTask* pTask;
    SpriteData* pSpriteData;
    u16 radius;
    u16 otDepth;
    u32 frame;
    u32 curFrame;
    s32 mode;
    s32 i;

    pTask = pWork->pData;
    pSpriteData = pTask->pSpriteData;
    g_BattleTrailArgs = pTask->pArgs;
    radius = pTask->radius;
    // Both halfwords are read unsigned: the struct declares them s16, retail uses `lhu`.
    otDepth = *(u16*)&pSpriteData->otDepth;
    frame = *(u16*)&pSpriteData->curSpriteFrame;
    g_BattleTrailRadius[0] = radius;
    g_BattleTrailSemiTrans[0] = pTask->semiTrans;
    curFrame = pTask->curSpriteFrame;
    g_BattleTrailOtDepth[0] = otDepth;
    if (frame != curFrame) {
        pTask->curSpriteFrame = frame;
        BattleReadTrailPoints(pSpriteData, pTask->targetPos);
    }
    for (i = 1; i != BATTLE_TRAIL_SEGMENTS; i++) {
        pTask->curPos[i].vx = pTask->curPos[i].vx + (pTask->targetPos[i].vx - pTask->curPos[i].vx) / 2;
        pTask->curPos[i].vy = pTask->curPos[i].vy + (pTask->targetPos[i].vy - pTask->curPos[i].vy) / 2;
        pTask->curPos[i].vz = pTask->curPos[i].vz + (pTask->targetPos[i].vz - pTask->curPos[i].vz) / 2;
    }
    pTask->curPos[0].vx = pTask->targetPos[0].vx;
    pTask->curPos[0].vy = pTask->targetPos[0].vy;
    pTask->curPos[0].vz = pTask->targetPos[0].vz;
    if (pTask->animId == (s8)pTask->pSpriteData->flags_0xAC.bytes[3]) {
        mode = ((u32)pTask->pSpriteData->flags_0xA8 >> 28) & 3;
        if (mode != 0) {
            if (mode != 1) {
                return;
            }
        }
    }
    pTask->timerTask.onFreeCallback(pTask);
}

void BattleDrawTrailTask(WorkListEntry* pWork) {
    BattleTrailTask* pTask;

    pTask = pWork->pData;
    SpriteLoadGteTransform(pTask->pSpriteData);
    BattleEmitTrailSegments(BATTLE_TRAIL_SEGMENTS, pTask->curPos, BattleDrawTrailSegment);
}

void BattleCreateTrailTask(SpriteData* pSpriteData, u8* pArgs) {
    BattleTrailTask* pTask;

    pTask = WorkListsAddTasks(sizeof(BattleTrailTask), pSpriteData->pAnimTask, BattleUpdateTrailTask,
                              BattleDrawTrailTask, NULL);
    pTask->pSpriteData = pSpriteData;
    // Read as unsigned: curSpriteFrame is s16 in the struct but -1 is a valid frame
    pTask->curSpriteFrame = *(u16*)&pSpriteData->curSpriteFrame;
    pTask->animId = *(s8*)((u8*)pSpriteData + 0xAF);
    pTask->pArgs = pArgs;
    pTask->semiTrans = *(u8*)((u8*)pSpriteData + 0x3C) >> 5;
    if (pArgs[0] == 0) {
        pTask->radius = BATTLE_TRAIL_RADIUS_DEFAULT;
    } else {
        pTask->radius = pArgs[0];
    }
    BattleReadTrailPoints(pSpriteData, pTask->curPos);
    BattleReadTrailPoints(pSpriteData, pTask->targetPos);
}
long BattleSpriteDistanceToTarget(SpriteData* pSpriteData) {
    BattleActorSprite* pSprite = (BattleActorSprite*)pSpriteData;
    VECTOR delta;
    VECTOR squared;

    delta.vx = pSprite->targetPosition.x - pSprite->position.parts.xWhole;
    delta.vy = pSprite->targetPosition.y - pSprite->position.parts.yWhole;
    delta.vz = pSprite->targetPosition.z - pSprite->position.parts.zWhole;
    Square0(&delta, &squared);
    return SquareRoot0(squared.vx + squared.vz + squared.vy);
}

void BattleUpdateDistanceWaitTask(WorkListEntry* pWork) {
    BattleDistanceWaitTask* pTask = (BattleDistanceWaitTask*)pWork;
    SpriteData* pSpriteData = pTask->pSpriteData;
    s32 prevDistance = pTask->distance;
    u8 isDone = 0;

    pTask->distance = BattleSpriteDistanceToTarget(pSpriteData);
    if (prevDistance < pTask->distance || pTask->distance < pTask->minDistance) {
        isDone = 1;
        pSpriteData->pSpriteBytecode = pTask->pSpriteBytecode;
        pSpriteData->animScriptWaitTimer = 1;
    }
    if (pSpriteData->animScriptWaitTimer == 0) {
        isDone = 1;
    }
    if ((s8)pSpriteData->flags_0xAC.bytes[3] != pTask->animId) {
        isDone = 1;
    }
    if (isDone) {
        pTask->timerEntry.onFreeCallback(pTask);
    }
}

BattleDistanceWaitTask* BattleCreateActorDistanceWaitTask(SpriteData* pSpriteData, s32 minDistance,
                                                              void* pSpriteBytecode) {
    BattleDistanceWaitTask* pTask;

    pTask = (BattleDistanceWaitTask*)TimerWorkListAllocateTask(
        pSpriteData->pAnimTask, sizeof(BattleDistanceWaitTask) - sizeof(WorkListEntry));
    TimerWorkListSetTaskCallback(pTask, BattleUpdateDistanceWaitTask);
    pTask->pSpriteData = pSpriteData;
    pTask->distance = BattleSpriteDistanceToTarget(pSpriteData);
    pTask->minDistance = minDistance;
    pTask->pSpriteBytecode = pSpriteBytecode;
    pTask->animId = (s8)pSpriteData->flags_0xAC.bytes[3];
    pSpriteData->flags_0xAC.flags |= 0x20;
    return pTask;
}
// The early returns leave the result unset, as retail does.
DVECTOR BattleGetActorJointOffset(SpriteData* pSpriteData, s32 index) {
    DVECTOR offset;

    if (pSpriteData->pBase == NULL) {
        return;
    }
    if (pSpriteData->type != 1) {
        return;
    }
    if (pSpriteData->pBase->pDirTransforms == NULL) {
        return;
    }
    offset.vy = (s8)(pSpriteData->pBase->pDirTransforms->dirTransforms + index)->translationY;
    offset.vx = (s8)(pSpriteData->pBase->pDirTransforms->dirTransforms + index)->translationX;
    if ((((u32)pSpriteData->flags_0xAC.flags) >> 2) & 1) {
        offset.vx = -offset.vx;
    }
    offset.vy = offset.vy * pSpriteData->scale / 4096;
    offset.vx = offset.vx * pSpriteData->scale / 4096;
    return offset;
}

DVECTOR BattleGetActorJointPoint(SpriteData* pSpriteData, s32 index) {
    DVECTOR point;

    point = BattleGetActorJointOffset(pSpriteData, index);
    point.vx += pSpriteData->position.x >> 16;
    point.vy += pSpriteData->position.y >> 16;
    return point;
}

void BattleUpdateSpriteFollowTask(BattleSpriteFollowTask* pTask) {
    DVECTOR sourcePoint;
    DVECTOR targetPoint;
    DVECTOR delta;
    SpriteData* pSpriteData;
    s32 mode;

    pSpriteData = pTask->pSpriteData->pTargetEntitySprite;
    sourcePoint = BattleGetActorJointPoint(pTask->pSpriteData, pTask->sourceJoint);
    targetPoint = BattleGetActorJointPoint(pSpriteData, pTask->targetJoint);
    delta.vx = sourcePoint.vx - targetPoint.vx;
    delta.vy = sourcePoint.vy - targetPoint.vy;
    pSpriteData->position.x += delta.vx << 16;
    pSpriteData->position.y += delta.vy << 16;
    if (pTask->animId == (s8)pTask->pSpriteData->flags_0xAC.bytes[3]) {
        mode = ((u32)pTask->pSpriteData->flags_0xA8 >> 28) & 3;
        if (mode != 0) {
            if (mode != 1) {
                return;
            }
        }
    }
    pTask->timerEntry.onFreeCallback(pTask);
}

BattleSpriteFollowTask* BattleCreateSpriteFollowTask(SpriteData* pSpriteData, u8* pArgs) {
    BattleSpriteFollowTask* pTask;

    pTask = (BattleSpriteFollowTask*)TimerWorkListAllocateTask(
        pSpriteData->pAnimTask, sizeof(BattleSpriteFollowTask) - sizeof(WorkListEntry));
    TimerWorkListSetTaskCallback(pTask, BattleUpdateSpriteFollowTask);
    pTask->pSpriteData = pSpriteData;
    pTask->pTargetSprite = pSpriteData->pTargetEntitySprite;
    // Read unsigned: the frame the follow starts on is a 16-bit value
    pTask->curSpriteFrame = (u16)pSpriteData->curSpriteFrame;
    pTask->animId = (s8)pSpriteData->flags_0xAC.bytes[3];
    pTask->sourceJoint = pArgs[0] & 0xF;
    pTask->targetJoint = pArgs[0] >> 4;
    BattleUpdateSpriteFollowTask(pTask);
    return pTask;
}
void BattleUpdateSpritePolarMotionTask(WorkListEntry* pWork) {
    MATRIX matrix;
    SVECTOR forward;
    SVECTOR angles;
    VECTOR position;
    SpriteData* pSpriteData;

    pSpriteData = pWork->pData;
    AnimScriptTick(pSpriteData);
    angles.vy = pSpriteData->step.y >> 13;
    angles.vz = pSpriteData->step.z >> 13;
    angles.vx = 0;
    forward.vx = SpriteScaleValue(pSpriteData, pSpriteData->step.x >> 13);
    forward.vy = 0;
    forward.vz = 0;
    RotMatrix(&angles, &matrix);
    ApplyMatrix(&matrix, &forward, &position);
    position.vx += pSpriteData->targetX;
    position.vy += pSpriteData->targetY;
    position.vz += pSpriteData->targetZ;
    pSpriteData->position.x = position.vx << 16;
    pSpriteData->position.y = position.vy << 16;
    pSpriteData->position.z = position.vz << 16;
    if (pSpriteData->pSpriteBytecode == NULL) {
        pWork->onFreeCallback(pWork);
    }
}
void BattleStartSpritePolarMotionTask(SpriteData* pSpriteData) {
    AnimTask* pTask;

    pSpriteData->curSpriteFrame = 1;
    pTask = pSpriteData->pAnimTask;
    TimerWorkListSetTaskCallback(&pTask->task1, BattleUpdateSpritePolarMotionTask);
}

// The pBuf variable is load-bearing: it must stay live past the pLine assignment,
// otherwise gcc merges the two and the "move s2,a1" that fills the flag test's
// delay slot disappears (452 bytes, 98.86%).
// The calls are spelled out in both arms on purpose: cross-jumping already merges
// the identical tails into retail's single jal pair, and taking the address at the
// call site (no matrix pointer variable) is what makes cc1 tie %hi and %lo into the
// same register. Selecting the matrix into a variable first gives
// "lui v0,%hi(sym) / addiu s0,v0,%lo(sym)" instead of retail's "lui s0 / addiu s0,s0".
void BattleDrawActorLinePrim(WorkListEntry* pWork) {
    s32 ofs;
    s32 flag;
    s32 otz;
    s32 shift;
    u8* pBuf;
    SpriteData* pSpriteData;
    LINE_F2* pLine;
    DR_TPAGE* pTpage;
    SVECTOR vec;
    u32 abr;

    pSpriteData = pWork->pData;
    if ((u16)pSpriteData->curSpriteFrame != 0) {
        return;
    }
    pBuf = g_GfxCurWorkBuffer;
    if (pBuf + 0x10 >= g_GfxCurWorkBufferEnd) {
        return;
    }
    pLine = (LINE_F2*)pBuf;
    ofs = ((BattleActorSprite*)pSpriteData)->position.parts.xWhole;
    vec.vx = ofs;
    ofs = ((BattleActorSprite*)pSpriteData)->position.parts.yWhole;
    vec.vy = ofs;
    ofs = ((BattleActorSprite*)pSpriteData)->position.parts.zWhole;
    vec.vz = ofs;
    g_GfxCurWorkBuffer = pBuf + 0x10;
    if (pSpriteData->ignoresBaseMatrix) {
        SetRotMatrix(&g_BattleSpriteOwnMatrix);
        SetTransMatrix(&g_BattleSpriteOwnMatrix);
    } else {
        SetRotMatrix(&g_GfxBaseMatrix);
        SetTransMatrix(&g_GfxBaseMatrix);
    }
    otz = RotTransPers(&vec, (s32*)&pLine->x0, &flag, &flag) >> g_GfxOTDepthShift;
    pSpriteData->otDepth = otz;
    shift = (u16)pSpriteData->height + 8;
    vec.vx -= pSpriteData->step.x >> shift;
    vec.vy -= pSpriteData->step.y >> shift;
    vec.vz -= pSpriteData->step.z >> shift;
    RotTransPers(&vec, (s32*)&pLine->x1, &flag, &flag);
    setlen(pLine, 3);
    *(u32*)&pLine->r0 = *(u32*)&pSpriteData->red;
    AddPrim(&g_GfxCurOT[otz], pLine);
    pTpage = (DR_TPAGE*)g_GfxCurWorkBuffer;
    if ((u8*)(pTpage + 1) >= g_GfxCurWorkBufferEnd) {
        return;
    }
    // Reading SpriteData.blendMode here reads the byte into one register and comes out at
    // 99.91%, so the raw byte stays.
    abr = *(u8*)((u8*)pSpriteData + 0x3C) >> 5;
    if (abr == 0) {
        return;
    }
    g_GfxCurWorkBuffer = (u8*)(pTpage + 1);
    setDrawTPage(pTpage, 0, 0, getTPage(0, abr - 1, 0, 0));
    AddPrim(&g_GfxCurOT[otz], pTpage);
}
void BattleSetSpriteLineDraw(SpriteData* pSpriteData, u8* pArgs) {
    AnimTask* pTask;

    pSpriteData->curSpriteFrame = 1;
    pTask = pSpriteData->pAnimTask;
    WorkListSetTaskCallback(&pTask->task2, BattleDrawActorLinePrim);
    pSpriteData->prim = 0x40;
}
void BattleDrawLinkedActorLinePrim(WorkListEntry* pWork) {
    s32 coord;
    s32 ofs;
    SpriteData* pSpriteData;
    SpriteData* pLinked;
    LINE_F2* pLine;
    DR_TPAGE* pTpage;
    SVECTOR vec;
    s32 interp;
    s32 flag;
    s32 otz;
    u32 abr;

    pSpriteData = pWork->pData;
    if ((u16)pSpriteData->curSpriteFrame != 0) {
        return;
    }
    pLine = (LINE_F2*)g_GfxCurWorkBuffer;
    pLinked = pSpriteData->pLinkedSprite;
    if ((u8*)(pLine + 1) >= g_GfxCurWorkBufferEnd) {
        return;
    }
    coord = ((BattleActorSprite*)pSpriteData)->position.parts.xWhole;
    vec.vx = coord;
    coord = ((BattleActorSprite*)pSpriteData)->position.parts.yWhole;
    vec.vy = coord;
    coord = ((BattleActorSprite*)pSpriteData)->position.parts.zWhole;
    vec.vz = coord;
    g_GfxCurWorkBuffer = (u8*)(pLine + 1);
    SetRotMatrix(&g_GfxBaseMatrix);
    SetTransMatrix(&g_GfxBaseMatrix);
    otz = RotTransPers(&vec, (s32*)&pLine->x0, &interp, &interp) >> g_GfxOTDepthShift;
    pSpriteData->otDepth = otz;
    // Retail refills the same vertex from the sprite before overwriting it with
    // the linked sprite's, dead stores included. The first read keeps its own
    // local because retail still holds the projected depth in $v0 there.
    ofs = ((BattleActorSprite*)pSpriteData)->position.parts.xWhole;
    vec.vx = ofs;
    coord = ((BattleActorSprite*)pSpriteData)->position.parts.yWhole;
    vec.vy = coord;
    coord = ((BattleActorSprite*)pSpriteData)->position.parts.zWhole;
    vec.vz = coord;
    coord = ((BattleActorSprite*)pLinked)->position.parts.xWhole;
    vec.vx = coord;
    coord = ((BattleActorSprite*)pLinked)->position.parts.yWhole;
    vec.vy = coord;
    coord = ((BattleActorSprite*)pLinked)->position.parts.zWhole;
    vec.vz = coord;
    RotTransPers(&vec, (s32*)&pLine->x1, &interp, &interp);
    setlen(pLine, 3);
    *(u32*)&pLine->r0 = *(u32*)&pSpriteData->red;
    AddPrim(&g_GfxCurOT[otz], pLine);
    pTpage = (DR_TPAGE*)g_GfxCurWorkBuffer;
    if ((u8*)(pTpage + 1) >= g_GfxCurWorkBufferEnd) {
        return;
    }
    abr = *(u8*)((u8*)pSpriteData + 0x3C) >> 5;
    if (abr == 0) {
        return;
    }
    g_GfxCurWorkBuffer = (u8*)(pTpage + 1);
    setDrawTPage(pTpage, 0, 0, getTPage(0, abr - 1, 0, 0));
    AddPrim(&g_GfxCurOT[otz], pTpage);
}
void BattleSetLinkedSpriteLineDraw(SpriteData* pSpriteData, u8* pArgs) {
    AnimTask* pTask;

    pSpriteData->curSpriteFrame = 1;
    pTask = pSpriteData->pAnimTask;
    WorkListSetTaskCallback(&pTask->task2, BattleDrawLinkedActorLinePrim);
    pSpriteData->prim = 0x40;
}
void BattleScriptLoadExtraActorFiles(SpriteData* pSpriteData, u8* pArgs) {
    u8* pBlock;

    pBlock = HeapAlloc(0x4000, 1);
    SetTempStack(pBlock + 0x3E00);
    g_BattleActorDelayCounter = 0;
    BattleLoadArchiveFilePair(pArgs[0]);
    ResetTempStack();
    HeapFree(pBlock);
}
void BattleScriptFreeExtraActor(SpriteData* pSpriteData, u8* pArgs) {
    u8* pBlock;

    pBlock = HeapAlloc(0x4000, 1);
    SetTempStack(pBlock + 0x3E00);
    BattleFreeActor(BATTLE_SCRIPT_ACTOR_SLOT);
    ResetTempStack();
    HeapFree(pBlock);
}
void BattleScriptCommandExtraActor(SpriteData* pSpriteData, u8* pArgs) {
    u8* pBlock;

    pBlock = HeapAlloc(0x4000, 1);
    SetTempStack(pBlock + 0x3E00);
    if (pArgs[0] == 2) {
        BattleCreateActorFromArchive(BATTLE_SCRIPT_ACTOR_SLOT, 0x300, 0x100, 0, 0x1DB);
        BattleQueueActorCommandOnTempStack(BATTLE_SCRIPT_ACTOR_SLOT, 1 << SPRITE_SLOT(g_BattleActingSprite), pArgs[0]);
    } else {
        BattleQueueActorCommandOnTempStack(BATTLE_SCRIPT_ACTOR_SLOT, g_BattleActorSlotMask, pArgs[0]);
    }
    ResetTempStack();
    HeapFree(pBlock);
}
void BattleScriptStartColorTint(SpriteData* pSpriteData, u8* pArgs) {
    BattleScriptOp* pOp;

    pOp = (BattleScriptOp*)(pArgs + (((s8)pArgs[1] << 8) | pArgs[0]));
    BattleStartColorTintFade(pOp->end, pOp->length, pOp->blendMode, (s8)pOp->r, pOp->g, pOp->b);
}
