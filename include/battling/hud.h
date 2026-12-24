#ifndef _XENO_BATTLING_HUD_H
#define _XENO_BATTLING_HUD_H

#include "common.h"
#include "psyq/libgpu.h"

// The gauge primitives of one draw buffer, as BattleInitGaugeEnv builds them.
typedef struct {
    /* 0x000 */ DR_TPAGE tpage[2];
    /* 0x010 */ LINE_F4 background[4]; // the outlines, two per side
    /* 0x080 */ POLY_F4 barPrim[6]; // the bars, three segments per side
    /* 0x110 */ DR_TPAGE barTpage;
    /* 0x118 */ POLY_F4 barFront[6];
    /* 0x1A8 */ POLY_F4 barBack[6];
    // The round markers: as many as the actor's downCount.
    /* 0x238 */ POLY_F3 gauge[3];
    /* 0x274 */ POLY_F3 gaugeMirror[3];
    /* 0x2B0 */ POLY_F4 meter[4];
} BattleGaugeEnv; // Size: 0x310

extern BattleGaugeEnv g_BattleDrawEnvPair[2];

// One fighter of the selection screen, indexed by BattlingActor.typeId.
typedef struct {
    /* 0x0 */ s32 typeId;
    /* 0x4 */ u8* pFileName;
    /* 0x8 */ u8* pName;
} BattleFighterRecord; // Size: 0xC

extern BattleFighterRecord g_BattleFighterRecords[];
extern BattleFighterRecord** g_BattleEntries; // the ones the selection offers (BattleBuildFighterList)

// Where a fighter's picture on the selection screen goes in VRAM.
typedef struct {
    /* 0x00 */ RECT clut;
    /* 0x08 */ RECT image;
    /* 0x10 */ u16 unk10;
    /* 0x12 */ u16 unk12;
} BattleFighterPictureRects; // Size: 0x14

extern BattleFighterPictureRects* g_BattleSpriteRects; // one per fighter

// The texture archive after LZSSHeapDecompress and ResolveArchiveEntryPointers: a pointer
// count, then one pointer to a TIM per texture.
typedef struct {
    /* 0x00 */ s32 pointerCount;
    /* 0x04 */ u_long* pEffectFrameTims[12]; // the frames of effect action 0
    /* 0x34 */ u_long* pEffectAction1Tim;
    /* 0x38 */ u_long* pShadowTim; // also the subtractive effect texture
    /* 0x3C */ u_long* pFontTim;
    /* 0x40 */ u_long* pEffectAction2Tim;
    /* 0x44 */ u_long* pEffectLineTim;
    /* 0x48 */ u_long* pSpanTims[4]; // the floor
    /* 0x58 */ u_long* pHudTims[2];
    /* 0x60 */ u_long* pWindowTim;
    /* 0x64 */ u_long* pTimedSpriteTim;
    /* 0x68 */ u_long* pEffectAction4Tim;
    /* 0x6C */ u_long* pViewRingTim;
    /* 0x70 */ u_long* pTims[9]; // uploaded and not looked at again
} BattleTextureArchive; // Size: 0x94

extern void BattleClearSpriteTables(void);
extern void BattleClearTextSpriteEntries(void);
extern void BattleDrawLineQuads(u32* pOt);
extern void BattleDrawParticleSlots(u32* pOt);
extern void BattleDrawTextCentered(u8* pText);
extern void BattleDrawTimedSpritePrims(void* pOt);
extern void BattleEffectAddBeamSlot(s32 side, VECTOR *pStart, VECTOR *pEnd, u32 key);
extern void BattleEffectAddLineSlot(s32 side, VECTOR *pVec, u32 key, s32 widthIndex);
extern void BattleEffectClearSlots(void);
extern s32 BattleEffectPackKey(s32 side, s32 partIndex, s32 vertexIndex, s32 tag);
extern void BattleEffectQueueLineByType(s32 pA, s32 pB, s32 type);
extern s32 BattleGetTextWidth(u8* pText);
extern void BattleInitGaugeEnv(BattleGaugeEnv* pEnv);
extern void BattleQueueLineQuad(s32* pPos, s32* pPos2, u8* pColor);
extern void BattleSpawnParticleSlots(VECTOR *pA, VECTOR *pB);
extern void BattleSpawnSpriteEntries(VECTOR *pSrc, s32 count);

extern void BattleDrawTextLeft(u8* pText);

extern s32 BattleEffectAddSlotFromVector(VECTOR *pVec, s32 action);
extern s32 g_BattleLineQuadDrawCount;
extern s32 g_BattleLineQuadQueueCount;
extern POLY_FT4* g_BattleTextPrimBuffers[];

extern s32 BattleEffectIsTwoVertexType(s32 effectType);
extern void BattleInitSpriteEntryBuffers(void);

#endif
