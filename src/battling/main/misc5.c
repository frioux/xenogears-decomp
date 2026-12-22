#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/memory.h"

// Entries in the 0xA-byte sprite-entry table and in each 0xC-byte primitive template buffer.
#define BATTLE_SPRITE_ENTRY_MAX 255

typedef struct {
    /* 0x0 */ u8 r;
    /* 0x1 */ u8 g;
    /* 0x2 */ u8 b;
    /* 0x3 */ u8 a;
} Color4; // Size: 0x4

// Same layout as a POLY_FT4 (include/psyq/libgpu.h): tag, colour/code, then four
// vertices of x/y plus u/v, with the clut/tpage pair at the first two vertices.
typedef struct {
    /* 0x00 */ u32 tag;
    /* 0x04 */ u8 r;
    /* 0x05 */ u8 g;
    /* 0x06 */ u8 b;
    /* 0x07 */ u8 code;
    /* 0x08 */ s16 x0;
    /* 0x0A */ s16 y0;
    /* 0x0C */ u8 u0;
    /* 0x0D */ u8 v0;
    /* 0x0E */ u16 clut;
    /* 0x10 */ s16 x1;
    /* 0x12 */ s16 y1;
    /* 0x14 */ u8 u1;
    /* 0x15 */ u8 v1;
    /* 0x16 */ u16 tpage;
    /* 0x18 */ s16 x2;
    /* 0x1A */ s16 y2;
    /* 0x1C */ u8 u2;
    /* 0x1D */ u8 v2;
    /* 0x1E */ u16 pad1E;
    /* 0x20 */ s16 x3;
    /* 0x22 */ s16 y3;
    /* 0x24 */ u8 u3;
    /* 0x25 */ u8 v3;
    /* 0x26 */ u16 pad26;
} SlotMotion; // Size: 0x28

// One entry of the effect action table g_BattleEffectActions: the two per-frame texture
// offset tables, the texel size of the quad and the CLUT/tpage it draws with.
typedef struct {
    /* 0x0 */ u8 *pFrameU;
    /* 0x4 */ u8 *pFrameV;
    /* 0x8 */ u8 uSize;
    /* 0x9 */ u8 vSize;
    /* 0x0A */ u8 frameCount;
    /* 0x0B */ u8 sizeIndex; // 0..2: which of three pre-rotated corner sizes the quad uses
    /* 0x0C */ s16 clut;
    /* 0x0E */ u16 tpage;
    /* 0x10 */ s16 yAccel; // added to the type-0 slot's vy every frame, then to its y
    /* 0x12 */ u16 unk12;
} BattleAction; // Size: 0x14

typedef struct {
    /* 0x0 */ u16 vx;
    /* 0x2 */ u16 vy;
    /* 0x4 */ u16 vz;
    /* 0x6 */ u16 pad6;
} SVector; // Size: 0x8

typedef struct {
    /* 0x00 */ SlotMotion packets[2];
    /* 0x50 */ u8 active;
    /* 0x51 */ s8 frame;
    /* 0x52 */ u8 frameCount;
    /* 0x53 */ u8 type;
    /* 0x54 */ u16 x;
    /* 0x56 */ u16 y;
    /* 0x58 */ u16 z;
    // 0x5A..0x78 is reused per `type`, which is why most of it stays unk: type 0
    // keeps its BattleAction at 0x60, type 1 a partner pointer at 0x6C with the
    // creation tick at 0x70 and the projected screen points at 0x60..0x6A (the
    // four corners at 0x60..0x66, the far end at 0x68/0x6A), type 2 the second end
    // of its beam at 0x64/0x66/0x68 and the key at 0x70. Only fields that mean one
    // thing to every writer are named.
    /* 0x5A */ u16 unk5A;
    /* 0x5C */ u16 unk5C;
    /* 0x5E */ u16 unk5E;
    /* 0x60 */ u32 unk60;
    /* 0x64 */ u16 unk64;
    /* 0x66 */ u16 vy;
    /* 0x68 */ u16 unk68;
    /* 0x6A */ u16 unk6A;
    /* 0x6C */ u32 unk6C;
    /* 0x70 */ u16 unk70;
    /* 0x72 */ s16 drawFlags; // g_BattleDrawFlags at creation, to spot a duplicate in the same pass
    /* 0x74 */ s32 halfWidth; // perpendicular offset of the quad's two sides, g_BattleEffectHalfWidths[effect]
    /* 0x78 */ u32 key; // BattleEffectPackKey of the pair, so the second vertex finds the first
} BattleSlot; // Size: 0x7C

// 0xC-byte primitive template BattleInitSpriteEntryBuffers allocates at g_BattleSpritePrimTemplates/D_800926C4:
// a 0x68 tile prim, whose tag word is the OT link plus the prim's length.
typedef struct {
    /* 0x0 */ u8 unk0[3];
    /* 0x3 */ u8 len;
    /* 0x4 */ u32 colorCode; // r0,g0,b0,code: retail stores the literal as one word
    /* 0x8 */ s16 x; // projected screen position, written when the prim is queued
    /* 0xA */ s16 y;
} BattlePrimTemplate; // Size: 0xC

// 0xA-byte entry table BattleInitSpriteEntryBuffers allocates at g_BattleSpriteEntries: where
// BattleSpawnSpriteEntries put an entry on the grid and how long it lives.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 z;
    /* 0x6 */ s8 life; // 0 marks a free entry; set to the entry's frame countdown
    /* 0x7 */ s8 vy; // added to y every frame and itself gains 2: gravity
    /* 0x8 */ s16 groundY; // the y the entry falls back to: it dies once y >= groundY
} BattleSpriteEntry; // Size: 0xA

extern BattleSlot g_BattleEffectSlots[];
extern BattleAction g_BattleEffectActions[];
extern Color4 g_BattleEffectColor;
extern u8 D_800926B9;
extern u8 D_800926BA;
extern u32 g_BattleEffectSpawnTick;
extern u32 g_BattleLineQuadQueueCount;
extern u32 g_BattleLineQuadDrawCount;
extern u16 g_BattleEffectClutPalette[];
extern u16 D_800926AA;
extern u16 D_800926AC;
extern u16 D_800926AE;
extern u16 g_BattleEffectTpage;
extern u16 g_BattleEffectClutId;
extern s16 g_BattleEffectHalfWidths[];
extern u16 g_BattleEffectFrameCluts[];

// CLUT x (0x80092698) and y (0x8009269C). BattleEffectUploadClut reads each of them as a
// short, this unit's other callers only want the low byte.
extern u8 g_BattleEffectClutX[];
extern u8 g_BattleEffectClutY[];
extern s32 g_BattleDrawFlags;
extern VECTOR g_BattleViewOrigin;

// 0xC-byte entry table BattleInitSpriteBuffers allocates at g_BattleSpriteSlots:
// one particle's position, its per-frame movement and its remaining frames.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 life; // 0 marks a free entry; counts down every frame
    /* 0x8 */ s8 vx; // per-frame step added to x
    /* 0x9 */ s8 vz; // per-frame step added to z
    /* 0xA */ s16 vy; // added to y every frame and itself gains 2: gravity
} BattleSpriteSlot; // Size: 0xC

// 0x10-byte primitive template BattleInitSpriteBuffers allocates at g_BattleSpritePrimBuffers/g_BattleSpritePrimBufferCopy:
// a 0x60 tile prim, whose tag word is the OT link plus the prim's length.
typedef struct {
    /* 0x0 */ u8 unk0[3];
    /* 0x3 */ u8 len;
    /* 0x4 */ u32 colorCode; // r0,g0,b0,code: retail stores the literal as one word
    /* 0x8 */ s16 x; // projected screen position, written when the prim is queued
    /* 0xA */ s16 y;
    /* 0xC */ u16 w;
    /* 0xE */ u16 h;
} BattlePrimTemplate16; // Size: 0x10

extern u8 *g_BattleSpriteEntries;
extern BattlePrimTemplate *g_BattleSpritePrimTemplates[];
extern BattlePrimTemplate *D_800926C4;
extern u8 *g_BattleSpriteSlots;
extern u8 *g_BattleSpritePrimBuffers;
extern u8 *g_BattleSpritePrimBufferCopy;
extern u8 *g_BattleGridCells;
extern u8 g_BattleDrawBufferIndex;

// The TIM archive func_800852C4 decompresses: the effect sprite sheet's 12 frame
// TIMs, then the per-effect texture TIMs the loader below reads.
typedef struct {
    /* 0x00 */ u32 unk0;
    /* 0x04 */ u32 frameTims[12];
    /* 0x34 */ u32 unk34;
    /* 0x38 */ u32 unk38;
    /* 0x3C */ u32 unk3C;
    /* 0x40 */ u32 unk40;
    /* 0x44 */ u32 unk44;
    /* 0x48 */ u32 unk48[8];
    /* 0x68 */ u32 unk68;
} BattleEffectTimArchive;

// The palette banks the sprite sheet's TIMs carry, shifted by the third TIM's
// rectangle y (the per-effect brightness offset).
extern u8 g_BattleEffectFrameU1[];
extern u8 g_BattleEffectFrameV1[];
extern u8 g_BattleEffectFrameU2[];
extern u8 g_BattleEffectFrameV2[];
extern u8 g_BattleEffectFrameV4[];
extern u8 g_BattleEffectFrameU[];
extern u8 g_BattleEffectFrameV[];
extern u16 D_80094800[];
extern u16 D_80092678;
extern u16 D_8009267C;
extern u16 D_80092680;
extern u16 D_80092684;
extern u16 D_80092688;
extern u16 D_8009268C;
extern u16 D_80092690;
extern void BattleInitSpriteBuffers(void);
extern void BattleResetLineQuadQueue(void);

extern int rand(void);

extern void BattleDrawLineQuads(s32);
extern void BattleEffectJitterSVector(SVector *pVec);
extern s32 BattleVectorLength(s32 *arg0);
extern s32 BattleVectorLength2D(s32 *arg0);
extern void BattleQueueLineQuad(s32 *pPos, s32 *pPos2, u8 *pColor);
extern void BattleEffectQueueLineQuads(VECTOR *pA, VECTOR *pB, s32 type);
extern void func_800732AC(void *, void *, s32);
extern void func_8007E020(s32);

