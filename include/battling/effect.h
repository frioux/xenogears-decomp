#ifndef _XENO_BATTLING_EFFECT_H
#define _XENO_BATTLING_EFFECT_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"

// The head of every entry of a BattleEffect; the prims the entry's kind draws it with follow.
// The position is handed to the GTE as an SVECTOR, whose unused fourth halfword counts the
// frames the entry has left.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 life; // 0: the entry is free
    /* 0x8 */ SVECTOR velocity;
} BattleEffectEntry; // Size: 0x10

// A pool of short-lived particles and the volume they spawn in.
typedef struct BattleEffect {
    /* 0x00 */ s16 gravity;
    /* 0x02 */ s16 halveHeightLimit;
    /* 0x04 */ u16 unk4;
    /* 0x06 */ s16 unk6;
    /* 0x08 */ u16 unk8;
    /* 0x0A */ s16 count;
    /* 0x0C */ s16 entrySize;
    /* 0x0E */ u16 padE;
    /* 0x10 */ BattleEffectEntry* pEntries; // entrySize bytes apart
    /* 0x14 */ SVECTOR position; // of the spawn volume, relative to the matrix BattleEffectSpawnEntries is given
    /* 0x1C */ SVECTOR center; // position plus that matrix's translation
    /* 0x24 */ SVECTOR range;
    /* 0x2C */ SVECTOR halfRange;
    /* 0x34 */ SVECTOR rotation;
    /* 0x3C */ SVECTOR extraRotation;
    /* 0x44 */ s16 angleRange;
    /* 0x46 */ s16 unk46;
    /* 0x48 */ s16 depthBase;
    /* 0x4A */ s16 depthRange;
    /* 0x4C */ u8 pad4C[2];
    /* 0x4E */ s16 updateKind;
    /* 0x50 */ void (*pResetEntry)(BattleEffectEntry* pEntry);
    /* 0x54 */ void (*pDrawEntry)(BattleEffectEntry* pEntry, u8* pOt);
    /* 0x58 */ void (*pInitEntry)(BattleEffectEntry* pEntry, struct BattleEffect* pWork);
    /* 0x5C */ void (*pComputeSpawnPosition)(struct BattleEffect* pWork, BattleEffectEntry* pEntry);
    /* 0x60 */ void (*pHalveEntryCountIfBelow)(struct BattleEffect* pWork);
    /* 0x64 */ s16 unk64;
    /* 0x66 */ s16 kindIndex;
    /* 0x68 */ s16 unk68;
    /* 0x6A */ s16 entryLife;
    /* 0x6C */ u8 pad6C[8];
    /* 0x74 */ u8 r;
    /* 0x75 */ u8 g;
    /* 0x76 */ u8 b;
    /* 0x77 */ u8 unk77[0x5];
} BattleEffect; // Size: 0x7C

// The entry kinds. The trails keep the entry's last positions, newest first, and draw a line
// through them.
typedef struct {
    /* 0x00 */ BattleEffectEntry entry;
    /* 0x10 */ TILE_1 prim[2];
} BattleEffectDot; // Size: 0x28

typedef struct {
    /* 0x00 */ BattleEffectEntry entry;
    /* 0x10 */ TILE prim[2];
} BattleEffectSprite; // Size: 0x30

typedef struct {
    /* 0x00 */ BattleEffectEntry entry;
    /* 0x10 */ SVECTOR v1;
    /* 0x18 */ LINE_F2 prim[2];
} BattleEffectLineTrail; // Size: 0x38

typedef struct {
    /* 0x00 */ BattleEffectEntry entry;
    /* 0x10 */ SVECTOR v1;
    /* 0x18 */ SVECTOR v2;
    /* 0x20 */ LINE_F3 prim[2];
} BattleEffectTriTrail; // Size: 0x50

typedef struct {
    /* 0x00 */ BattleEffectEntry entry;
    /* 0x10 */ SVECTOR v1;
    /* 0x18 */ SVECTOR v2;
    /* 0x20 */ SVECTOR v3;
    /* 0x28 */ LINE_F4 prim[2];
} BattleEffectQuadTrail; // Size: 0x60

