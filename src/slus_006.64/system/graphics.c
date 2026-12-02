#include "common.h"
#include "system/memory.h"
#include "psyq/libgpu.h"

// Defined at the bottom; declared here so a body parked above them compiles.
extern RECT* g_GfxLoadImageRect;
extern u_long* g_GfxLoadImageData;

// best 60.80% (68 bytes, 17 of retail's 25 insns) under the unit preset, cdk and gcc-2.6.0; 57.60% under cdk -G0.
// Missing is the 7-instruction HeapAlloc'd stack window around LoadImage: sw $sp,0($t0) / addiu $t0,$t0,-4 / addu $sp,$t0 and the mirror addiu $sp,$sp,4 / lw $sp,0($sp). No C statement produces it, and an inline-asm spelling measured retail's exact size, so it stays a stub. The other difference is move $s0,$v0 sinking into the LoadImage delay slot. The idiom is retail-wide (battle func_800B626C, 800BB620, 800BEE2C), so the original tree probably had a macro for it.
/*
void GfxLoadImageAccelerated(void) {
    u8* pBuffer;

    pBuffer = HeapAlloc(0x2000, 1);
    LoadImage(g_GfxLoadImageRect, g_GfxLoadImageData);
    HeapFree(pBuffer);
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/graphics", GfxLoadImageAccelerated);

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
    // Load-bearing block: without it gcc puts pData in $s3 and &rect in $s4.
    do {
        while (count-- > 0) {
            pClut = (u16*)(*pOffset++ + (mem_addr)pData);
            rect.w = *pClut++;
            rect.h = *pClut++;
            rect.x = x + offset;
            offset += 0x40;
            g_GfxLoadImageRect = &rect;
            g_GfxLoadImageData = (u_long*)pClut;
            GfxLoadImageAccelerated();
        }
    } while (0);
}