void BattleEffectUploadClut(u8 *p0, u8 *p1) {
    s32 r;
    s32 b;
    s32 g;

    r = p0[0] - 0x80;
    g = p0[1] - 0x80;
    b = p0[2] - 0x80;
    if (r < 0) {
        r = 0;
    }
    if (g < 0) {
        g = 0;
    }
    if (b < 0) {
        b = 0;
    }
    g_BattleEffectClutPalette[0] = ((r >> 2) & 0x1F) + ((g << 3) & 0x3E0) + ((b << 8) & 0x7C00) | -0x8000;

    r = p1[0] - 0x80;
    g = p1[1] - 0x80;
    b = p1[2] - 0x80;
    if (r < 0) {
        r = 0;
    }
    if (g < 0) {
        g = 0;
    }
    if (b < 0) {
        b = 0;
    }
    D_800926AA = ((r >> 2) & 0x1F) + ((g << 3) & 0x3E0) + ((b << 8) & 0x7C00) | -0x8000;

    D_800926AC = 0;
    D_800926AE = 0x1111;
    g_BattleEffectClutId = LoadClut2((u_long *)g_BattleEffectClutPalette, *(s16 *)g_BattleEffectClutX, *(s16 *)g_BattleEffectClutY);
}
// The slot walk must be a pointer walk: the indexed form (&g_BattleEffectSlots[i])
// loses the biased base register gcc forms over the packet's byte fields and the
// body comes out two instructions short. stpBit is s16 because retail materialises
// the mask with li/or rather than ori, which only a signed 16-bit value produces.
void BattleEffectInitTextures(BattleEffectTimArchive *pTim) {
    TIM_IMAGE tim;
    RECT rect; // unused: retail's frame has 8 bytes of slack under the TIM image
    BattleAction *pAction;
    BattleSlot *pSlot;
    SlotMotion *pPacket;
    u16 *pPal;
    u16 u;
    u16 v;
    s16 stpBit;
    u8 shift;
    s32 i;

    // The sheet's palette is still the unshifted one until the first TIM fills it.
    shift = g_BattleEffectFrameV1[0] == 0;
    for (i = 0; i < 12; i++) {
        OpenTIM(pTim->frameTims[i]);
        ReadTIM(&tim);
        g_BattleEffectFrameU[i] = *(u8 *)&tim.prect->x << 2;
        g_BattleEffectFrameV[i] = *(u16 *)&tim.prect->y;
        D_80094800[i] = GetClut(tim.crect->x, tim.crect->y);
        LoadImage(tim.crect, tim.caddr);
        LoadImage(tim.prect, tim.paddr);
    }

    pAction = &g_BattleEffectActions[0];
    pAction->pFrameU = g_BattleEffectFrameU;
    pAction->pFrameV = g_BattleEffectFrameV;
    pAction->uSize = 0x26;
    pAction->vSize = 0x26;
    pAction->clut = 0;
    pAction->tpage = GetTPage(0, 1, 0x3C0, 0x100);
    pAction->frameCount = 0xC;
    pAction->yAccel = 0;
    pAction->sizeIndex = 0;

    OpenTIM(pTim->unk34);
    ReadTIM(&tim);
    pPal = (u16 *)tim.caddr;
    *pPal = 0;
    stpBit = 0x8000;
    for (i = 1; i < 0x10; i++) {
        pPal[i] |= stpBit;
    }
    if (shift) {
        for (i = 0; i < 0x10; i++) {
            g_BattleEffectFrameV1[i] += *(u8 *)&tim.prect->y;
        }
    }
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    pAction = &g_BattleEffectActions[1];
    pAction->pFrameU = g_BattleEffectFrameU1;
    pAction->pFrameV = g_BattleEffectFrameV1;
    pAction->uSize = 0x1F;
    pAction->vSize = 0x1F;
    pAction->clut = GetClut(tim.crect->x, tim.crect->y);
    pAction->tpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    pAction->frameCount = 0x10;
    pAction->yAccel = -2;
    pAction->sizeIndex = 0;

    OpenTIM(pTim->unk40);
    ReadTIM(&tim);
    pPal = (u16 *)tim.caddr;
    *pPal = 0;
    stpBit = 0x8000;
    for (i = 1; i < 0x10; i++) {
        pPal[i] |= stpBit;
    }
    if (shift) {
        for (i = 0; i < 0xC; i++) {
            g_BattleEffectFrameV2[i] += *(u8 *)&tim.prect->y;
        }
    }
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    pAction = &g_BattleEffectActions[2];
    pAction->pFrameU = g_BattleEffectFrameU2;
    pAction->pFrameV = g_BattleEffectFrameV2;
    pAction->uSize = 0xF;
    pAction->vSize = 0xF;
    pAction->clut = GetClut(tim.crect->x, tim.crect->y);
    pAction->tpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    pAction->frameCount = 0xC;
    pAction->yAccel = 0;
    pAction->sizeIndex = 1;

    // The light-beam action is the second one drawn on transparent texels.
    g_BattleEffectActions[3] = g_BattleEffectActions[1];
    g_BattleEffectActions[3].tpage = (g_BattleEffectActions[3].tpage & 0xFF9F) | 0x40;

    OpenTIM(pTim->unk68);
    ReadTIM(&tim);
    if (shift) {
        for (i = 0; i < 0x10; i++) {
            g_BattleEffectFrameV4[i] += *(u8 *)&tim.prect->y;
        }
    }
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    pAction = &g_BattleEffectActions[4];
    pAction->pFrameU = g_BattleEffectFrameU2;
    pAction->pFrameV = g_BattleEffectFrameV4;
    pAction->uSize = 0xF;
    pAction->vSize = 0xF;
    pAction->clut = GetClut(tim.crect->x, tim.crect->y);
    pAction->tpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    pAction->frameCount = 0x10;
    pAction->yAccel = 0;
    pAction->sizeIndex = 2;

    pSlot = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pSlot++) {
        pPacket = &pSlot->packets[0];
        ((u8 *)&pPacket->tag)[3] = 9;
        *(u32 *)&pPacket->r = 0x2C808080;
        pPacket->code |= 2;
        pSlot->packets[1] = *pPacket;
        pSlot->active = 0;
        pSlot->frame = 0;
    }

    OpenTIM(pTim->unk38);
    ReadTIM(&tim);
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    u = ((u16 *)tim.prect)[0];
    v = ((u16 *)tim.prect)[1];
    D_80092678 = u;
    D_8009267C = v;
    D_80092680 = GetClut(tim.crect->x, tim.crect->y);
    D_80092684 = GetTPage(0, 2, tim.prect->x, tim.prect->y);

    OpenTIM(pTim->unk44);
    ReadTIM(&tim);
    pPal = (u16 *)tim.caddr;
    *pPal = 0;
    stpBit = 0x8000;
    for (i = 1; i < 0x10; i++) {
        pPal[i] |= stpBit;
    }
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    D_80092688 = ((u16 *)tim.prect)[0] << 2 & 0xFF;
    D_8009268C = *(u8 *)&tim.prect->y;
    D_80092690 = GetClut(tim.crect->x, tim.crect->y);
    g_BattleEffectTpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    g_BattleEffectSpawnTick = 0x8000;
    *(u16 *)g_BattleEffectClutX = tim.crect->x;
    *(u16 *)g_BattleEffectClutY = tim.crect->y + 1;

    BattleInitSpriteEntryBuffers();
    BattleInitSpriteBuffers();
    BattleResetLineQuadQueue();
}




void BattleEffectUpdateSlots(void) {
    BattleSlot *p = g_BattleEffectSlots;
    s32 i;
    u32 n;
    u32 v;

    for (i = 0; i < 0x3C; i++, p++) {
        if (p->active != 0) {
            if (p->frame == p->frameCount) {
                p->active = 0;
            } else {
                p->frame++;
                if (p->type == 0) {
                    p->vy += p->unk64;
                    p->y += p->vy;
                }
            }
        }
    }
    n = g_BattleEffectSpawnTick;
    v = g_BattleLineQuadQueueCount;
    g_BattleLineQuadQueueCount = 0;
    g_BattleEffectSpawnTick = n + 1;
    g_BattleLineQuadDrawCount = v;
}

void BattleEffectClearSlots(void) {
    u8 *p = (u8 *)g_BattleEffectSlots;
    s32 i = 0x3B;

    do {
        p[0x50] = 0;
        i--;
        p += 0x7C;
    } while (i >= 0);
}

/* Best attempt: objdiff 94.47%, 1368 bytes against retail's 1376 (two
   instructions short), same calls and branches throughout. Everything from the
   slot loop on is line-for-line: the slot walk, the V0 = slot - camera build,
   the SVECTOR copy that produces the two lwl/lwr pairs, the three-case corner
   switch (bodies must be listed case 0, 1, 2), gte_ldv01/RTPT, the bounding-box
   fill and the u/v block. What is left is the SIX-BLOCK CORNER PROLOGUE: retail
   stores the scratch vertex halves with constant addresses
   (`lui $at,0x1f80; sh $v0,0x12($at); sh $v0,0x10($at)`) and only reuses a
   register for the x half from block 2 on, while gcc 2.7.2 puts 0x1F800012 into
   a register in block 1 and stores both halves through registers. Tried: pure
   literal casts (94.27%), a s16 width local, an SVECTOR *pVec for the x half
   only (94.47%, kept below), w as s16. NOT tried: the permuter.
   Also open: `addiu v1,a3,%lo(D_1F800010)` / `%lo(D_1F8000B0)` vs our
   `addiu v1,a3,0x10` (a relocation-only difference - the TYPE/RELOC exception),
   `sw $v1,0($a0)` (retail stores the tag through the masked address) vs our
   `sw $v1,0($a2)`, and `addu $v0,$v0,$t7` vs our `addu $v0,$t7,$v0` for
   `&pOt[otz]` (try the embedded-assignment lever).
   Struct facts this body established: BattleAction 0x0/0x4 are the per-frame u
   and v offset tables, 0x8/0x9 the quad's texel size, 0xB the size select,
   and its clut at 0xC is tested with `lh`, so it is s16. */

#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc5", func_8007BBA0);
#else
void func_8007BBA0(MATRIX *pMatrix, MATRIX *pRotMatrix, u32 *pOt) {
    u8 *pScratch = (u8 *)0x1F800000;
    SVECTOR *pVec = (SVECTOR *)0x1F800010;
    BattleSlot *pSlot;
    BattleAction *pAction;
    SlotMotion *pPacket;
    u32 *pLink;
    u32 link;
    s32 i;
    s16 w;

    // The six quad corners are rotated once, for three sprite widths.
    *(s16 *)0x1F800014 = 0;
    gte_SetRotMatrixRows_gpr(pRotMatrix);

    w = -0x60;
    *(s16 *)0x1F800012 = w;
    pVec->vx = w;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800030);

    w = 0x60;
    *(s16 *)0x1F800012 = w;
    pVec->vx = w;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800040);

    w = -0x48;
    *(s16 *)0x1F800012 = w;
    pVec->vx = w;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800050);

    w = 0x48;
    *(s16 *)0x1F800012 = w;
    pVec->vx = w;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800060);

    w = -0x20;
    *(s16 *)0x1F800012 = w;
    pVec->vx = w;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800070);

    w = 0x20;
    *(s16 *)0x1F800012 = w;
    pVec->vx = w;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800080);

    gte_SetRotTransMatrix_gpr(pMatrix);

    pSlot = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0) {
            continue;
        }
        if (pSlot->type != 0) {
            continue;
        }
        pAction = (BattleAction *)pSlot->unk60;
        pPacket = &pSlot->packets[g_BattleDrawBufferIndex];

        *(s16 *)(pScratch + 0x10) = pSlot->x - *(s32 *)(pScratch + 0x00);
        *(s16 *)(pScratch + 0x12) = pSlot->y - *(s32 *)(pScratch + 0x04);
        *(s16 *)(pScratch + 0x14) = pSlot->z - *(s32 *)(pScratch + 0x08);
        *(SVECTOR *)(pScratch + 0x20) = *(SVECTOR *)(pScratch + 0x10);

        // Widen the projected point by the pre-rotated corner of this size.
        switch (pAction->sizeIndex) {
        case 0:
            *(u16 *)(pScratch + 0x10) += *(s32 *)(pScratch + 0x30);
            *(u16 *)(pScratch + 0x12) += *(s32 *)(pScratch + 0x34);
            *(u16 *)(pScratch + 0x14) += *(s32 *)(pScratch + 0x38);
            *(u16 *)(pScratch + 0x20) += *(s32 *)(pScratch + 0x40);
            *(u16 *)(pScratch + 0x22) += *(s32 *)(pScratch + 0x44);
            *(u16 *)(pScratch + 0x24) += *(s32 *)(pScratch + 0x48);
            break;
        case 1:
            *(u16 *)(pScratch + 0x10) += *(s32 *)(pScratch + 0x50);
            *(u16 *)(pScratch + 0x12) += *(s32 *)(pScratch + 0x54);
            *(u16 *)(pScratch + 0x14) += *(s32 *)(pScratch + 0x58);
            *(u16 *)(pScratch + 0x20) += *(s32 *)(pScratch + 0x60);
            *(u16 *)(pScratch + 0x22) += *(s32 *)(pScratch + 0x64);
            *(u16 *)(pScratch + 0x24) += *(s32 *)(pScratch + 0x68);
            break;
        case 2:
            *(u16 *)(pScratch + 0x10) += *(s32 *)(pScratch + 0x70);
            *(u16 *)(pScratch + 0x12) += *(s32 *)(pScratch + 0x74);
            *(u16 *)(pScratch + 0x14) += *(s32 *)(pScratch + 0x78);
            *(u16 *)(pScratch + 0x20) += *(s32 *)(pScratch + 0x80);
            *(u16 *)(pScratch + 0x22) += *(s32 *)(pScratch + 0x84);
            *(u16 *)(pScratch + 0x24) += *(s32 *)(pScratch + 0x88);
            break;
        }

        gte_ldv01((SVECTOR *)(pScratch + 0x10), (SVECTOR *)(pScratch + 0x20));
        gte_rtpt();
        gte_stsxy0(&pPacket->x0);
        gte_stsxy1(&pPacket->x3);
        gte_stsz2(pScratch + 0xB0);

        // The quad is the screen-aligned box of the two projected corners.
        pPacket->x1 = pPacket->x3;
        pPacket->y1 = pPacket->y0;
        pPacket->x2 = pPacket->x0;
        pPacket->y2 = pPacket->y3;

        pPacket->u0 = pAction->pFrameU[pSlot->frame - 1];
        pPacket->v0 = pAction->pFrameV[pSlot->frame - 1];
        pPacket->u2 = pPacket->u0;
        pPacket->v1 = pPacket->v0;
        pPacket->u1 = pPacket->u0 + pAction->uSize;
        pPacket->v2 = pPacket->v0 + pAction->vSize;
        pPacket->u3 = pPacket->u0 + pAction->uSize;
        pPacket->v3 = pPacket->v0 + pAction->vSize;

        if (pAction->clut == 0) {
            pPacket->clut = g_BattleEffectFrameCluts[pSlot->frame];
        }

        if (*(s32 *)(pScratch + 0xB0) >= 0x41) {
            *(s32 *)(pScratch + 0xB0) -= 0x40;
        }
        pLink = &pOt[*(s32 *)(pScratch + 0xB0) >> 4];
        link = *pLink;
        *pLink = (u32)pPacket & 0xFFFFFF;
        pPacket->tag = link | 0x09000000;
    }
}
#endif

