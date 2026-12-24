#ifndef _XENO_BATTLE_START_TRANSITION_H
#define _XENO_BATTLE_START_TRANSITION_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/animation.h"
#include "battle/tasks.h"

// Two of the battle's opening transitions, each a copy of the 320x224 picture cut into triangles.

// The centre of that picture, which the pieces are placed around.
#define BATTLE_START_CENTRE_X 160
#define BATTLE_START_CENTRE_Y 112

// The tile fade cuts it with 32x32 squares, two triangles each, drawn with BattleShatterPiece.
#define BATTLE_START_FADE_TILE_SIZE 32
#define BATTLE_START_FADE_ROWS 7
#define BATTLE_START_FADE_COLS 10

typedef struct {
    /* 0x0000 */ WorkListEntry timerEntry;
    /* 0x001C */ WorkListEntry workEntry;
    /* 0x0038 */ s32 frameCount;
    /* 0x003C */ BattleShatterPiece pieces[2][BATTLE_START_FADE_ROWS][BATTLE_START_FADE_COLS]; // [upper left or lower right]
} BattleStartTileFade; // Size: 0x440C

// The ripple cuts it with the shatter's 16x16 squares and waves the vertices in depth.

// Where the triangles' centres are in their square, which their vertices are relative to.
#define BATTLE_START_RIPPLE_UPPER_CENTRE 5
#define BATTLE_START_RIPPLE_LOWER_CENTRE 11

// One triangle of the rippling screen.
typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ POLY_GT3 polys[2]; // one per frame buffer
    /* 0x54 */ SVECTOR vertices[3];
    /* 0x6C */ s32 phases[3]; // each vertex's angle offset, by its distance from the centre
    /* 0x78 */ u8 unk78[0x4];
} BattleStartRipplePiece; // Size: 0x7C

typedef struct {
    /* 0x00000 */ WorkListEntry timerEntry;
    /* 0x0001C */ WorkListEntry workEntry;
    /* 0x00038 */ s32 brightness;
    /* 0x0003C */ s32 angle; // the wave's angle
    /* 0x00040 */ s32 amplitude;
    /* 0x00044 */ s32 frameCount;
    /* 0x00048 */ s32 speed; // how far the picture moves toward the camera each frame
    /* 0x0004C */ VECTOR position;
    /* 0x0005C */ SVECTOR rotation;
    /* 0x00064 */ BattleStartRipplePiece pieces[2][BATTLE_SHATTER_ROWS][BATTLE_SHATTER_COLS]; // [upper left or lower right]
} BattleStartRipple; // Size: 0x10FA4

struct BattleStartStageModel;
extern u8 BattleStartLoadStage(void** ppData, void* pFileBuffer, struct BattleStartStageModel* pModel, MATRIX* pLightMatrix, MATRIX* pColorMatrix, u8* pClearColor);

extern void BattleStartSpawnLoadTask(u8* pEnemyFile);

#endif
