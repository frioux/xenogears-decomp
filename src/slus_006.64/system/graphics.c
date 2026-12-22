#include "common.h"
#include "system/memory.h"
#include "psyq/libgpu.h"

// Defined at the bottom; declared here so a body parked above them compiles.
extern RECT* g_GfxLoadImageRect;
extern u_long* g_GfxLoadImageData;

// best 60.80% (68 bytes / 17 insns) re-measured this round with all three presets (60.80 unit Default, 60.80 gcc-2.7.2-cdk, 60.80 gcc-2.6.0, 57.60 cdk -G0). The C content is already maximal - retail's body is three statements (HeapAlloc / LoadImage / HeapFree) and only that - so 17 of retail's 25 insns is the ceiling for any spelling.
// The 8 missing insns are retail's heap stack switch (addiu v0,s0,0x1F00 / move t0,v0 / sw sp,0(t0) / addiu t0,t0,-4 / move sp,t0), its 2-insn mirror (addiu sp,sp,4 / lw sp,0(sp)) and move s0,v0, which retail emits before the switch while reorg sinks it into the LoadImage delay slot as soon as the switch is gone. No C statement writes $sp: MIPS alloca pulls $sp down by a computed amount and never stores the old value, and gcc never selects a heap block as the stack.
// Evidence this is a source-level macro and not a compiler shape: those 5 insns appear in 16 stubs across battle, field and slus_006.64 (battle func_800B626C is literally this function with 0x4000/0x3E00 instead of 0x2000/0x1F00) and in ZERO matched functions in any binary, so Default, XenoBattle260 and the cdk units all fail to produce it. tools/scripts/convertible.py reports this as the unit's only stub and linkable, so the block is the stack switch alone. Inline asm would reproduce retail's exact 100 bytes but is forbidden in game code; report ALLOCA.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/graphics", GfxLoadImageAccelerated);
#else
void GfxLoadImageAccelerated(void) {
    u8* pBuffer;

    pBuffer = HeapAlloc(0x2000, 1);
    LoadImage(g_GfxLoadImageRect, g_GfxLoadImageData);
    HeapFree(pBuffer);
}
#endif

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