void BattleEffectSetColor(Color4 *pColor) {
    g_BattleEffectColor = *pColor;
}

void BattleEffectAddSlot(SVector *pVec, s32 action) {
    BattleSlot *pSlot = g_BattleEffectSlots;
    BattleAction *pAction;
    SlotMotion *pMotion;
    s32 i;

    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0) {
            break;
        }
    }
    if (i == 0x3C) {
        return;
    }
    pSlot->active = 1;
    pAction = &g_BattleEffectActions[action];
    pSlot->type = 0;
    pSlot->frame = 0;
    pSlot->unk60 = (u32)pAction;
    pSlot->frameCount = pAction->frameCount;
    pSlot->unk64 = pAction->yAccel;
    pSlot->vy = 0;
    pSlot->x = pVec->vx;
    pSlot->y = pVec->vy;
    pSlot->z = pVec->vz;
    pMotion = &pSlot->packets[0];
    pMotion->tpage = pAction->tpage;
    if (action == 2) {
        pMotion->code &= 0xFE;
        pMotion->r = g_BattleEffectColor.r;
        pMotion->g = D_800926B9;
        pMotion->b = D_800926BA;
    } else {
        pMotion->code |= 1;
    }
    pMotion->clut = pAction->clut;
    pSlot->packets[1] = *pMotion;
}

// Draws the line quad (type 1) slots: a strip from the previous slot's far corners to this
// slot, or a stand-alone cross-section when there is no partner. `value` is the on-screen
// length, then the grey level, then the masked packet address: one variable, because
// separate ones change the register set. The rotation and translation loads are two
// macros inside the loop so that pMatrix stays in a register across SquareRoot0.
void func_8007C280(MATRIX *pMatrix, MATRIX *pRotMatrix, u32 *pOt) {
    u8 *pScratch = (u8 *)0x1F800000;
    BattleSlot *pSlot;
    BattleSlot *pPartner;
    SlotMotion *pPacket;
    s16 *pCorner;
    u32 *pLink;
    u32 link;
    s32 value;
    s32 i;
    s32 dx;
    s32 dy;
    s32 offsetX;
    s32 offsetY;
    s32 a;
    s32 b;
    SVECTOR *pV0;

    *(s16 *)0x1F800018 = 0;
    *(s16 *)0x1F80001C = 0;
    gte_SetRotMatrix_gpr(pMatrix);

    pSlot = g_BattleEffectSlots;
    for (i = 0, pV0 = (SVECTOR *)0x1F800010; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0 || pSlot->type != 1) {
            continue;
        }
        ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->x - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->y - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->z - *(s32 *)(pScratch + 0x08);
        pPacket = &pSlot->packets[g_BattleDrawBufferIndex];
        *(SVECTOR *)(pScratch + 0x20) = *(SVECTOR *)(pScratch + 0x10);
        gte_ldv0(pV0);
        gte_rtps();
        gte_stsxy(&pPacket->x0);

        pSlot->unk68 = pPacket->x0;
        pSlot->unk6A = pPacket->y0;
        pPartner = (BattleSlot *)pSlot->unk6C;
        if (pPartner != 0) {
            dx = (s16)pSlot->unk68 - (s16)pPartner->unk68;
            dy = (s16)pSlot->unk6A - (s16)pPartner->unk6A;
            pCorner = (s16 *)&pPartner->unk60;
            value = SquareRoot0(dx * dx + dy * dy);
            offsetX = dx * pSlot->halfWidth / value;
            offsetY = dy * pSlot->halfWidth / value;

            ((SVECTOR *)(pScratch + 0x10))->vz = 0;
            ((SVECTOR *)(pScratch + 0x10))->vy = -offsetX;
            ((SVECTOR *)(pScratch + 0x10))->vx = offsetY;
            gte_SetRotMatrixRows_gpr(pRotMatrix);
            gte_ldv0(pV0);
            gte_mvmva(1, 0, 0, 3, 0);
            gte_stlvnl(pScratch + 0x50);

            ((SVECTOR *)(pScratch + 0x10))->vy = offsetX;
            ((SVECTOR *)(pScratch + 0x10))->vx = -offsetY;
            gte_ldv0(pV0);
            gte_mvmva(1, 0, 0, 3, 0);
            gte_stlvnl(pScratch + 0x60);

            ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->x - *(s32 *)(pScratch + 0x00);
            ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->y - *(s32 *)(pScratch + 0x04);
            ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->z - *(s32 *)(pScratch + 0x08);
            *(SVECTOR *)(pScratch + 0x20) = *(SVECTOR *)(pScratch + 0x10);
        } else {
            gte_SetRotMatrixRows_gpr(pRotMatrix);
            ((SVECTOR *)(pScratch + 0x18))->vy = -pSlot->halfWidth;
            gte_ldv0((SVECTOR *)(pScratch + 0x18));
            gte_mvmva(1, 0, 0, 3, 0);
            gte_stlvnl(pScratch + 0x50);

            ((SVECTOR *)(pScratch + 0x18))->vy = pSlot->halfWidth;
            gte_ldv0((SVECTOR *)(pScratch + 0x18));
            gte_mvmva(1, 0, 0, 3, 0);
            gte_stlvnl(pScratch + 0x60);
        }

        *(u16 *)(pScratch + 0x10) += *(s32 *)(pScratch + 0x50);
        *(u16 *)(pScratch + 0x12) += *(s32 *)(pScratch + 0x54);
        *(u16 *)(pScratch + 0x14) += *(s32 *)(pScratch + 0x58);
        *(u16 *)(pScratch + 0x20) += *(s32 *)(pScratch + 0x60);
        *(u16 *)(pScratch + 0x22) += *(s32 *)(pScratch + 0x64);
        *(u16 *)(pScratch + 0x24) += *(s32 *)(pScratch + 0x68);

        gte_SetRotMatrixRows_gpr(pMatrix);
        gte_SetTransMatrix_gpr(pMatrix);
        gte_ldv01(pV0, (SVECTOR *)(pScratch + 0x20));
        gte_rtpt();
        gte_stsxy01(&pPacket->x0, &pPacket->x1);
        gte_stsz2(pScratch + 0xB0);

        ((s16 *)&pSlot->unk60)[0] = pPacket->x0;
        ((s16 *)&pSlot->unk60)[1] = pPacket->y0;
        pSlot->unk64 = pPacket->x1;
        pSlot->vy = pPacket->y1;
        if (pSlot->unk6C == 0) {
            continue;
        }

        // Which side of the line through both ends this end's first corner is on decides
        // the winding of the partner's two corners.
        a = ((pCorner[5] - (s16)pSlot->unk6A) * ((s16 *)&pSlot->unk60)[0]) +
            (((s16)pSlot->unk68 - pCorner[4]) * ((s16 *)&pSlot->unk60)[1]) +
            pCorner[4] * (s16)pSlot->unk6A - (s16)pSlot->unk68 * pCorner[5];
        b = ((pCorner[5] - (s16)pSlot->unk6A) * pCorner[0]) +
            (((s16)pSlot->unk68 - pCorner[4]) * pCorner[1]) +
            pCorner[4] * (s16)pSlot->unk6A - (s16)pSlot->unk68 * pCorner[5];
        if (a * b > 0) {
            pPacket->x2 = pCorner[0];
            pPacket->y2 = pCorner[1];
            pPacket->x3 = pCorner[2];
            pPacket->y3 = pCorner[3];
        } else {
            pPacket->x3 = pCorner[0];
            pPacket->y3 = pCorner[1];
            pPacket->x2 = pCorner[2];
            pPacket->y2 = pCorner[3];
        }

        value = 0x40 - pSlot->frame * 8;
        pPacket->r = value;
        pPacket->g = value;
        pPacket->b = value;

        pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (s32)pOt);
        link = *pLink;
        value = (u32)pPacket & 0xFFFFFF;
        *pLink = value;
        *(u32 *)value = link | 0x09000000;
    }
}

// The type-1 (line quad) slot's creation: retail materialises the 1 for `active` through a
// local of its own (a plain `pSlot->active = 1;` re-ranks the whole tail's caller-saved
// set and costs 3.2 points) and reads g_BattleDrawFlags straight into the store.
void BattleEffectAddLineSlot(s32 arg0, VECTOR *pVec, u32 arg2, s32 arg3) {
    BattleSlot *pSlot;
    BattleSlot *pEntry;
    SlotMotion *pMotion;
    u16 clutId;
    s32 u;
    s32 v;
    s32 i;

    pEntry = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pEntry++) {
        if (pEntry->active != 0) {
            if (pEntry->key == arg2) {
                if (pEntry->drawFlags == g_BattleDrawFlags) {
                    return;
                }
            }
        }
    }

    pSlot = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0) {
            break;
        }
    }
    if (i == 0x3C) {
        return;
    }

    u = g_BattleEffectClutX[0] * 4 + 8;
    pMotion = &pSlot->packets[0];
    u = u + arg0 * 4;
    pMotion->u3 = u;
    pMotion->u2 = u;
    pMotion->u1 = u;
    pMotion->u0 = u;
    v = g_BattleEffectClutY[0];
    pMotion->v3 = v;
    pMotion->v2 = v;
    pMotion->v1 = v;
    pMotion->v0 = v;
    pMotion->tpage = g_BattleEffectTpage;
    clutId = g_BattleEffectClutId;
    pMotion->code &= 0xFE;
    pMotion->clut = clutId;
    pSlot->packets[1] = *pMotion;

    pSlot->frameCount = 7;
    pSlot->type = 1;
    v = 1;
    pSlot->active = v;
    pSlot->frame = 0;
    pSlot->x = pVec->vx;
    pSlot->y = pVec->vy;
    pSlot->z = pVec->vz;
    pSlot->drawFlags = g_BattleDrawFlags;
    pSlot->key = arg2;
    pSlot->unk6C = 0;
    pSlot->unk70 = g_BattleEffectSpawnTick;
    pSlot->halfWidth = g_BattleEffectHalfWidths[arg3];

    pEntry = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pEntry++) {
        if (pEntry->active != 0 && pEntry->key == arg2 && pEntry != pSlot && pEntry->type == 1 && pEntry->unk70 == (u16)(g_BattleEffectSpawnTick - 1)) {
            pSlot->unk6C = (u32)pEntry;
        }
    }
}