// Where BattleEffectUpdateEntries puts the view origin and the draw functions their vertices.
extern SVECTOR* g_BattleScratchViewOrigin;
extern SVECTOR* g_BattleTrailVertScratch;

extern void BattleEffectClearEntrySlots(BattleEffect* pWork);
extern void BattleEffectSetSpawnTimer(s32 ticks);
extern u_long* g_BattleEffectImage;

// The sprite sheet BattleEffectAddSlot takes, an index of g_BattleEffectActions.
#define BATTLE_EFFECT_SHEET_HIT 0
#define BATTLE_EFFECT_SHEET_RISING 1
#define BATTLE_EFFECT_SHEET_TINTED 2 // drawn in the BattleEffectSetColor colour
#define BATTLE_EFFECT_SHEET_RISING_SUBTRACT 3 // RISING, subtractive
// Added to a sheet for BattleEffectAddSlotFromVector: scatter the point first.
#define BATTLE_EFFECT_SHEET_JITTERED 8

// The id of a BATTLE_SCRIPT_EFFECT script entry: below BEAM a sheet as above; BEAM up to
// LINE_BASE take two points; from LINE_BASE a line of width index id - LINE_BASE.
#define BATTLE_SCRIPT_EFFECT_BEAM 0x10
// The jagged lines BattleEffectQueueLineByType draws between two points.
#define BATTLE_SCRIPT_EFFECT_BOLT_BLUE 0x11
#define BATTLE_SCRIPT_EFFECT_BOLT_YELLOW 0x12
#define BATTLE_SCRIPT_EFFECT_BOLT_RED_WHITE 0x13
#define BATTLE_SCRIPT_EFFECT_LINE_BASE 0x20

// The handlers of g_BattleEffectKindTable and g_BattleEffectSpawnPositionTable.
void BattleInitQuad4Prim(BattleEffectQuadTrail* pTrail, BattleEffect* pWork);
void BattleResetQuad4Verts(BattleEffectQuadTrail* pTrail);
void BattleAddQuad4Prim(BattleEffectQuadTrail* pTrail, u8* pOT);
void BattleInitTri3Prim(BattleEffectTriTrail* pTrail, BattleEffect* pWork);
void BattleResetTri3Verts(BattleEffectTriTrail* pTrail);
void BattleAddTri3Prim(BattleEffectTriTrail* pTrail, u8* pOT);
void BattleInitLine2Prim(BattleEffectLineTrail* pTrail, BattleEffect* pWork);
void BattleResetLine2Verts(BattleEffectLineTrail* pTrail);
void BattleAddLine2Prim(BattleEffectLineTrail* pTrail, u8* pOT);
void BattleInitSpritePrim(BattleEffectSprite* pTrail, BattleEffect* pWork);
void BattleNoOpVertexShift(void);
void BattleAddSpritePrim(BattleEffectSprite* pTrail, u8* pOT);
void BattleEffectInitDotEntry(BattleEffectDot* pDot, BattleEffect* pWork);
void BattleEffectNoop(void);
void BattleEffectAddDotPrim(BattleEffectDot* pDot, u8* pOt);
void BattleEffectComputeCenterPosition(BattleEffect* pWork, BattleEffectEntry* pEntry);
void BattleEffectComputeRandomFlatPosition(BattleEffect* pWork, BattleEffectEntry* pEntry);
void BattleEffectComputeRandomRotatedPosition(BattleEffect* pWork, BattleEffectEntry* pEntry);
void BattleEffectComputeRandomEllipsePosition(BattleEffect* pWork, BattleEffectEntry* pEntry);
void BattleEffectComputeAngledEllipsePosition(BattleEffect* pWork, BattleEffectEntry* pEntry, s32 angle);
void BattleEffectComputeRandomBoxPosition(BattleEffect* pWork, BattleEffectEntry* pEntry);
void BattleEffectHalveEntryCountIfBelow(BattleEffect* pWork);

#endif
