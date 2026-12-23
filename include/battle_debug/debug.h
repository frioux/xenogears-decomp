#ifndef _XENO_BATTLE_DEBUG_H
#define _XENO_BATTLE_DEBUG_H

#include "common.h"
#include "psyq/libgte.h"
#include "system/animation.h"
#include "system/sprite.h"

// The battle debug overlay: the pages BattleRunScene's loop draws while the debugger is
// attached. The second controller drives it.

// The main loop calls these two (battle/main/misc1 and misc33).
extern void BattleDebugDrawPage(void);
extern void BattleDebugUpdate(void);

// The values g_BattleDebugControlMode cycles through: what the pad edits of the sprite.
enum {
    BATTLE_DEBUG_CONTROL_POSITION,
    BATTLE_DEBUG_CONTROL_ROTATION,
    BATTLE_DEBUG_CONTROL_SCALE,
    BATTLE_DEBUG_CONTROL_LIGHT_ANGLE,
    BATTLE_DEBUG_CONTROL_LIGHT_COLOR,
    BATTLE_DEBUG_CONTROL_COUNT
};

// The task BattleDebugSpawnTimeGauges adds: the frame's update and draw times, as VSync(1)
// counts, and their recent peaks.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry drawEntry;
    /* 0x38 */ s32 updateTime; // updateSum / 16
    /* 0x3C */ s32 drawTime;   // drawSum / 16
    /* 0x40 */ s32 updateSum;  // running sum of g_BattleCamera.updateEnd, about 16 frames of it
    /* 0x44 */ s32 drawSum;    // and of drawEnd
    /* 0x48 */ s32 updatePeak;
    /* 0x4C */ s32 drawPeak;
    /* 0x50 */ s32 updatePeakFrames; // frames until updatePeak is dropped
    /* 0x54 */ s32 drawPeakFrames;
} BattleDebugTimeGauges; // Size: 0x58

// The part of a model sprite's base block past SpriteDataI1: the light it is drawn with.
typedef struct {
    /* 0x00 */ SpriteDataI1 base;
    /* 0x40 */ u32 unk40;
    /* 0x44 */ SVECTOR lightAngle;
    /* 0x4C */ SVECTOR lightColor;
} BattleDebugLitBase; // Size: 0x54

// The sprite the animation script opcode 68 picked (battle/main/misc27), NULL for none.
extern SpriteData* g_BattleDebugSprite;

// The overlay's own .data.
extern s32 g_BattleDebugShowHeap;
extern s32 g_BattleDebugShowTimes;
extern s32 g_BattleDebugShowCamera;
extern s32 g_BattleDebugSwapGeomCount;   // odd selects the centred geometry offset
extern u32 g_BattleDebugHeapFlags;       // HEAP_DEBUG_PRINT_* for the heap page
extern s32 g_BattleDebugHeapFirstBlock;
extern s32 g_BattleDebugHeapRepeatFrames; // frames up or down has been held
extern s32 g_BattleDebugHeapEndBlock;
extern SVECTOR g_BattleDebugNeedleVerts[2][3]; // the short needle's triangle, then the long one's
extern u8 g_BattleDebugShiftMode;   // the pad step is 1 << this
extern u8 g_BattleDebugControlMode; // BATTLE_DEBUG_CONTROL_*
extern char* g_BattleDebugControlNames[BATTLE_DEBUG_CONTROL_COUNT];
extern s32 g_BattleDebugHeapDumpCount;
extern char g_BattleDebugHeapDumpPath[];
extern s32 g_BattleDebugFrameCount; // the camera page drops a marker every 8th

// The camera page sets mode 4 to hand the camera to the pad, 1 to give it back (battle/main/misc31).
// Frames a held direction waits before it repeats, and a gauge's peak needle stays.
#define BATTLE_DEBUG_REPEAT_DELAY_FRAMES 8
#define BATTLE_DEBUG_PEAK_HOLD_FRAMES 80

extern void BattleSetCameraMode(s32 state);

extern void BattleDebugMoveCameraEye(u16 pad);
extern void BattleDebugMoveCameraLookAt(u16 pad);
extern void BattleDebugReloadFont(void);
extern void BattleDebugDrawHeapPage(void);
extern void BattleDebugUpdateTimeGauges(WorkListEntry* pTask);
extern void BattleDebugDrawNeedle(SVECTOR* pVerts, u8 r, u8 g, u8 b);
extern void BattleDebugDrawGaugeTick(u8 r, u8 g, u8 b);
extern void BattleDebugDrawPeakNeedle(s16 length, u8 r, u8 g, u8 b);
extern void BattleDebugDrawTimeGauges(WorkListEntry* pTask);
extern void BattleDebugPrintSoundBanks(void);
extern s32 BattleDebugEditSprite(void); // returns nothing: an implicit int
extern void BattleDebugDumpHeapToFile(void);

#endif