// Draws the beam (type 2) slots: a quad from this slot's two ends to the partner slot's,
// fading with age. `value` is one variable for the grey level and the masked packet
// address: two would leave the grey level in $v0 and shift the whole register set. The
// scratch halves are written as SVECTOR members so the draw-buffer index load can be
// scheduled above the stores.
void func_8007CAA4(MATRIX *pMatrix, MATRIX *pRotMatrix, u32 *pOt) {
    u8 *pScratch = (u8 *)0x1F800000;
    BattleSlot *pSlot;
    SlotMotion *pPacket;
    u32 *pLink;
    u32 link;
    u32 value;
    s32 i;
    SVECTOR *pV0;
    SVECTOR *pV1;

    gte_SetRotMatrix_gpr(pMatrix);
    pSlot = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0 || pSlot->type != 2 || pSlot->unk60 == 0) {
            continue;
        }
        pV0 = (SVECTOR *)0x1F800010;
        pV1 = (SVECTOR *)0x1F800018;
        ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->x - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->y - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->z - *(s32 *)(pScratch + 0x08);
        ((SVECTOR *)(pScratch + 0x18))->vx = pSlot->unk64 - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x18))->vy = pSlot->vy - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x18))->vz = pSlot->unk68 - *(s32 *)(pScratch + 0x08);
        ((SVECTOR *)(pScratch + 0x20))->vx = ((BattleSlot *)pSlot->unk60)->x - *(s32 *)(pScratch + 0x00);
        pPacket = &pSlot->packets[g_BattleDrawBufferIndex];
        ((SVECTOR *)(pScratch + 0x20))->vy = ((BattleSlot *)pSlot->unk60)->y - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x20))->vz = ((BattleSlot *)pSlot->unk60)->z - *(s32 *)(pScratch + 0x08);
        ((SVECTOR *)(pScratch + 0x28))->vx = ((BattleSlot *)pSlot->unk60)->unk64 - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x28))->vy = ((BattleSlot *)pSlot->unk60)->vy - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x28))->vz = ((BattleSlot *)pSlot->unk60)->unk68 - *(s32 *)(pScratch + 0x08);

        gte_ldv3(pV0, pV1, (SVECTOR *)(pScratch + 0x20));
        gte_rtpt();
        gte_stsxy3(&pPacket->x0, &pPacket->x1, &pPacket->x2);
        gte_stsz(pScratch + 0xB0);
        gte_ldv0((SVECTOR *)(pScratch + 0x28));
        gte_rtps();
        gte_stsxy(&pPacket->x3);

        value = 0x40 - pSlot->frame * 8;
        pPacket->r = value;
        pPacket->g = value;
        pPacket->b = value;

        pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (s32)pOt);
        link = *pLink;
        value = (u32)pPacket & 0xFFFFFF;
        *pLink = value;
        *(u32 *)value = link | 0x09000000;
    }
}

s32 BattleEffectPackKey(s32 a0, s32 a1, s32 a2, s32 a3) {
    return (a3 & 0x7F) | ((a0 << 7) & 0x80) | (a1 << 24) | ((a2 << 8) & 0xFFFF00);
}

// PARK 98.51% (round 677 re-measure: un-parked, whole first output read, no compile errors;
// 98.51% / 564 bytes / 141 insns = retail's EXACT size and count, 8 differing lines, one of
// them the first scan's relocation-only anchor, where we name g_BattleEffectSlots+0x6C and
// retail names D_80092B44 - same linked bytes).
// RESIDUAL: exactly ONE displaced instruction, the 0x70 store. Retail emits
// 'lbu clutY / addiu t2,t0,32 (delay slot) / sb v0 x4 / lhu tpage / move a2,t0 /
// sw a3,112(t0) / sw zero,96(t0) / sh 0x6A / sh 0x68 / sh 0x16 / ...'; this body emits the
// same delay-slot filler and the same bundle but sched2 hoists 'sw a3,112(t0)' into the slot
// the four v sb's would take, pushing them one later. Both scan loops, both loop tails, the
// 0x28-byte packets[0]->packets[1] block copy and the whole creation head are
// instruction-identical.
// DEAD, measured (do not repeat): 3-minute permuter run (PERMUTER_NONE, base=70 best=70,
// 1609 iters); empty do-while barriers between the v group and the store (88.15% / 568 /
// 142) and between the unk68 store and the tpage store (90.23% / 568 / 142) - both split
// the copy loop and cost 'addiu t1,t0,40' its delay slot; the store moved +2 statements
// later in source (BYTE-IDENTICAL, so +/-2 positions do not reach it) and moved up after the
// u byte group (lands after the last u sb) - source position is clamped by sched2 priority
// and never lands between those two; -G0 no change, gcc 2.6.0 84.5x, gcc-2.7.2-cdk does not
// compile the body, -O3 is rejected by cc1. Round 677: '*(volatile u32 *)&pSlot->unk70 = arg3'
// is BYTE-IDENTICAL, i.e. a volatile store is not a scheduling barrier in 2.7.2 either, and
// the alias-set lead is dead by inspection (both spellings emit the same SImode MEM, and
// -fno-strict-aliasing puts them in the same alias set).
// STILL OWED if this is ever matched: the union over 0x6C..0x73 that the two slot views need
// (line: u32 partner, u16 spawnTick, s16 drawFlags; beam: s16 drawFlags, u16 pad6E, u32 key),
// since BattleSlot spells 0x6C u32 / 0x70 u16 / 0x72 s16 for the type-1 quad.
// LOAD-BEARING in this body: the two beam values are READ into locals above the u group
// ('vz = pVec->vz; tick = g_BattleEffectSpawnTick;') and STORED in the bundle
// ('pSlot->unk6A = tick; pSlot->unk68 = vz;'), and 'pMotion->clut' must precede the
// 'code &= 0xFE' set; one read+store statement each measures 90.81%.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc5", func_8007CD44);
#else
void func_8007CD44(s32 arg0, VECTOR *pPos, VECTOR *pVec, u32 arg3) {
    BattleSlot *pSlot = g_BattleEffectSlots;
    BattleSlot *pEntry = g_BattleEffectSlots;
    SlotMotion *pMotion;
    u16 id;
    s32 u;
    s32 vz;
    s32 tick;
    s32 v;
    s32 i;

    for (i = 0; i < 0x3C; i++, pEntry++) {
        if (pEntry->active != 0) {
            if (*(u32 *)&pEntry->unk70 == arg3) {
                if (*(s16 *)&pEntry->unk6C == g_BattleDrawFlags) {
                    return;
                }
            }
        }
    }

    pSlot = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0) {
            break;
        }
    }
    if (i == 0x3C) {
        return;
    }

    pSlot->frameCount = 7;
    pSlot->type = 2;
    pSlot->active = 1;
    pSlot->frame = 0;
    pSlot->x = pPos->vx;
    pSlot->y = pPos->vy;
    pSlot->z = pPos->vz;
    *(u16 *)&pSlot->unk6C = g_BattleDrawFlags;
    pSlot->unk64 = pVec->vx;
    pMotion = &pSlot->packets[0];
    u = g_BattleEffectClutX[0] * 4 + 8;
    pSlot->vy = pVec->vy;
    vz = pVec->vz;
    tick = g_BattleEffectSpawnTick;
    u += arg0 * 4;

    pMotion->u3 = u;
    pMotion->u2 = u;
    pMotion->u1 = u;
    pMotion->u0 = u;
    v = g_BattleEffectClutY[0];
    pMotion->v3 = v;
    pMotion->v2 = v;
    pMotion->v1 = v;
    pMotion->v0 = v;

    *(u32 *)&pSlot->unk70 = arg3;
    pSlot->unk60 = 0;
    pSlot->unk6A = tick;
    pSlot->unk68 = vz;
    pMotion->tpage = g_BattleEffectTpage;
    pMotion->clut = g_BattleEffectClutId;
    pMotion->code &= 0xFE;
    pSlot->packets[1] = *pMotion;

    id = g_BattleEffectSpawnTick - 1;
    pEntry = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pEntry++) {
        if (pEntry->active != 0 && *(u32 *)&pEntry->unk70 == arg3 && pEntry != pSlot && pEntry->type == 2 && pEntry->unk6A == id) {
            pSlot->unk60 = (u32)pEntry;
        }
    }
}
#endif












void func_8007D918(u32 *pOt);

void BattleEffectQueueMatrixPrims(MATRIX *pMat, s32 arg1) {
    MATRIX transposed;

    *(VECTOR *)PSX_SCRATCH = g_BattleViewOrigin;
    TransposeMatrix(pMat, &transposed);
    func_8007BBA0(pMat, &transposed, arg1);
    func_8007C280(pMat, &transposed, arg1);
    func_8007CAA4(pMat, NULL, arg1);
    gte_SetRotMatrix_gpr(pMat);
    func_8007D918(arg1);
    func_8007E020(arg1);
    BattleDrawLineQuads(arg1);
}

void BattleEffectQueuePrims(s32 arg0) {
    *(VECTOR *)PSX_SCRATCH = g_BattleViewOrigin;
    BattleDrawLineQuads(arg0);
}

/*
Best attempt: objdiff 76.82%. Retail computes (vx - 0x18) INSIDE the modulo's
divide sequence (mult; lhu vx; addiu -0x18; mfhi; ...; addu), i.e. the load and
the subtract are emitted before mfhi; every shape tried puts the addiu after the
whole `rand() % 0x30` expansion. Tried: `vx - 0x18 + rand() % 0x30` (73.11%),
`vx + rand() % 0x30 - 0x18` (76.82%), `(s16)(vx - 0x18) + rand() % 0x30` (76.82%,
the cast is folded away), a `u16 v = pVec->vx` temp (65.42%), and two statements
per field (74.65%, the load then hoists above the call). Same under gcc-2.6.0 and
gcc-2.7.2-cdk. Not run through the permuter yet.
void BattleEffectJitterSVector(SVector *pVec) {
    pVec->vx = (s16)(pVec->vx - 0x18) + rand() % 0x30;
    pVec->vy = (s16)(pVec->vy - 0x18) + rand() % 0x30;
    pVec->vz = (s16)(pVec->vz - 0x18) + rand() % 0x30;
}
*/

void BattleEffectJitterSVector(SVector *pVec) {
    u8 offset = 0x18;

    pVec->vx = (pVec->vx - offset) + rand() % 0x30;
    pVec->vy = (pVec->vy - offset) + rand() % 0x30;
    pVec->vz = (pVec->vz - offset) + rand() % 0x30;
}

// s32, not void: retail keeps a nop in the switch guard's delay slot, which gcc
// 2.7.2 only emits for a non-void return type.
s32 BattleEffectAddSlotFromVector(VECTOR *pVec, s32 action) {
    SVector vec;

    vec.vx = pVec->vx;
    vec.vy = pVec->vy;
    vec.vz = pVec->vz;
    switch (action) {
    case 8:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case 0:
        BattleEffectAddSlot(&vec, 0);
        break;
    case 9:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case 1:
        BattleEffectAddSlot(&vec, 1);
        break;
    case 10:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case 2:
        BattleEffectAddSlot(&vec, 2);
        break;
    case 11:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case 3:
        BattleEffectAddSlot(&vec, 3);
        break;
    case 12:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case 4:
        BattleEffectAddSlot(&vec, 4);
        break;
    }
}

s32 BattleEffectIsTwoVertexType(s32 arg0) {
    if (arg0 < 0x10) {
        return 0;
    }
    return arg0 < 0x20;
}

void BattleEffectJitterVector(VECTOR *pSrc, VECTOR *pDst) {
    pDst->vx = pSrc->vx + rand() % 64 - 32;
    pDst->vy = pSrc->vy + rand() % 64 - 32;
    pDst->vz = pSrc->vz + rand() % 64 - 32;
}

