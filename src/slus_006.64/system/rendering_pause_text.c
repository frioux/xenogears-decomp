#include "common.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "system/temp_stack.h"

// This range of the original executable was built with gcc 2.7.2-cdk (the
// XenoPauseText preset in gears.toml); the rest of system/rendering is
// 2.7.2-psx, which does not reproduce it.
extern void* LZSSHeapDecompress(void* pCompressedData, int flags);
extern void func_8002DDE4(void* pImg, int arg1, int x, int y, int arg4, int arg5, int arg6);
extern u8 g_GfxPauseLettersCompressed[];
extern void* D_800592E4;
extern s16 D_800592E8;
extern s16 D_800592EA;

void GraphicsDrawPauseLetters(int x, int y) {
    void* pImg;

    pImg = LZSSHeapDecompress(g_GfxPauseLettersCompressed, 0);
    func_8002DDE4(pImg, 1, x, y, 0, 0, 0);
    DrawSync(0);
    HeapFree(pImg);
}

void func_8001FB30(void) {
    u8* pBuffer;

    pBuffer = HeapAlloc(0x2000, 1);
    SetTempStack(pBuffer + 0x1F00);
    func_8002DDE4(D_800592E4, 1, D_800592E8, D_800592EA, 0, 0, 0);
    ResetTempStack();
    HeapFree(pBuffer);
}

// What func_8001FB30 uploads and where; the animation scripts set them.
void* D_800592E4;
s16 D_800592E8;
s16 D_800592EA;
