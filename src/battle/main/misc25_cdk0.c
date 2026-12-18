#include "common.h"
#include "battle/actor.h"

// Split out of battle/main/misc25 (round 753): BattleResolveFramePointers is 100.00% under
// gcc 2.7.2-cdk -G0 and 71.38% under the unit's 2.6.0-division flags, because retail reaches
// D_800C3BD0 through a base register with a %lo displacement where 2.6.0 emits the bare
// symbol macro through $at at each store.

extern s32 g_BattlePrimCursor;
extern s32 g_BattlePrimCount;

// Current frame published to the rest of the battle code.
typedef struct {
    /* 0x0 */ mem_addr unk0;
    /* 0x4 */ mem_addr unk4;
    /* 0x8 */ mem_addr unk8;
    /* 0xC */ mem_addr unkC;
    /* 0x10 */ mem_addr unk10;
    /* 0x14 */ s32 unk14;
    /* 0x18 */ s32 unk18;
} BattleFrame; // Size: 0x1C

typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ u32 flags;
    /* 0x8 */ u32 unk8;
    /* 0xC */ BattleFrame frames[1];
} BattleFrameTable;

extern BattleFrame D_800C3BD0[];

s32 BattleResolveFramePointers(u8 *p, s32 index) {
    BattleFrameTable *pTable;
    BattleFrame *pSrc;
    BattleFrame *pDst;

    pTable = (BattleFrameTable *)p;
    pSrc = &pTable->frames[index];
    pDst = D_800C3BD0;
    *pDst = *pSrc;
    if ((pTable->flags & 1) == 0) {
        pDst->unk0 = pDst->unk0 + (mem_addr)pSrc;
        pDst->unk8 = pDst->unk8 + (mem_addr)pSrc;
        pDst->unk10 = pDst->unk10 + (mem_addr)pSrc;
    }
    g_BattlePrimCount = 0;
    g_BattlePrimCursor = pDst->unk10;
    return pSrc->unk14;
}