void BattleEffectQueueLineQuads(VECTOR *pA, VECTOR *pB, s32 type) {
    VECTOR pos;
    VECTOR step;
    VECTOR prev;
    VECTOR jittered;
    u8 color[3];
    s32 i;
    s32 j;
    s32 u;

    step = *pB;
    step.vx -= pA->vx;
    step.vy -= pA->vy;
    step.vz -= pA->vz;
    BattleVectorLength((s32 *)&step);
    step.vx /= 7;
    step.vy /= 7;
    step.vz /= 7;
    for (i = 0; i < 3; i++) {
        pos = *pA;
        prev = *pA;
        for (j = 0; j < 7; j++) {
            pos.vx += step.vx;
            pos.vy += step.vy;
            pos.vz += step.vz;
            BattleEffectJitterVector(&pos, &jittered);
            switch (type) {
            case 0:
                color[0] = rand() & 0x3F;
                color[1] = rand() % 191 + 0x40;
                color[2] = 0xFF;
                break;
            case 1:
                u = rand() % 256 + 0x40;
                if (u < 0x100) {
                    color[1] = u;
                } else {
                    color[1] = 0xFF;
                }
                color[0] = color[1] = color[1];
                color[2] = u / 3;
                break;
            case 2:
                if (j & 1) {
                    color[2] = 0xFF;
                    color[1] = 0xFF;
                    color[0] = 0xFF;
                } else {
                    color[0] = 0xFF;
                    color[2] = 0;
                    color[1] = 0;
                }
                break;
            }
            if (j != 6) {
                BattleQueueLineQuad((s32 *)&prev, (s32 *)&jittered, color);
            } else {
                BattleQueueLineQuad((s32 *)&prev, (s32 *)pB, color);
            }
            prev = jittered;
        }
    }
}
void BattleEffectQueueLineByType(s32 arg0, s32 arg1, s32 arg2) {
    switch (arg2) {
    case 0x11:
        BattleEffectQueueLineQuads(arg0, arg1, 0);
        break;
    case 0x12:
        BattleEffectQueueLineQuads(arg0, arg1, 1);
        break;
    case 0x13:
        BattleEffectQueueLineQuads(arg0, arg1, 2);
        break;
    }
}

void BattleInitSpriteEntryBuffers(void) {
    BattleSpriteEntry *pEntry;
    s32 index;
    s32 i;

    g_BattleSpriteEntries = HeapAlloc(BATTLE_SPRITE_ENTRY_MAX * sizeof(BattleSpriteEntry), 0);
    g_BattleSpritePrimTemplates[0] = HeapAlloc(BATTLE_SPRITE_ENTRY_MAX * sizeof(BattlePrimTemplate), 0);
    D_800926C4 = HeapAlloc(BATTLE_SPRITE_ENTRY_MAX * sizeof(BattlePrimTemplate), 0);
    pEntry = (BattleSpriteEntry *)g_BattleSpriteEntries;
    for (i = 0; i < BATTLE_SPRITE_ENTRY_MAX; i++) {
        index = i;
        // The copy keeps the counter live; retail keeps both the counter and a copy.
        g_BattleSpritePrimTemplates[0][index].len = 2;
        g_BattleSpritePrimTemplates[0][index].colorCode = 0x6880B0F0;
        // The empty block is load-bearing: it splits the basic block so the four
        // template-pointer loads are not merged (retail loads each one separately).
        do {
        } while (0);
        D_800926C4[index].len = 2;
        D_800926C4[index].colorCode = 0x6880B0F0;
        pEntry->z = 0;
        pEntry->y = 0;
        pEntry->x = 0;
        pEntry->life = 0;
        pEntry->z = 0;
        pEntry->x = 0;
        pEntry++;
    }
}



void BattleSpawnSpriteEntries(VECTOR *pSrc, s32 count) {
    BattleSpriteEntry *pEntry = (BattleSpriteEntry *)g_BattleSpriteEntries;
    u16 vx;
    u16 vz;
    s32 a;
    s32 b;
    s32 row;
    s32 col;
    u16 v;
    s32 index;
    s32 i;

    for (i = 0; i < 0xFB; i++, pEntry++) {
        if (count == 0) {
            break;
        }
        if (pEntry->life == 0) {
            vx = pSrc->vx - 32 + rand() % 64;
            pEntry->x = vx;
            a = vx << 16;
            vz = pSrc->vz - 32 + rand() % 64;
            pEntry->z = vz;
            b = vz << 16;
            col = a >> 24;
            row = (b >> 24) << 7;
            index = row + col;
            v = *(u16 *)(g_BattleGridCells + index * 4);
            pEntry->groundY = v;
            pEntry->y = v;
            pEntry->vy = -(rand() % 10 + 10);
            pEntry->life = 0x14;
            count--;
        }
    }
}

// PARK 92.53% at retail's exact size (528 bytes, 131 instructions). NOTE FIX: the
// previous park was measured on a body with stride 0xA per iteration where retail's
// loop advances the entry pointer 0x14 (= two 0xA entries, counter steps 2), so the
// old note's body visited half the array it should; the parked body below is
// semantically right and scores the same 92.53%. The prologue, the giv anchor
// (entry+7), the multiply chain, the three-vertex RTPT block and the OT link are
// INSTRUCTION-IDENTICAL to retail; the whole residual is one permutation of five
// caller-saved registers holding the loop longs:
//   retail  regular entry=$t1 anchor=$a1 prim=$a2 n=$a3 i=$t0
//   ours    entry=$a0 anchor=$a2 prim=$a3 n=$t0 i=$t1
// i.e. ours is retail shifted one register towards caller-saved, and the cause is
// visible in the prologue: retail emits 'addu $t1,$a0,$v0' (the loaded
// g_BattleSpriteEntries pointer dies and the entry base takes a NEW register) while
// every spelling we have tried emits 'addu $a0,$a0,$v0' (the base coalesces into
// the pointer's $a0, so the four remaining longs each take one register lower).
// Tried this round with no effect on that coalesce or the score: pEntry += 2 to fix
// the stride (92.53), '&((BattleSpriteEntry *)g_BattleSpriteEntries)[buffer * 2]'
// (92.49), an explicit 'u8 *pEntries = g_BattleSpriteEntries;' local (92.49 - gcc
// optimises the local away and still coalesces). Previously tried (round 312):
// eight declaration permutations, 'i = buffer' hoisted before the loop init
// (92.78 but 524 bytes, one instruction short), s32/u32 camera reads, u32
// state/counter; preset screen 2.6.0 93.42, 2.7.2-cdk 82.89, -O3 92.52, -G0 92.52.
// The permuter cannot run on this body (the inline-asm GTE macros fail its parser),
// so this one needs either a source shape that stops the coalesce or an allocator
// build with different REG_ALLOC_ORDER. Facts: g_BattleSpritePrimTemplates is an ARRAY of
// prim-template pointers indexed by g_BattleDrawBufferIndex (D_800926C4 is element
// 1); BattleSpriteEntry is 0xA bytes, groundY is s16 read with lh and the gravity
// tail compares a s16 copy of y; the function needs 'extern void
// func_8007D918(u32 *pOt);' in scope for BattleEffectQueueMatrixPrims, which calls
// it.
// PARK 98.71% at retail's exact size (528 bytes, 131 instructions). The prologue,
// the multiply chain, the GTE load/rtpt block, both loop shapes and the gravity tail
// are now instruction-identical; the old 92.53% note was stale on two points.
// Two fixes this round, both real: 'n = 0' belongs AFTER gte_rtpt() (retail's
// 'move a3,zero' is the instruction after RTPT, not before it) - that alone removed
// the whole five-register shift the old note blamed on the a0 coalesce (92.53 ->
// 98.48) - and the OT bucket address wants the offset-first cast sum
// '(u32 *)((sz >> 4) * 4 + (u32)pOt)' for retail's index-first 'addu v0,v0,t6'
// (98.48 -> 98.71); the three gte_stsxy0/1/2 addresses written as three pointer
// locals reproduce retail's three 'addiu a0/a1/v0' before the three swc2.
// REMAINING (register naming only, 24 differing lines): retail's 'or a0,a0,t7;
// sw a0,0(v1)' reuses the loaded link register as the OR destination where ours
// allocates the dead v0 ('or v0,a0,t7'), at all three sites; and in the third block
// the scheduler puts 'addiu a2,a2,36' (pTemplate += 3) where retail has
// 'and v1,v1,t3'. Measured dead: 'link |= 0x02000000;' (the in-place form grows
// the frame, 134 insns / 540 bytes / 92.45%), routing the second store through a
// reassigned pLink (byte-identical to the cast form, 98.71), and preset screens
// gcc-2.6.0 98.14 / gcc-2.7.2-cdk fails to compile. The permuter cannot parse this
// body (inline-asm GTE macros).
// Round 501 re-measure: 98.71% / 528 bytes / 131 insns, unchanged - the body below is
// still the best. lever.py l-a-gte-body-s-statement-order already records this
// function's residual as terminal: retail's 'or a0,a0,t7' reuses the loaded link
// register as the OR destination (an in-place update) where the compile allocates
// the dead $v0, at all three sites, plus one scheduler-placed pair (the third
// block's 'addiu a2,a2,36' vs retail's 'and v1,v1,t3'). The in-place form
// 'link |= 0x02000000;' grows the frame (134 insns / 540 bytes / 92.45), measured
// in a previous round. Instruction multiset, call set, both loop shapes and the
// gravity tail are retail's.
// Round 551: un-parked, re-measured 98.71% / 528 bytes / 131 insns (retail's exact size); park note above is accurate. Tried this round and left in: the masked-address store written as a DIRECT cast deref '*(u32 *)((u32)(pTemplate + k) & 0xFFFFFF) = link | 0x02000000;' instead of a reassigned pLink pointer local - byte-identical to the park's form (same 98.71, same 24 lines), kept because it is the plainer source. Also measured: reversing the pXy0/pXy2 declaration order - no change. All 24 differing lines are ONE register pair flip (retail puts the +8 stsxy address and the 'or 0x02000000' result in a0; this body puts both in v0, and correspondingly puts the +32 stsxy address in a0 where retail has v0), plus one scheduler-placed pair in the third block (retail: 'and v1,v1,t3' before 'addiu a2,a2,36'; here the reverse). Not a source shape: a0 is dead at every one of those insns in this body too, so it is local-alloc's pick of the dying register, not a statement order. The permuter cannot parse the inline-asm GTE macros.
// PARK 98.71% HELD (round 650 redo lane): un-parked, whole first output read, re-measured 98.71% / 528 bytes / 131 insns = retail EXACT size, 24 differing lines: the pXy triple (retail addiu a0,+8 / v1,+20 / v0,+32, ours v0 / v1 / a0), the three "or a0,a0,t7 / sw a0,0(v1)" (ours "or v0,a0,t7 / sw v0,0(v1)"), and one sched2 pair in the third block. Round 650 measured dead: (1) "link |= 0x02000000;" plus a separate store = 93.32% / 536 bytes / 133 insns with a NEW saved s1 - the shared link allocno then spans the OR; (2) a shared u32 "tag" local for the OR result = 92.22% / 540 / 134, same cascade; (3) a typed u32 pointer local used as BOTH the masked value and the store base is BYTE-IDENTICAL to the raw double cast (98.71, same 24 lines), so the cast is not the residual; (4) PER-SITE link variables - the one spelling that DOES coalesce the OR in place at all three sites, giving retail exact "lw v0,0(a0) / or v0,v0,t7" - measures 96.78% / 532 / 132 because the bucket address and the load then swap ("addu a0,v0,t6 / lw v0,0(a0)" where retail has "addu v0,v0,t6 / lw a0,0(v0)"). So the load register and the OR destination are ONE hand-out: only the shared link reproduces retail load, and only a single-range link coalesces the OR (mirror of lever a-named-local-for-the-merged-flag-index-cannot-coalesce-onto-a-dying-operand). Permuter still cannot parse the inline-asm GTE macros (round 648 PERMUTER_NONE base=70).
// ROUND 670 (park HELD at 98.71% / 528 bytes / 131 insns; 5 scored runs, no new best). THE MECHANISM IS NOW NAMED, and it is local-alloc's regs_set rule, not a scheduler or statement-order question: a qty that is SET MORE THAN ONCE in the block lands in regs_set, so combine_regs refuses to pair the 'or' result with it - which is exactly why the shared 'u32 link' (n_times_set 3) can never take a0 for the OR while a per-site link (n_times_set 1) does. Measured this round, all real code at retail's exact size unless stated: (1) ANONYMOUS DYING LOAD, 'link = *pLink | 0x02000000;' with the shared link (i.e. the OR's source is an unnamed qty that dies at the OR) = 95.33% / 532 / 132 - the OR does coalesce in place, but onto the dying BUCKET register ('addu a0,v0,t6 / lw v1,0(a0) / sw v0,0(a0) / or a0,v1,t7') and the bucket sum loses its in-place addu, so the anonymous load is strictly worse. (2) PER-SITE POINTERS PLUS PER-SITE LINK (pLink0/1/2 and link0/1/2, both single-def, '|' or '|=' identical) = 98.41% / 528 / 131, THE FIRST SPELLING TO GET RETAIL'S IN-PLACE addu AND RETAIL'S IN-PLACE or AT THE SAME TIME: 'addu v0,v0,t6' is retail's, and site 2's whole link block comes out instruction-for-instruction retail ('lw a0,0(v0) / addiu v1,a2,12 / and v1,v1,t3 / sw v1,0(v0) / or a0,a0,t7 / sw a0,0(v1)'). (3) Per-site link with the SHARED pLink reproduces the old 96.78% / 532 / 132 exactly, so the per-site POINTER is what buys the bucket addu and the second point. WHAT IS LEFT IN (2), 32 differing lines: sites 1 and 3 SWAP the load and the mask ('lw v1,0(v0) / and a0,a2,t3 / sw a0,0(v0) / or v1,v1,t7 / sw v1,0(a0)' against retail's a0 load and v1 mask), plus the unchanged pXy triple (retail addiu a0,+8 / v1,+20 / v0,+32) and the third block's sched2 pair. Site 2 is the exception because its mask address 'addiu v1,a2,12' is hoisted into the group before, so that mask already owns v1 and the load takes a0 - i.e. the remaining tie is QTY PRIORITY, mask (n_refs 2: store value and store base) over load (n_refs 1), and the mask then gets the first free register a0. Not closable by spelling: the mask has to be the store base too (retail's sw v1,0(v1) shape), any fresh copy of '(u32)(pTemplate + k) & 0xFFFFFF' is CSEd into one qty, and giving the mask a named local only makes its range longer. Next agent: rebuild that 98.41 body as four lines per site - pLinkK = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (u32)pOt); linkK = *pLinkK; *pLinkK = (u32)(pTemplate + K) & 0xFFFFFF; *(u32 *)((u32)(pTemplate + K) & 0xFFFFFF) = linkK | 0x02000000; - with pLink0/1/2 and link0/1/2 declared at the top, and re-measure it before trying anything else; the missing piece is one register hand-out at two of three sites.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc5", func_8007D918);
#else
void func_8007D918(u32 *pOt) {
    BattlePrimTemplate *pTemplate;
    BattleSpriteEntry *pEntry;
    u8 *pScratch = (u8 *)0x1F800000;
    u32 *pLink;
    s16 *pXy0;
    s16 *pXy1;
    s16 *pXy2;
    s32 camX;
    s32 camY;
    s32 camZ;
    u32 link;
    s32 buffer;
    s16 y;
    s32 i;
    s32 n;

    camX = *(s32 *)(pScratch + 0x00);
    camY = *(s32 *)(pScratch + 0x04);
    camZ = *(s32 *)(pScratch + 0x08);
    buffer = g_BattleDrawBufferIndex;
    pEntry = (BattleSpriteEntry *)(g_BattleSpriteEntries + buffer * sizeof(BattleSpriteEntry));
    pTemplate = (BattlePrimTemplate *)g_BattleSpritePrimTemplates[buffer];
    n = 0;
    for (i = buffer; i < 0xFC; i += 2, pEntry += 2) {
        if (pEntry->life == 0) {
            continue;
        }
        *(s16 *)(pScratch + 0x10) = pEntry->x - camX;
        *(s16 *)(pScratch + 0x12) = pEntry->y - camY;
        *(s16 *)(pScratch + 0x14) = pEntry->z - camZ;
        if (n == 0) {
            gte_ldv0((SVECTOR *)(pScratch + 0x10));
            n = 1;
        } else if (n == 1) {
            gte_ldv1((SVECTOR *)(pScratch + 0x10));
            n = 2;
        } else {
            gte_ldv2((SVECTOR *)(pScratch + 0x10));
            gte_rtpt();
            n = 0;
            pXy0 = &pTemplate[0].x;
            pXy1 = &pTemplate[1].x;
            pXy2 = &pTemplate[2].x;
            gte_stsxy0(pXy0);
            gte_stsxy1(pXy1);
            gte_stsxy2(pXy2);
            gte_stsz1(pScratch + 0xB0);
            pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (u32)pOt);
            link = *pLink;
            *pLink = (u32)(pTemplate + 0) & 0xFFFFFF;
            *(u32 *)((u32)(pTemplate + 0) & 0xFFFFFF) = link | 0x02000000;
            gte_stsz2(pScratch + 0xB0);
            pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (u32)pOt);
            link = *pLink;
            *pLink = (u32)(pTemplate + 1) & 0xFFFFFF;
            *(u32 *)((u32)(pTemplate + 1) & 0xFFFFFF) = link | 0x02000000;
            gte_stsz(pScratch + 0xB0);
            pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (u32)pOt);
            link = *pLink;
            *pLink = (u32)(pTemplate + 2) & 0xFFFFFF;
            *(u32 *)((u32)(pTemplate + 2) & 0xFFFFFF) = link | 0x02000000;
            pTemplate += 3;
        }
        y = pEntry->y + pEntry->vy;
        pEntry->y = y;
        if (y >= pEntry->groundY) {
            pEntry->life = 0;
        }
        pEntry->vy += 2;
    }
}
#endif








