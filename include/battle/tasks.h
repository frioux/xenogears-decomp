#ifndef _XENO_BATTLE_TASKS_H
#define _XENO_BATTLE_TASKS_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/animation.h"
#include "system/sound.h"
#include "system/menu_resources.h"
#include "battle/actor.h"

// Blocks the battle hangs on the work lists: each starts with its timer entry.

// The screen shatter tiles a 320x224 picture with 16x16 squares, two triangles each.
// The weight of a whole colour tint.
#define BATTLE_COLOR_TINT_WEIGHT_FULL 32
// Where in VRAM the opening transitions put the picture they cut up.
#define BATTLE_TRANSITION_VRAM_X 0x2C0
#define BATTLE_TRANSITION_VRAM_Y 0x100
#define BATTLE_SHATTER_TILE_SIZE 16
#define BATTLE_SHATTER_ROWS 14
#define BATTLE_SHATTER_COLS 20

// One triangle of the shattering screen.
typedef struct {
    /* 0x00 */ SVECTOR rot;
    /* 0x08 */ SVECTOR rotStep; // added to rot every update
    /* 0x10 */ VECTOR pos;
    /* 0x20 */ u8 unk20[0x4];
    /* 0x24 */ POLY_FT3 polys[2]; // one per frame buffer
    /* 0x64 */ s32 timer; // frames before the piece starts to move
    /* 0x68 */ VECTOR velocity; // 16.16
    /* 0x78 */ s32 gravity;
} BattleShatterPiece; // Size: 0x7C

typedef struct {
    /* 0x00000 */ WorkListEntry timerEntry;
    /* 0x0001C */ WorkListEntry workEntry;
    /* 0x00038 */ s32 frameCount; // zeroed by BattleInitScreenShatter, raised once per update pass
    /* 0x0003C */ BattleShatterPiece pieces[2][BATTLE_SHATTER_ROWS][BATTLE_SHATTER_COLS]; // [upper left or lower right]
} BattleScreenShatter; // Size: 0x10F7C

// The trail's segment counter: the depth stagger and the texture column the quad
// samples are both taken from it, the column from its low byte.
typedef union {
    /* 0x0 */ s32 count;
    /* 0x0 */ u8 bytes[4];
} BattleTrailSegmentCount;

// The distance-wait task of BattleCreateActorDistanceWaitTask, which
// hangs BattleUpdateDistanceWaitTask on its timer entry: the sprite to watch, the animation it plays
// while the task waits, the distance measured last frame, the bound that ends the wait
// and the sprite bytecode the task resumes from.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ SpriteData* pSpriteData;
    /* 0x20 */ u8 unk20[0x4];
    /* 0x24 */ s32 animId;
    /* 0x28 */ s32 distance;
    /* 0x2C */ s32 minDistance;
    /* 0x30 */ void* pSpriteBytecode;
} BattleDistanceWaitTask; // Size: 0x34

// A packed battle archive buffer: the word at 0 counts the three header words that
// follow it plus one offset word per chunk, so a directory walk runs count - 3
// times over the offsets at 0x10. Each offset is relative to the buffer start and
// the chunk it points at begins with a signature word saying what the chunk holds.
typedef struct {
    /* 0x00 */ s32 dirWordCount;
    /* 0x04 */ u8 unk4[0xC];
    /* 0x10 */ s32 chunkOffsets[1];
} BattleSoundArchive;

extern BattleScreenShatter *BattleInitScreenShatter(BattleScreenShatter *pWork);
extern void BattleUpdateShatter(WorkListEntry *pTask); // of the block in pData
extern void BattleDrawShatter(WorkListEntry *pTask);

// The sprite colour pulse of the highlighted slot.
typedef struct {
    /* 0x00 */ WorkListEntry entry;
    /* 0x1C */ SpriteData *pSpriteData;
    /* 0x20 */ s32 angle; // stepped each frame
    /* 0x24 */ s32 slot; // the battle slot it was created for
} BattleSpriteColorTask; // Size: 0x28

extern BattleSpriteColorTask *g_BattleSpriteColorTask;
extern void BattleSpriteColorTaskTick(BattleSpriteColorTask *pTask);

