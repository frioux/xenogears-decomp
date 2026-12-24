#include "common.h"
#include "system/memory.h"
#include "system/temp_stack.h"
#include "psyq/libgpu.h"
#include "system/graphics.h"

// Defined at the bottom; declared here so a body parked above them compiles.
extern RECT* g_GfxLoadImageRect;
extern u_long* g_GfxLoadImageData;

void GfxLoadImageAccelerated(void) {
    u8* pBuffer;

    pBuffer = HeapAlloc(GFX_UPLOAD_STACK_SIZE, 1);
    SetTempStack(pBuffer + GFX_UPLOAD_STACK_TOP);
    LoadImage(g_GfxLoadImageRect, g_GfxLoadImageData);
    ResetTempStack();
    HeapFree(pBuffer);
}

RECT* g_GfxLoadImageRect;
u_long* g_GfxLoadImageData;

void GfxLoadClutsAccelerated(u8* pData, int x, u16 y) {
    RECT rect;
    s32 count;
    s32* pOffset;
    u16* pClut;
    s32 offset;

    pOffset = (s32*)pData;
    count = *pOffset++;
    offset = 0;
    rect.y = y;
    while (count-- > 0) {
        pClut = (u16*)(*pOffset++ + (mem_addr)pData);
        rect.w = *pClut++;
        rect.h = *pClut++;
        rect.x = x + offset;
        offset += 64;
        g_GfxLoadImageRect = &rect;
        g_GfxLoadImageData = (u_long*)pClut;
        GfxLoadImageAccelerated();
    }
}