void BattleInitSpriteBuffers(void) {
    u8 *pTemplateBuf;
    BattleSpriteSlot *pSlot;
    BattlePrimTemplate16 *pTemplate;
    s32 i;

    g_BattleSpriteSlots = HeapAlloc(0x1950, 0);
    pTemplateBuf = HeapAlloc(0x21C0, 0);
    g_BattleSpritePrimBuffers = pTemplateBuf;
    g_BattleSpritePrimBufferCopy = HeapAlloc(0x21C0, 0);
    pSlot = (BattleSpriteSlot *)g_BattleSpriteSlots;
    pTemplate = (BattlePrimTemplate16 *)pTemplateBuf;
    for (i = 0; i < 0x21C; i++, pSlot++, pTemplate++) {
        pTemplate->len = 3;
        pTemplate->colorCode = 0x60FFD0A0;
        pTemplate->w = rand() % 3 + 2;
        pTemplate->h = rand() % 3 + 2;
        pSlot->z = 0;
        pSlot->y = 0;
        pSlot->x = 0;
        pSlot->life = 0;
        pSlot->vz = 0;
        pSlot->vy = 0;
        pSlot->vx = 0;
    }
    func_800732AC(g_BattleSpritePrimBufferCopy, g_BattleSpritePrimBuffers, 0x21C0);
}