extern void BattleActorLoadStageFileDuringAnim(s32 stageIndex, SpriteData *pSpriteData);
extern void *BattleFindAnimationTask(SpriteData *pSprite, s32 animId, s32 mode);
extern s32 BattleFindTargetIndex(s32 actor);
extern void BattleReadScriptHalfwords3(u16 *pOut, s8 *pArgs);
extern void BattleRemoveSedsEntries(s32 *pBuffer);
extern void BattleRunSpriteScriptOp(SpriteData* pSpriteData, s32 mode, u8* pArgs);
extern void BattleScriptAddHalfwords3(u16 *pOut, s8 *pArgs);
extern void BattleScriptShatterModel(SpriteData *pSprite, s8 *pArg);
extern void BattleScriptCreateWave(u8 *pArg, s8 *pArgs);
extern void BattleScriptLoadFixed3(u32 *pOut, s8 *pArgs);
extern void BattleScriptPlaySpriteAnimation(s32 unused, u8 *pArgs);
extern void BattleScriptUploadTextures(s32 unused, u8 *pArgs);
extern long BattleSpriteDistanceToTarget(SpriteData* pSpriteData);
extern BattleTrailSegmentCount g_BattleTrailSegmentCount;
extern s16 g_BattleActorAnimationIndex;
extern s16 g_BattleActorDelayCounter;
extern u16 g_BattleActorSlotMask;
extern s16 g_BattleCameraFocusDistance;
extern s16 g_BattleDelayCounter;
extern u16 g_BattleSlotSoundPlayedMask;

extern BattleDistanceWaitTask* BattleCreateActorDistanceWaitTask(SpriteData* pSpriteData, s32 minDistance, void* pSpriteBytecode);
extern void BattleEaseShakeTo(SVECTOR *pTarget, s32 frames);
extern SoundFile *BattleLoadArchiveChunks(BattleSoundArchive *pBuffer);

// The effect task WorkListsAddTasks allocates for BattleSpawnNumberPopup (0x1B0 bytes): the
// two work-list entries, the render transform BattleDrawEffectSpriteTask walks (the rotation at
// 0x40, the fixed-point position the step callbacks advance at 0x48, the scale at
// 0x58) and the sprite list at 0x90 whose count is at 0x8C. Every function in this
// unit drives one.
typedef struct BattleNumberPopup {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry workEntry;
    /* 0x38 */ struct BattleNumberPopup *pNext; // link in g_BattleNumberPopupList
    /* 0x3C */ s32 unk3C;
    /* 0x40 */ SVECTOR rot;
    /* 0x48 */ VECTOR pos; // 16.16; the step callbacks advance vx
    /* 0x58 */ VECTOR scale;
    /* 0x68 */ u8 unk68[0x10];
    /* 0x78 */ BattleActorSprite *pSprite; // the actor the effect is drawn for
    /* 0x7C */ u8 mirrored; // the actor sprite's flip bit; nonzero: posX steps the other way
    /* 0x7D */ u8 unk7D[0x3];
    // Redrawn as one word every part quad is drawn with, and as the bytes
    // BattleStepEffectColorFade fades and the effect's flag bits.
    /* 0x80 */ union {
        /* 0x80 */ u32 word;
        /* 0x80 */ struct {
            /* 0x80 */ u8 red;
            /* 0x81 */ u8 green;
            /* 0x82 */ u8 blue;
            /* 0x83 */ u8 flags; // bit 0 cleared and bit 1 set as the effect starts
        } channels;
    } color;
    /* 0x84 */ u32 unk84;
    /* 0x88 */ s32 timer;
    /* 0x8C */ s32 partCount;
    /* 0x90 */ MenuResourceSprite parts[12];
} BattleNumberPopup; // Size: 0x1B0

extern BattleNumberPopup *g_BattleNumberSpriteTaskPtr;

typedef void (*BattleVectorCallback)(VECTOR *pFrom, VECTOR *pTo);
extern void BattleEmitTrailSegments(s32 partCount, SVECTOR *pVectors, BattleVectorCallback pCallback);

extern void BattleCreateTrailTask(SpriteData* pSpriteData, u8* pArgs);
extern void BattleDrawSyncAndFree(void *p);
extern void BattleScriptCopyFrameTexture(SpriteData* pSpriteData);

extern AnimTask* BattleCreateAnimTask(void* pAnimFile, s16 clutX, s16 clutY, s16 texX, s16 texY, s16 unk5, s16 posX, s16 posY, s16 posZ, s16 animId, u16 direction, s32 unused1, s32 unused2, s32 clut);

#endif
