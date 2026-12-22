#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"

extern u8 g_BattleCommandGridIds[];
extern u8 *D_800D329C;
extern u8 *g_BattleGraphicsWork;
extern s32 g_BattlePrimStartIndex;
extern u8 *g_BattleDisplayState;
extern u8 *g_BattleSlotGraphics[];
extern u8 *g_BattleSlotRects[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
extern u8 D_800CCD38[];
extern u8 D_800CCD3A[];
extern u8 g_BattleCommandCellPanelSprites;
extern u8 D_800D2F7D;
extern u8 D_800D2F7E;
extern u8 D_800D2F7F;
extern u8 D_800D2F80;
extern u8 D_800D2F81;
extern u8 D_800D2F82;
extern u8 D_800D2F83;

extern s32 BattleUpdateFrame(void);
extern u_int HeapFree(void* pMem);
extern void func_8008FC1C(s32, s32, s32, s32, u8);
extern s32 BattleDrawSpritePackage(s32 arg0, s32 arg1, s16 arg2, s16 arg3);
extern void BattleSetPolyFT4RectH13(POLY_FT4 *p, s16 x, s16 y, u8 u, u8 v, u8 dx);
extern void BattleLoadImageAndSync(RECT *pRect, u_long *pData);
extern void *BattleAllocTextBuffer(s32);
extern void* bzero(u_char* pDst, int size);
extern u8 *GetStringEntry(u8 *, s32);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern u8 g_BattleCommandGridAltIds[];
extern void *BattleAllocHeapBlock(s32, s32);
extern void BattleInitSlotPrims(u8 index);
extern void func_8008F6E4(s32 arg0, u16 arg1, u16 arg2, u16 arg3, u16 arg4);
extern void BattleDrawSpriteQuad(u8, s32, s32, s32, u16);
extern void BattleBuildTileRow0Prims(u8 arg0, s32 arg1, s32 arg2, u16 arg3);
extern void BattleBuildTileRow1Prims(u8 arg0, s32 arg1, s32 arg2, u16 arg3, s32 arg4);
extern void BattleBuildTileRow2Prims(u8 arg0, s32 arg1, s32 arg2, u16 arg3);
extern void BattleBuildTileRow3Prims(u8, s32, s32, s32, u16);
extern void func_80090310(u8, u8);
extern void BattleDrawCommandCellIcons(u8 arg0, u8 arg1);
extern void BattleDrawMenuEntryString(u8, u8);
extern void *g_BattleSpriteArchive;
extern u8 g_BattleDisplayMode;
extern void BattleSetPrimGrey80BlendModeFromGlobal(void *);
extern s32 func_800263E4(void *, s32, void *, s32, s16, s16, s32, s32, s32);
extern u16 D_800C324E;
extern u16 D_800C3250;
extern u16 D_800C3252;
extern u16 D_800C323A;
extern u8 D_800CEF34[];
extern u8 g_BattleActionRows[];
extern u8 D_800CCDC4[];
extern u8 g_BattleSlotStatusRows[];
extern u8 g_BattleActorCharIds[];
extern s32 BattleMaskHasStatusBit(s32, u8);
extern u8 BattleRunTargetSlotSelection(u16 arg0, u8 arg1, u8 arg2);
extern void BattleClearPrimFlagsThreeSlots(u8);
extern void BattleSetPrimFlagsThreeSlots(u8);
extern void BattlePlaySoundIfEnabled(u8);
extern void BattleSetPolyFT4Rect(POLY_FT4 *, s16, s16, u8, u8, s16, s16);

void BattleFreeSlotBuffers(u8 arg0) {
    u8 *p;

    p = g_BattleDisplayState + arg0;
    p[0xB0] = 0;
    p = g_BattleDisplayState + arg0;
    p[0xB8] = 0;
    BattleUpdateFrame();
    HeapFree(g_BattleSlotGraphics[arg0]);
    HeapFree(g_BattleSlotRects[arg0]);
}