/* PARK 80.47% at 932 bytes / 233 insns against retail's 940 / 235: TWO
   INSTRUCTIONS SHORT, so it can never link. Kept because it is the closest body by
   a wide margin (the pointer-walk shape it replaces was 78.83% / 940 / 235).
   THE FIND THIS ROUND: indexing the slot array instead of walking a pointer -
   `pSlot = &((BattleSpriteSlot *)g_BattleSpriteSlots)[i];` INSIDE the loop - makes
   gcc keep the `dy / 2` divisor in the loop. The loop now emits retail's own
   `srl v1,s3,0x1f / addu v1,s3,v1 / sra v1,v1,0x1` immediately before the `div`,
   the sp+0x40 spill of the hoisted divisor is gone, and the frame is retail's
   0x68 with an identical saved set (0x40..0x64) and epilogue. The preheader
   `sra v0,s4,0x1f / subu` pair also moved back into the loop, matching retail's
   correction in the rand() delay slot. The vec/norm build, the length/6 budget,
   the count clamp, the three-arm spray and the height/gravity tail all line up.
   Residuals, read off the 2-instruction deficit plus these rows:
   (a) TWO INDUCTION REGISTERS: retail keeps s7 = base and s1 = base + 2 and
   increments both (`addiu s1,s1,12` plus `addiu s7,s7,12`); this body counts a
   byte offset in s7 (`move s7,zero` before the loop) and forms s1 = base + s7
   once, so stores come out at 0/2/4/6/8/9/10(s1) where retail has -2/0/2/4/6/7/8
   (s1) with x through s7. That is 1 of the 2 missing insns, and it is why retail
   anchored at +2: y..vy then fit 0..8 and only x needs the base register.
   (b) THE PREHEADER APPLIES THE `len2 >> 31` CORRECTION TWICE: it stores the
   corrected `spread` at sp+0x38 and then subtracts the correction again in the
   loop, where retail stores it uncorrected and corrects once. Harmless (len2 is
   clamped >= 0 by `if (len2 < 0x10) len2 = 0;`, so both corrections are zero),
   but it is 2 of our insns and not the source's shape.
   (c) `li v0,0xfffc` / `li v0,0xfff0` where retail has `li v0,-4` / `li v0,-16`:
   the two negative stores want a signed spelling. On the pointer-walk body an s16
   temp bought 79.08 vs 78.83; not tried on this body.
   (d) the two norm loads are merged here (`lw v0,16(sp); lw v1,24(sp); sw; sw`)
   where retail has load/nop/store pairs.
   (e) the spawn sums fold the `-0x10` after the `% 32`; retail hoists it into the
   bgez delay slot as `addiu a1,v0,-0x10`.
   Tried this round, both worse: the correction inlined at the four uses (74.59%,
   236 insns) and an early `pBase` local with `&pBase[i]` (79.81%, 230 insns - it
   reloads g_BattleSpriteSlots after the two vector calls). Not a preset question:
   the pointer-walk body measured gcc 2.6.0 80.00, cdk 72.27, and -O3 / -G0
   unchanged. Next: permute THIS body (the /2 hoist that defeated the two earlier
   permuter runs is gone) or find the second induction register.
*/
// PARK 80.47% (round 538 re-measure of the un-parked body: 932 bytes / 233 insns against retail's 940 / 235, so it still cannot link; whole first output read, no compile errors).
// Round 538 analysis of retail's loop, for whoever picks this up: retail keeps TWO induction registers into the same 0xC table, s7 = slot base (loaded once in the BattleVectorLength delay slot) and s1 = s7 + 2, both advanced by 0xC; x is stored through s7 and every other field through s1 at offsets 0/2/4/6/7/8 (y/z/life/vx/vz/vy). That is a giv pair at base+0 and base+2 - the C form that produces it must take &pSlot->y somewhere, which this body does not, so the +2 giv (2 of retail's 4 loop-tail/head instructions) is not reachable by rewriting the field accesses alone. The indexing form ('pSlot = &((BattleSpriteSlot *)g_BattleSpriteSlots)[i]' inside the loop) is what keeps dy/2 in the loop and is worth ~1.6 points over the pointer walk, which does hit retail's 940 / 235 but scores 78.83.
// Residual (c) from the older notes is REAL, not a display artifact: retail's .s has 'addiu $v0,$zero,-0x4' / '-0x10' (opcode 0x2402) where this body's 'pSlot->vy = -4' / 'pSlot->y = -0x10' reach maspsx's 'li' as 0xFFFC / 0xFFF0 and expand to 'ori' (0x3402) - same value, different word - so those constants want a signed s16 spelling (the pointer-walk body gained 78.83 -> 79.08 from exactly that on one of the two sites).
// Round 616: re-measured the body below unchanged (80.91% / 932 / 233) and measured the pointer-walk form with this body's field types: 76.68% / 944 bytes / 236 insns, and its preheader shows why (a) is not a source question the pointer walk answers - one induction register only, chosen at base+4 ('addiu s1,s3,4', life read as 'lh 0x2(s1)', x stored at -4(s1)), so the 0xA-byte field span is covered by a SINGLE giv in that form too, AND dy/2 is hoisted to a sp+0x40 spill ('subu v0,s4,v1 / sra v0,v0,0x1 / ... / sw v0,64(sp)'). Retail's two givs at base+0 and base+2 therefore come from two source pointers 2 bytes apart (x through one, y..vy through the other), not from any field-access spelling of one pointer; the indexing form keeps dy/2 in the loop but reaches neither the second giv nor retail's 235. Do not re-measure the pointer walk for (a).
// Round 551: re-measured 80.91% (up from 80.47), still 932 bytes / 233 insns against retail's 940 / 235. Whole first output read, no compile errors. THE FIX THIS ROUND: BattleSpriteSlot y, z and vy are SIGNED - retail reaches both negative stores as 'addiu v0,zero,-0x4' and '-0x10' (signed li) where this body emitted the ori-expanded 0xFFFC / 0xFFF0, and gcc then also computes '1 - rand() % (dy/2)' as 'li 1 / subu' instead of retail's 'negu / addiu'. With y/z/vy as s16 those constants and stores now match; +0.44 points and the field comments are honest (a particle y that goes negative and a vy that gains 2). Residuals, re-read: (a) the missing second induction register, still the whole size deficit - retail keeps s7 = slot base and s1 = s7 + 2 and advances both, this body keeps one register and addresses at 0/2/4/6/8/9/10 where retail has -2/0/2/4/6/7/8; that is one preheader 'addiu s1,s7,2' plus one tail 'addiu s1,s1,12' = exactly the 2 missing insns. The pointer-walk form DOES reach 940/235 but scores 78.83 because it lets the loop optimiser hoist dy/2 into a sp+0x40 spill; the indexing form is what keeps the 'srl/addu/sra' + 'div' in the loop where retail has it, so the two cannot be had from one body by rewriting the field accesses. (b) the dy >= 9 arm: retail calls rand() FIRST and stores life after it ('lhu a2,0x30(sp)' after 'mfhi'), this body stores life before the call (in the jal delay slot); with life = count written after the rand() expression that arm should fall in - not tried. (c) the two norm loads are merged. (d) '1 - rand() % (dy/2)' still 'li 1 / subu' vs retail 'negu / addiu'. (e) the x/z spawn sums fold the -0x10 after the % 32 where retail hoists 'addiu a1,v0,-0x10' into the bgez delay slot. Not a preset question (2.6.0 / cdk / -G0 / -O3 all measured worse in earlier rounds). The permuter is not allowed below 99%.
// PARK 81.43% (932->920 bytes / 230 insns against retail's 940 / 235; round 638 re-measure of the un-parked body, whole first output read, no compile errors). Round 638 changed THREE things over the 80.91 body, each measured: (1) THE BASE POINTER IS A LOCAL - 'pSlots = (BattleSpriteSlot *)g_BattleSpriteSlots;' before the vec math. Retail loads it ONCE ('lui s7,%hi(g_BattleSpriteSlots)' + 'lw s7,%lo(...)' in the BattleVectorLength delay slot); every body that spells the global inside the loop reloads it there ('lui v0/lw v0/addu s1,v0,s7') because rand/VectorNormal may clobber a non-const pointer global. (2) 'dy = __builtin_abs(pA->vy - pB->vy);' reproduces retail's two-step 'subu v0,v0,v1 / bgez v0 / move sX,v0 (delay slot) / negu sX,sX'. The old 'dy = ...; if (dy < 0) dy = -dy;' folds to a bare 'subu s3,v1,v0' (one insn short) and a ternary folds the same way - this is lever [d-sign-known-ternary-folds], +0.52 points on its own. (3) field types stay as round 551 left them (y/z/vy s16). WHAT IS LEFT, and the sizes: retail 940/235 vs this body 920/230. The 5-insn deficit is exactly (a) the SECOND INDUCTION REGISTER - 2 insns - (d) the merged norm copies, 2 - and 1 for the hoisted dy/2, and (a) IS REACHABLE: the POINTER WALK 'for (i = 0; i < 0x218; i++, pSlot++)' over the base local DOES give two registers incremented by 12 (tools/scripts/cc1_probe.sh reproduces it; every pSlots[i] spelling gives one), and in this unit it measured 80.08% at 940 bytes / 235 insns = retail's EXACT size for the first time. It still loses on two things, both visible in its diff: its derived giv lands at base+4 ('addiu s1,s6,4', field offsets -4..+6) where retail has base+2 ('addiu s1,s7,2', offsets -2..+8), which misaligns every field access, and it hoists 'dy/2' to a stack slot ('sra v0,s8-v1 / sra v0,v0,1 / sw v0,64(sp)') where retail keeps the srl/addu/sra + div in the loop. NEXT: work the walk form, not this one - its access-offset set is identical to retail's (0,2,4,6,8,9,10 plus the vx/vz reads), so the +2 has to come from statement order or from how the y store is written; the walk body is in the previous note's shape with pSlot-> accesses and 'pSlot++' in the for clause, all else as below. Also measured dead this round: 'q = len2 / 7;' inside the loop with no 'spread' local (79.14 / 916 / 229 - gcc keeps the whole division in the loop, so retail's split of the /7 into a preheader half plus an in-loop 'sra 31 / subu' pair is NOT a source spelling and stays unexplained).
// Round 662: re-measured the parked body un-parked at 81.43% / 920 bytes / 230 insns (whole first output read, no compile errors) - the 81.43% note above is NOT stale. Also confirmed in ~30 s with cc1_probe.sh (two probes, no diffs spent): the pointer walk mints ONE derived giv and it lands at base+4 ('addu $17,$19,4' with life read as 'lh 2($17)', x at -4($17)) while retail's two registers are base+0 (x) and base+2 (y..vy, 'addiu s1,s7,2', offsets -2..+8), so the missing +2 CANNOT come from loop.c's own giv-offset choice on this field-access set - it needs a second SOURCE pointer 2 bytes into the entry (a member sub-struct at offset 2, or retail's code taking the address of the y-group), which is the one spelling not yet tried. Everything else in the deficit stands as listed below (norm-copy merge -2, hoisted dy/2 -1).
// PARK 84.75% (928 bytes / 232 insns against retail's 940 / 235; round 671 re-measure after the two fixes below, whole first output read, no compile errors).
// Round 671, up from 81.43: (1) the dy >= 9 arm's STATEMENT ORDER - 'pSlot->vy = -(rand() % (dy / 2)) + 1;' BEFORE 'pSlot->life = count;' (retail calls rand() first and loads count after mfhi, then stores life, then negu/addiu, then the vy store; the old body stored life in the rand jal slot). 81.43 -> 83.80. (2) the same store spelled as a negation instead of a subtraction - '-(rand() % (dy / 2)) + 1' emits retail's 'negu v1,v1 / addiu v1,v1,1' where '1 - rand() % (dy / 2)' emitted 'li v0,0x1 / subu v0,v0,v1'. 83.80 -> 84.75. Both arms now match retail instruction for instruction.
// WHAT IS LEFT, 3 insns / 12 bytes, all in the loop or its preheader:
// (a) dy/2 is HOISTED into the preheader ('subu v0,s7,v1 / sra s8,v0,0x1') where retail recomputes 'srl v1,s3,0x1f / addu v1,s3,v1 / sra v1,v1,0x1' in the loop before the div. Net -1 insn.
// (b) the preheader adds a sign correction to len2 / 7 ('sra v1,s3,0x1f / subu v0,v0,v1') that retail does not emit; retail's /7 is the bare 0x92492493 'mult / mfhi / addu / sra 2', i.e. gcc knew the dividend was non-negative there and does not know it in this body though both clamp 'if (len2 < 0x10) len2 = 0'. Next: probe '(u32)len2 / 7' and a 'spread = len2 / 7' on a u32 copy - the clamp compares are signed in retail (slti), so if the unsigned magic differs it is not that.
// (c) the two norm copies are merged ('lw v0,16(sp) / lw v1,24(sp) / sw / sw') where retail has load/nop/store pairs: -2 insns.
// (d) still ONE induction register: mine anchors s1 at the slot base (x stored at 0(s1), y 2, z 4, life 6, vx 8, vz 9, vy 10) where retail keeps s7 = base for x and s1 = base+2 for y..vy. Round 662's probe says no field-access spelling of one pointer produces the +2 giv; the untried shape is a second SOURCE pointer 2 bytes into the entry.
// Register allocation is off by one slot (retail pA in s6 / dy in s3 / i in fp vs this body s5 / s7 / s6) and follows from (a)-(d), not from the source.
// Round 691: re-measured the parked body un-parked at 84.75% / 928 / 232 - the note above is NOT stale - and
// spent the round on the last untried spelling round 662 named for (d), a SECOND SOURCE POINTER 2 bytes into the
// entry. Result: it is not a source pointer, it is loop.c's own derived-giv offset, and gcc's choice on this field
// set is always base+4. Two bodies measured, neither better than the park:
//   1. the plain pointer walk with this body's field types and the round-671 statement order/negation fixes:
//      84.63% / 952 bytes / 238 insns (retail 940 / 235) - the walk does not even reproduce the 940 / 235 that
//      round 638 saw, because the /7 sign-correction residual (b) and the merged norm copies (c) came back with it.
//   2. the same walk with the y..vy group reached through a typed view of the entry starting at &pSlot->y
//      (`BattleSpriteMotion *pMotion = (BattleSpriteMotion *)&pSlot->y;`, offsets 0..8): the derived giv STILL
//      lands at base+4 (`addiu s1,s3,4`, life read as `lh 2(s1)`, x at -4(s1)), so a +2 source pointer does not
//      shift it; the extra live pointer costs a saved register (frame 0x70 against retail's 0x68) and spills the
//      hoisted dy/2 to sp+0x40. Percentage not read (reverted on the frame alone).
// So (d) is closed for every spelling: no source form makes gcc anchor a giv at +2 here, and the walk form cannot
// keep dy/2 in the loop once it has the extra register. The park stands at 84.75%; what is left is (b) - gcc folds
// the `q = spread - (len2 >> 31)` correction into the preheader AND leaves a copy in the loop, two insns retail
// does not spend - and (c), the merged `norm.vx`/`norm.vz` copy pair.
// Round 703 re-measure of this body un-parked: 84.75% / 928 bytes / 232 insns against retail 940 / 235 - the note above is NOT stale, whole first output read, no compile errors. Two untried questions settled with cc1_probe.sh this round (no diffs spent, and neither is a source spelling):
// (b) CLOSED as a spelling question: `if (len2 < 0x10) len2 = 0; spread = len2 / 7;` in this unit cc1 still emits the `sra v1,s3,0x1f / subu` sign correction, so gcc 2.7.2 carries no sign range out of that clamp; the correction is absent in retail, which needs an explanation other than the clamp. The unsigned routes are not it either: `(unsigned)len2 / 7` and `len2 / 7u` both emit the unsigned magic 0x24924925 with `multu/srl`, where retail has the signed 0x92492493 with `mult/mfhi/addu/sra`.
// (a, divisor half) `rand() % (dy / 2)` inside a loop that also contains a call IS hoisted to the preheader by this cc1 (probe: `srl/addu/sra` before the loop, only the `rem` left inside), so retail recomputing the divisor in the loop is not what this expression produces here - the loop tail must come from a different third statement.
// PARK 85.84% (round 720 re-measure, 936 bytes / 234 insns against retail's 940 / 235; whole
// first output read, no compile errors). Three scored runs this round, one real gain:
//   (1) EMPTY do { } while (0); BETWEEN THE TWO norm COPIES ('norm.vx = vec.vx;' /
//       'norm.vz = vec.vz;') - 84.75 -> 85.84%, 928 -> 936 bytes / 232 -> 234 insns. The
//       barrier stops sched2 merging the two loads, so the copies emit retail's
//       'lw a2,0x10(sp) / nop / sw a2,0x20(sp)' shape and maspsx supplies ONE of the two
//       load-hazard nops retail has. barrier lever, measured worth +1.09.
//   (2) DEAD, measured: the clamp as a ternary ('len2 = (len2 < 0x10) ? 0 : len2;' after
//       the if) = 83.99% / 948 / 237 - it re-materialises the clamp instead of removing
//       the /7 sign correction.
//   (3) DEAD, measured: named locals for the two spawn sums ('t = pA->vx - 0x10;' ...
//       'q = pA->vz - 0x10;') = 84.88% / 932 / 233 - the -0x10 still folds after the
//       '% 32' chain.
// WHAT IS LEFT, exactly, read off the 234/235 and 936/940:
//   (a) ONE missing instruction: retail keeps TWO induction registers into the 0xC slot
//       table (s7 = base for the x store, s1 = base + 2 for y..vy, both +12 in the latch);
//       this body keeps one (s1 = base, x at 0, y at 2 ...). Rounds 662/691 closed every
//       source spelling of the +2 anchor (pointer walk, member struct at &pSlot->y, typed
//       view) - do not re-measure.
//   (b) the /7 sign correction is still ours: 'spread = len2 / 7;' emits
//       'sra v1,len2,31 / mult / mfhi / addu / sra 2 / subu' where retail's is the bare
//       4-insn chain (levers say the clamp carries no range in this cc1, and the unsigned
//       route gives the wrong magic 0x24924925 - round 703). Retail's absent correction
//       is still unexplained and is the only other size difference: -2 here against
//       (a)'s -1.
//   (c) retail's in-loop 'srl/addu/sra' divisor for 'rand() % (dy / 2)': this cc1 hoists
//       the /2 to the preheader (2 insns there, net 0 with (b)).
//   (d) the second hazard nop (z's 'lw a2,0x28(sp)') and retail's 'addiu a1,v0,-0x10' in
//       the bgez delay slot of each spawn sum: ours folds the -0x10 after the '% 32'
//       chain. Tried (3) above and a temp earlier in the round; not reachable by spelling.
// Not a preset question this round (2.6.0 / cdk / -G0 / -O3 all measured worse in rounds
// 551-703). Below the permuter's 99% gate.
// PARK 87.73% (round 729: 948 bytes / 237 insns against retail's 940 / 235; whole first output
// read, no compile errors) - up from this park's 85.84 (936 / 234).
// THE FIND, and it closes what the notes above call unreachable: retail's SECOND INDUCTION
// REGISTER (s1 = base+2, advanced in the latch next to s7 = base) is not a field-access spelling
// of one pointer (rounds 662/691) but TWO ADDRESS FAMILIES in the loop - x through the walking
// pointer `pSlot->x` and the y..vy group through the INDEX `pSlots[i]`. The preheader then mints
// the second giv ('move s3,s1' here against retail's 'addiu s1,s7,2'), and, because the extra live
// pointer raises pressure, the loop also keeps retail's in-loop 'srl/addu/sra' + 'div' for
// `rand() % (dy / 2)`, which the old body hoisted to the preheader. So round 720's open items (a)
// and (c) are both gone.
// WHAT IS LEFT: +2 insns / +8 bytes, exactly the DOUBLED /7 SIGN CORRECTION. Retail's preheader
// holds the UNCORRECTED quotient ('mult/mfhi/addu/sra 2') and applies 'sra len2,31 / subu' once in
// the loop (in the rand delay slot); `spread = len2 / 7` here is corrected in the preheader and the
// source-level `q = spread - (len2 >> 31)` adds a second pair in the loop. Everything else is
// register naming: both givs anchor at base+0 here where retail anchors the second at base+2 (so
// the y..vy offsets read +2), and the callee-saved set is rotated one slot.
// MEASURED THIS ROUND, dead: the division written inside the loop (`q = len2 / 7;`, no spread
// local) = 82.28% / 932 / 233, gcc hoists the whole expansion to the preheader and drops a saved
// register (frame 0x60); `q = spread;` with no correction = 86.47% / 932 / 233; the y-group through
// a typed view anchored at y (`BattleSpriteMotion` cast onto `&pSlots[i].y`, offsets 0..8) =
// 84.52% / 952 / 238, gcc anchors that giv at 0 too and the extra pointer costs 3 insns.
// NEXT: the +2 anchor. Both givs sit at 0 here, so the source's second family needs a +2 bias gcc
// can see - a member struct inside BattleSpriteSlot that starts at y, i.e. the y..vy group written
// `pSlots[i].motion.*`. Not tried: it splits a struct the matched functions of this file already
// use. The permuter is not allowed below 99%.
// ROUND 733 (this clone): un-parked and re-measured 87.73% / 948 bytes / 237 insns (retail 940 / 235),
// whole first output read, no compile errors - the park below is NOT stale. Two probe results and one
// scored run this round, all closing routes rather than opening them:
//   (1) PROBE, masked dividend: `(s32)(u16)n / 7` emits the UNSIGNED magic (0x24924925, multu) and
//       `(n & 0xFFFF) / 7` emits the signed 0x92492493 but WITH the `sra 31 / subu` correction right
//       next to the `sra 2`, so masking the dividend is neither an unsigned nor a correction-free route;
//       it extends the round-703 lever entry to the mask spellings, which had not been probed.
//   (2) PROBE, deferred correction: with `spread = n / 7;` and `q = spread - (n >> 31);` in the SAME
//       loop block, cc1 cse's the shared `sra n,31` and hoists the whole 7-insn cluster to the preheader
//       - it never leaves the `subu` behind, so retail's 4-in-preheader + 2-in-loop split of one /7 is
//       not produced by any spelling of one division (see (3)).
//   (3) SCORED, dead: that same shape in this function (`spread = len2 / 7;` moved into the loop's
//       `len2 != 0` arm, above `t = rand() % 0x1000;`) = 81.09% / 936 bytes / 234 insns, 6.6 points
//       worse than the park.
// ONE UNTRIED SPELLING LEFT FOR THE +2 GIV, and it is now a legality question rather than a mystery:
// BattleSpriteSlot is declared in THIS .c (line 144), not in include/, so splitting the y..vy group into
// a member struct at offset 2 (`s16 x; BattleSpriteMotion motion;`, motion = y,z,life,vx,vz,vy) keeps the
// offsets and is layout-legal - but every already-matched function in this file that names `.y/.z/.life`
// (BattleInitSpriteBuffers, func_8007D918) would have to be edited to `.motion.*`, which this lane may not
// touch. Whoever owns the file should measure that split as one unit-wide edit; it is the only source shape
// left that hands gcc a base+2 anchor for the second induction register.
// PARK 87.73% (round 750 re-measure of the un-parked body: 948 bytes / 237 insns against retail's 940 / 235, whole first output read, no compile errors) - the round-729 note is NOT stale. No new best this round, two closing measurements:
// (1) PROBE (cc1_probe.sh, two snippets, no diffs spent): gcc 2.7.2 here NEVER elides the signed-division sign correction, not even when the dividend is in the same block as the clamp that proves it non-negative ('n = BattleVectorLength2D(0); if (n < 0x10) n = 0; ... n / 7' -> 'mult / sra n,31 / mfhi / addu / sra 2 / subu' with no call in between), nor after a mask (round 733). So retail's preheader holds an UNCORRECTED signed /7 quotient ('mult / mfhi / addu / sra 2', no 'subu') that no spelling of 'len2 / 7' in this cc1 produces - the doubled correction is not removable by rewriting the division. Retail's split therefore means the preheader value and the loop's 'subu' are two source constructs this compiler does not make from one division; closed, do not re-measure.
// (2) The ONLY remaining size delta is that preheader pair; everything else in the diff is register naming (pA in s7 here vs s6 retail, and the whole callee-saved set rotated one slot because retail holds the second induction register separately) plus the sched2 interleave of the two 'norm.vx/norm.vz' mults. The +2 giv anchor (retail 'addiu s1,s7,2', this body 'move s3,s1' from base+0) still needs the y..vy member struct inside BattleSpriteSlot, which means editing the matched BattleInitSpriteBuffers/func_8007D918 field names - a unit-wide edit this lane may not make (round 733 e).
// PARK 87.73% (round 765 re-measure, whole first output read, no compile errors): 948 bytes / 237 insns against
// retail's 940 / 235 - the note above is NOT stale, no new best. THE +2 GIV IS NOT THE SIZE DELTA, so the
// member-struct split is not worth the matched-C edit it costs: retail's second induction register is not even
// missing from this body (its preheader 'move s3,s1' anchors at base+0, retail's 'addiu s1,s7,2' at base+2), and
// re-anchoring it renames registers only - the 2 missing insns are the preheader /7 sign-correction pair, which
// round 750's probe closed for every spelling of the division. So the split cannot reach 940 / 235, and the
// 99%-relocation rescue does not apply either (the residual is the byte count, not an operand).
// ROUND 776 (this clone): un-parked, whole first output read, no compile errors; re-measured 87.73% /
// 948 bytes / 237 insns against retail's 940 / 235 - the park is NOT stale. NEW READING OF THE RESIDUAL,
// not in the notes above: retail's 4-insn preheader cluster stores the UNCORRECTED signed /7 quotient
// ('mult 0x92492493 / mfhi / addu n / sra 2', no 'sra n,31 / subu'), and the loop's 'subu' is that SAME
// division's sign correction moved to the use. This body instead applies the correction TWICE: 'spread'
// is already corrected and 'q = spread - (len2 >> 31)' subtracts the sign a second time, which is only
// value-identical to retail because the 'len2 < 0x10' clamp makes len2 >= 0. So 87.73 is a spelling retail
// cannot have written, and the honest single-division body ('q = spread;') measures 86.47 / 932 / 233 (noted
// above) - 8 bytes SHORT of retail rather than 8 over, which agrees with round 750's probe: no one-division
// source shape in this cc1 puts the correction at the use (signed-division range info is not used - 'n & 0xFFFF'
// still gets the correction), so retail's split is code motion this compiler does not perform, and the
// remaining register rotation (pA s7 here vs s6 retail, callee-saved set shifted one slot) follows from it.
// MEASURED THIS ROUND, dead: 'u32 spread;' with the same body = 87.73% / 948 / 237, byte-identical output.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc5", func_8007DC74);
#else
void func_8007DC74(VECTOR *pA, VECTOR *pB) {
    VECTOR vec;
    VECTOR norm;
    BattleSpriteSlot *pSlots;
    BattleSpriteSlot *pSlot;
    u32 count;
    s32 spread;
    s32 dy;
    s32 len2;
    s32 steps;
    s32 t;
    s32 q;
    s32 i;

    if (pA->vy < 0x81 && pB->vy < 0x81) {
        return;
    }

    pSlots = (BattleSpriteSlot *)g_BattleSpriteSlots;
    vec.vz = pB->vx - pA->vx;
    vec.vx = pA->vz - pB->vz;
    vec.vy = pA->vy - pB->vy;

    steps = BattleVectorLength((s32 *)&vec) / 6;
    if (steps <= 0) {
        steps = 1;
    }
    vec.vy = 0x1000;

    len2 = BattleVectorLength2D((s32 *)&vec);
    if (len2 < 0x10) {
        len2 = 0;
    }
    if (vec.vz != 0 || vec.vx != 0) {
        VectorNormal(&vec, &vec);
        norm.vx = vec.vx;
        do {
        } while (0);
        norm.vz = vec.vz;
    }

    dy = __builtin_abs(pA->vy - pB->vy);
    count = dy / 3 + 1;
    if (count >= 0x79) {
        count = 0x78;
    }

    spread = len2 / 7;

    for (i = 0, pSlot = pSlots; i < 0x218; i++, pSlot++) {
        if (steps == 0) {
            break;
        }
        if (pSlots[i].life != 0) {
            continue;
        }
        if (len2 != 0) {
            t = rand() % 0x1000;
            q = spread - (len2 >> 31);
            if (rand() & 1) {
                pSlots[i].vx = (norm.vx * t >> 14) + q;
                pSlots[i].vz = (norm.vz * t >> 14) + q;
            } else {
                pSlots[i].vx = -((norm.vx * t) >> 14) - q;
                pSlots[i].vz = -((norm.vz * t) >> 14) - q;
            }
        } else {
            pSlots[i].vx = (rand() & 0xF) - 8;
            pSlots[i].vz = (rand() & 0xF) - 8;
        }
        if (dy >= 9) {
            pSlots[i].vy = -(rand() % (dy / 2)) + 1;
            pSlots[i].life = count;
        } else {
            pSlots[i].vy = -4;
            pSlots[i].life = 0x14;
        }
        pSlot->x = pA->vx - 0x10 + (rand() % 32) + pSlots[i].vx * 2;
        pSlots[i].y = -0x10;
        pSlot->z = pA->vz - 0x10 + (rand() % 32) + pSlots[i].vz * 2;
        steps--;
    }
}
#endif


