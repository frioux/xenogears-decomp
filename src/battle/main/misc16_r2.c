#include "common.h"
#include "main/game.h"
#include "battle/battle_work.h"
#include "psyq/libgpu.h"

// Owned by include/system/menu.h, which this unit does not include.
#define MENU_ITEM_DESC_IMAGE_BUFFER_SIZE 0x618

// The text buffers BattleAllocTextBuffer hands out for one name string: the shared
// menu cell's (the same size is passed as the render length), and a command row's.
#define BATTLE_MENU_NAME_BUFFER_SIZE 57
#define BATTLE_COMMAND_ROW_NAME_BUFFER_SIZE 27

// The width of one digit glyph: its atlas x is the digit times it, and it is drawn this
// wide. battle/main/misc17 names the same glyph for the status digits.
#define BATTLE_STATUS_DIGIT_WIDTH 8

// Cells of the battle command grid, and the rows of item names the menu draws.
#define BATTLE_COMMAND_CELL_COUNT 48
#define BATTLE_COMMAND_ROW_COUNT 32
// The grid holds the two rows of a cell BATTLE_COMMAND_CELL_ROW_STEP cells apart.
#define BATTLE_COMMAND_CELL_ROW_STEP 16

#define BATTLE_CURSOR_STEP_FRAMES 3
#define BATTLE_CURSOR_FRAME_MAX 4
extern u8 g_BattleCommandGridIds[];
extern u8 g_BattleCommandCellUses[];
extern u8 D_800D2CC0[]; // the second 16-entry half of g_BattleCommandCellUses
extern u_long *g_BattleDigitImageBuffers[];
extern u_long *g_BattleDigitImageBuffersAlt[] __asm__("g_BattleDigitImageBuffers");
extern u_long *g_BattleTextWorkspace;
extern void BattleAllocPacketPrimitives(void);
extern void BattleLoadActionRowGraphics(void);
extern void *GetItemName(s32);
extern u8 *D_800D329C;
extern BattleGraphicsWork *g_BattleGraphicsWork;
extern s32 g_BattlePrimStartIndex[];
extern BattleWork *g_BattleDisplayState;
extern u8 *g_BattleSlotGraphics[];
extern u8 *g_BattleSlotRects[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
extern u8 D_800CCD38[];
extern u8 D_800CCD3A[];

// One 0x170-byte battle slot row (D_800CCD1C): the two command-count words the menu
// draws as digit pairs. battle/main/misc15 declares the same 0x170-byte row.
typedef struct {
    /* 0x000 */ u8 unk0[0x1C];
    /* 0x01C */ u16 unk1C;
    /* 0x01E */ u16 unk1E;
    /* 0x020 */ u8 unk20[0x150];
} BattleSlotCommandRow; // Size: 0x170
extern BattleSlotCommandRow D_800CCD1C[];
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
extern s32 BattleDrawSpritePackage(s32, s32, s16, s16);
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
extern void BattleDrawCommandCellIcons(u8, u8);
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

typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 targetW; // size the expand animation grows w to
    /* 0x6 */ u16 targetH; // size the expand animation grows h to
    /* 0x8 */ u16 w;
    /* 0xA */ u16 h;
    /* 0xC */ u8 slot;
    /* 0xD */ u8 padD;
} BattleSlotRect; // Size: 0xE

// The menu drawer's state bytes at the tail of the packet prim pool
// (BattleGraphicsWork.pPacketPrims: 0x668 bytes of POLY_FT4 pairs, then these).
// battle_work.h keeps the pool a u8* because other units append prims to it at
// byte offsets, so the view is cast on at each fetch.
typedef struct {
    /* 0x000 */ u8 unk0[0x66A];
    /* 0x66A */ u8 primStart; // prim index the menu cell prims were built at
    /* 0x66B */ u8 primsPending; // set once the cell prims are in the pool
    /* 0x66C */ u8 numberPrimStart; // prim index the number prims were built at
    /* 0x66D */ u8 labelDrawn; // set by the cell that drew its label string
    /* 0x66E */ u8 digitCount; // digit prims written into that bank
    /* 0x66F */ u8 numberPrimsPending; // set once the number prims are in the pool
} BattleMenuPrims; // Size: 0x670

// One row of the command table g_BattleCommandEntries; the flags word picks the icon
// the cell draws (battle/main/misc15 declares the same 0x10-byte row).
typedef struct {
    /* 0x0 */ u16 flags;
    /* 0x2 */ u8 pad2[0xE];
} BattleCommandEntry; // Size: 0x10
extern BattleCommandEntry g_BattleCommandEntries[];
// Per-row icon sprite coordinates and palette picker, indexed by the row times four.
extern u8 D_800D2F69[];
extern u8 D_800D2F6A[];
extern u8 D_800D2F6B[];
extern u8 g_BattleActionRowIconSprites[];



/* Retail reloads each clamp field inside the arm (the compare operands are dead across
   the branch); 2.6.0 does too, 2.7.2 CSEs them and cannot cross-jump the two stores.
   Load-bearing: the >= polarity, and the base-first spelling `*(pFlags + i + 0xB8)`
   (an array subscript emits the addu index-first, -0.25%). */
void BattleExpandSlotRects(void) {
    BattleSlotRect *p;
    u8 *pFlags;
    u8 count;
    u16 x;
    u16 y;
    s32 i;

    for (i = 0; i < 7; i++) {
        pFlags = (u8 *)g_BattleDisplayState;
        p = (BattleSlotRect *)g_BattleSlotRects[i];
        if (*(pFlags + i + 0xB8) == 0) {
            continue;
        }
        if (*(pFlags + i + 0xBF) != 0) {
            continue;
        }
        count = 0;
        if (p->w + 0x20 >= p->targetW) {
            p->w = p->targetW;
            count++;
        } else {
            p->w += 0x20;
        }
        if (p->h + 0x20 >= p->targetH) {
            p->h = p->targetH;
            count++;
        } else {
            p->h += 0x20;
        }
        if (count == 2) {
            *((u8 *)g_BattleDisplayState + i + 0xBF) = 1;
        }
        x = p->x + (p->targetW >> 1) - (p->w >> 1);
        y = p->y + (p->targetH >> 1) - (p->h >> 1);
        func_8008F6E4(p->slot, x, y, p->w, p->h);
    }
}

// PARKED 90.96% (452 bytes, retail's size; 113 insns vs 114), gcc 2.6.3. Residual is the entry block
// only: retail loads g_BattleDisplayState before the frame is set up, stores the zero count, then
// reads arg4 and fills the parameter moves; ours reads arg4 first and fills the beqz delay slot.
// Ruled out: loop initialiser spellings, '+=' forms.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc16_r2", func_8008FC1C);
#else
void func_8008FC1C(s32 arg0, s32 arg1, s32 arg2, s32 arg3, u8 arg4) {
    s32 i;
    s32 offset;
    s32 size;

    g_BattleDisplayState->menuColumnPackageCount = 0;
    for (i = 0; i < arg4; i++) {
        size = BattleDrawSpritePackage(0x65, (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * 0x50 + 0x1E68), arg0, arg3 + i * 8);
        g_BattleDisplayState->menuColumnPackageCount = size + g_BattleDisplayState->menuColumnPackageCount;
    }
    size = BattleDrawSpritePackage(0x64, (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * 0x50 + 0x1E68), arg0, arg1);
    g_BattleDisplayState->menuColumnPackageCount = size + g_BattleDisplayState->menuColumnPackageCount;
    size = func_800263E4(g_BattleSpriteArchive, 0x64,
        (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * 0x50 + 0x1E68),
        g_BattlePrimStartIndex[0], (s16)arg0, (s16)arg2, 0x1000, 0, 1);
    g_BattleDisplayState->menuColumnPackageCount = size + g_BattleDisplayState->menuColumnPackageCount;
    g_BattleDisplayState->menuColumnPrimStart = ((u8 *)g_BattlePrimStartIndex)[0];
    g_BattleDisplayState->menuColumnPending = 1;
}
#endif















void BattleInitMenuColumnPrims(void) {
    func_8008FC1C(0x20, 0x5C, 0xCC, 0x60, 0xE);
}

// The two load-bearing spellings, both measured: the digit table is named through two
// gcc objects (an `__asm__`-labelled alias) so loop.c has no loop-invariant table base to
// hoist, and the row store uses an embedded assignment so `bufs + i` forms base-first.
// unusedFrame[8] is the 8 bytes of local retail's frame has at 0xC8 (never read or written).
void BattleBuildCommandGridText(s32 arg0, s32 arg1, u8 arg2) {
    void *bufs[BATTLE_COMMAND_ROW_COUNT];
    RECT nameRect;
    RECT tensRect;
    RECT onesRect;
    RECT tens2Rect;
    RECT ones2Rect;
    RECT blankRect;
    u8 unusedFrame[8];
    u8 cellUses[BATTLE_COMMAND_CELL_COUNT];
    u8 cellIds[BATTLE_COMMAND_CELL_COUNT];
    void *pBuf;
    void **pSlot;
    u8 tens;
    s32 i;

    if (arg2 != 0) {
        BattleAllocPacketPrimitives();
        BattleLoadActionRowGraphics();
        func_8008FC1C(0x20, 0x5C, 0xCC, 0x60, 0xE);
    }
    pBuf = BattleAllocTextBuffer(BATTLE_MENU_NAME_BUFFER_SIZE);
    g_BattleTextWorkspace = pBuf;
    bzero(pBuf, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    blankRect.x = BATTLE_TEXT_TEX_PAGE_X;
    blankRect.y = 0;
    blankRect.w = 0x3C;
    blankRect.h = BATTLE_TEXT_ROW_HEIGHT;
    BattleLoadImageAndSync(&blankRect, g_BattleTextWorkspace);
    for (i = 0; i < BATTLE_COMMAND_CELL_COUNT; i++) {
        cellIds[i] = g_BattleCommandGridIds[i];
        cellUses[i] = g_BattleCommandCellUses[i];
    }
    for (i = 0; i < BATTLE_COMMAND_ROW_COUNT; i++) {
        pBuf = BattleAllocTextBuffer(BATTLE_COMMAND_ROW_NAME_BUFFER_SIZE);
        // The embedded assignment is what makes cc1 form `bufs + i` base-first
        // (`addu s0,v0,v1`) after the call instead of index-first before it.
        *(pSlot = bufs + i) = pBuf;
        bzero(pBuf, BATTLE_TEXT_BUFFER_BYTES);
        nameRect.x = 0x380 + (i % 2) * 0x1E;
        nameRect.y = 0x100 + (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        nameRect.w = 0x1E;
        nameRect.h = BATTLE_TEXT_ROW_HEIGHT;
        tensRect.x = BATTLE_TEXT_TEX_PAGE_X + (i % 2) * 0x10;
        tensRect.y = 0x100 + (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        tensRect.w = 6;
        tensRect.h = BATTLE_TEXT_ROW_HEIGHT;
        onesRect.x = 0x3C2 + (i % 2) * 0x10;
        onesRect.y = 0x100 + (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        onesRect.w = 6;
        onesRect.h = BATTLE_TEXT_ROW_HEIGHT;
        tens2Rect.x = 0x3C4 + (i % 2) * 0x10;
        tens2Rect.y = 0x100 + (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        tens2Rect.w = 6;
        tens2Rect.h = BATTLE_TEXT_ROW_HEIGHT;
        ones2Rect.x = 0x3C6 + (i % 2) * 0x10;
        ones2Rect.y = 0x100 + (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        ones2Rect.w = 6;
        ones2Rect.h = BATTLE_TEXT_ROW_HEIGHT;
        if (cellIds[i] != 0) {
            SystemRenderStringEntry(GetItemName(cellIds[i]), bufs[i], BATTLE_COMMAND_ROW_NAME_BUFFER_SIZE, 0);
        }
        if (cellIds[i + BATTLE_COMMAND_CELL_ROW_STEP] != 0) {
            SystemRenderStringEntry(GetItemName(cellIds[i + BATTLE_COMMAND_CELL_ROW_STEP]), bufs[i], BATTLE_COMMAND_ROW_NAME_BUFFER_SIZE, 1);
        }
        BattleLoadImageAndSync(&nameRect, bufs[i]);
        tens = cellUses[i] / 10;
        if (tens != 0) {
            BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffersAlt[tens]);
        } else {
            BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
        }
        if (cellIds[i] != 0) {
            BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[cellUses[i] % 10]);
        } else {
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
        if (D_800D2CC0[i] / 10 != 0) {
            BattleLoadImageAndSync(&tens2Rect, g_BattleDigitImageBuffersAlt[cellUses[i + BATTLE_COMMAND_CELL_ROW_STEP] / 10]);
        } else {
            BattleLoadImageAndSync(&tens2Rect, g_BattleTextWorkspace);
        }
        if (cellIds[i + BATTLE_COMMAND_CELL_ROW_STEP] != 0) {
            BattleLoadImageAndSync(&ones2Rect, g_BattleDigitImageBuffers[cellUses[i + BATTLE_COMMAND_CELL_ROW_STEP] % 10]);
        } else {
            BattleLoadImageAndSync(&ones2Rect, g_BattleTextWorkspace);
        }
    }
    for (i = 0; i < BATTLE_COMMAND_ROW_COUNT; i++) {
        HeapFree(bufs[i]);
    }
    HeapFree(g_BattleTextWorkspace);
    BattleUpdateFrame();
    // The prim pool's column-bank flag byte; battle/main/misc17 writes this same
    // 0x668/0x669 pair with the raw index, so the pool stays a u8* here.
    g_BattleGraphicsWork->pPacketPrims[0x669] = 1;
    g_BattleDisplayState->primState = 2;
}



void BattleDrawColumnSpriteCells(s32 arg0) {
    s32 i;
    s32 offset;
    s32 ofs;
    s32 size;
    s32 sum;

    g_BattleDisplayState->spriteColumnPackageCount = 0;
    i = 0;
    offset = 0x68;
next:
    sum = arg0 - 4;
    ofs = g_BattleDisplayState->spriteColumnPackageCount * 0x50;
    ofs += 0xBA8;
    size = BattleDrawSpritePackage(0x66, ofs + (s32)g_BattleGraphicsWork, 0x20, offset + sum);
    g_BattleDisplayState->spriteColumnPackageCount = size + g_BattleDisplayState->spriteColumnPackageCount;
    offset += 8;
    i++;
    if (i < 9) {
        goto next;
    }
    g_BattleDisplayState->spriteColumnPrimStart = *(u8 *)&g_BattlePrimStartIndex;
    g_BattleDisplayState->spriteColumnPending = 1;
}// PARKED 98.70% (400 bytes / 100 insns, retail's size), gcc 2.6.3. Register names only, in the
// palette-store block: retail loads g_BattlePrimStartIndex[0] into v0 and its *5 into v1 then reuses
// v0 for pPacketPrims; ours mirrors them (equal-priority local-alloc tie). Measured dead:
// index/pointer spellings of the clut store, pal or offset locals, statement/declaration order, -O3,
// -G0, 2.7.2, permuter.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc16_r2", func_80090310);
#else
void func_80090310(u8 arg0, u8 arg1) {
    s32 index;
    s32 vofs;
    s32 u;
    s32 v;

    index = arg1 * 2 + arg0;
    vofs = 0;
    if (index >= 0x11) {
        index -= 0x10;
        vofs = 0x10;
        ((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0] + 8].clut = g_SystemPalette2;
    } else {
        ((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0] + 8].clut = g_SystemPalette1;
    }
    v = index / 2 * 13;
    u = index % 2 * 0x78;
    BattleSetPolyFT4RectH13((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims + (g_BattlePrimStartIndex[0] + 8), 0x18, 0x33, u & 0xF8, v & 0xFF, 0x60);
    BattleSetPolyFT4RectH13((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims + (g_BattlePrimStartIndex[0] + 10), 0x84, 0x33, (index % 2 << 6 | vofs) & 0xD0, v & 0xFF, 0x10);
}
#endif









void BattleDrawCommandCellIcons(u8 arg0, u8 arg1) {
    u8 *pRec;
    u16 flags;
    u16 pal;
    s32 row;
    u8 col;

    flags = g_BattleCommandEntries[g_BattleCommandGridIds[arg1 * 2 + arg0]].flags;
    if (flags & 0x4000) {
        row = 9;
    } else if (flags & 0x1000) {
        row = 7;
    } else {
        row = 8;
    }
    switch (flags & 0xF) {
    case 0:
        col = 0xC;
        break;
    case 1:
        col = 0xD;
        break;
    case 2:
        col = 0x15;
        break;
    }
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                        (g_BattlePrimStartIndex[0] * 0x28 + 0x320)),
                            0xA8, 0x33, D_800D2F6A[row * 4], D_800D2F6B[row * 4],
                            g_BattleActionRowIconSprites[row * 4]);
    pRec = g_BattleGraphicsWork->pPacketPrims - (-(g_BattlePrimStartIndex[0] * 0x28));
    if (D_800D2F69[row * 4] != 0) {
        pal = g_SystemPalette2;
    } else {
        pal = g_SystemPalette1;
    }
    *(u16 *)(pRec + 0x32E) = pal;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                        (g_BattlePrimStartIndex[0] * 0x28 + 0x370)),
                            0xD0, 0x33, D_800D2F6A[col * 4], D_800D2F6B[col * 4],
                            g_BattleActionRowIconSprites[col * 4]);
    pRec = g_BattleGraphicsWork->pPacketPrims - (-(g_BattlePrimStartIndex[0] * 0x28));
    if (D_800D2F69[col * 4] != 0) {
        pal = g_SystemPalette2;
    } else {
        pal = g_SystemPalette1;
    }
    *(u16 *)(pRec + 0x37E) = pal;
}


void BattleDrawMenuEntryString(u8 arg0, u8 arg1) {
    RECT rect;
    u8 *pBuf;
    u8 *pBase;
    s32 index;
    s32 len;
    s32 ofs;
    s32 palIndex;

    index = g_BattleCommandGridIds[arg1 * 2 + arg0];
    pBuf = (u8 *)BattleAllocTextBuffer(BATTLE_MENU_NAME_BUFFER_SIZE);
    bzero(pBuf, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    len = SystemRenderStringEntry(GetStringEntry(D_800D329C, index), pBuf, BATTLE_MENU_NAME_BUFFER_SIZE, 0);
    rect.x = BATTLE_TEXT_TEX_PAGE_X;
    rect.y = 0;
    rect.w = 0x3C;
    rect.h = BATTLE_TEXT_ROW_HEIGHT;
    BattleLoadImageAndSync(&rect, pBuf);
    pBase = g_BattleGraphicsWork->pPacketPrims;
    palIndex = g_BattlePrimStartIndex[0];
    ofs = palIndex * 0x28 + 0x280;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(ofs + (s32)pBase), 0x30, 0x42, 0, 0, len & 0xFF);
    HeapFree(pBuf);
}


void BattleDrawMenuCell(u8 arg0, u8 arg1, u8 arg2) {
    u8 flag;

    if (arg2 == 0) {
        flag = g_BattleCommandGridIds[arg1 * 2 + arg0];
    } else {
        flag = g_BattleCommandGridAltIds[arg1 * 2 + arg0];
    }
    ((BattleMenuPrims *)g_BattleGraphicsWork->pPacketPrims)->labelDrawn = 0;
    func_80090310(arg0, arg1);
    if (flag != 0 && arg2 == 0) {
        BattleDrawMenuEntryString(arg0, arg1);
        BattleDrawCommandCellIcons(arg0, arg1);
        ((BattleMenuPrims *)g_BattleGraphicsWork->pPacketPrims)->labelDrawn = 1;
    }
    ((BattleMenuPrims *)g_BattleGraphicsWork->pPacketPrims)->primStart = ((u8 *)g_BattlePrimStartIndex)[0];
    ((BattleMenuPrims *)g_BattleGraphicsWork->pPacketPrims)->primsPending = 1;
}
// PARKED 95.01% (596 bytes / 149 insns, retail's size), gcc 2.6.3. Writing the palette straight into
// each clut (no local) took it from 90.85. Residual: retail keeps &g_BattlePrimStartIndex in a2
// across the palette block, ours reloads it by symbol (same size). Ruled out: an s32 * local (in the
// arms or before the if: 2 insns short), pointer-sum spellings of the prim.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc16_r2", func_8009093C);
#else
void func_8009093C(s32 arg0) {
    s32 index;
    s32 vofs;

    index = arg0;
    vofs = 0;
    if (index >= 0x68) {
        index -= 0x68;
        vofs = 0x10;
                ((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0]].clut = g_SystemPalette2;
        ((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0] + 2].clut = g_SystemPalette2;
    } else {
                ((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
        ((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0] + 2].clut = g_SystemPalette1;
    }
    BattleSetPolyFT4Rect(&((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0]], 0x30, 0x60, 0, index, 0x60, 0x68);
    BattleSetPolyFT4Rect(&((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0] + 2], 0xB4, 0x60, 0x78, index, 0x60, 0x68);
    BattleSetPolyFT4Rect(&((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0] + 4], 0x98, 0x60, vofs, index, 0x10, 0x68);
    BattleSetPolyFT4Rect(&((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0] + 6], 0x11C, 0x60, vofs | 0x40, index, 0x10, 0x68);
    g_BattleGraphicsWork->pPacketPrims[0x668] = g_BattlePrimStartIndex[0];
}
#endif



















void BattleStepAnimatedCursorPrim(s32 arg0, s32 arg1, s32 *pIndex, u8 *pCount) {
    if (++*pCount >= BATTLE_CURSOR_STEP_FRAMES) {
        if (--*pIndex < 0) {
            *pIndex = BATTLE_CURSOR_FRAME_MAX;
        }
        *pCount = 0;
    }
    // The typed field (cursorPackageCount) makes cc1 hoist the prim-index load
    // above this store, which costs retail's load-delay nop (180 bytes -> 172).
    *(s32 *)((u8 *)g_BattleDisplayState + 0x100) =
        BattleDrawSpritePackage(*pIndex + 0xE0, (u8 *)g_BattleGraphicsWork + 0x27C8, arg0, arg1);
    g_BattleDisplayState->cursorPrimStart = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->cursorPending = 1;
}
// The two ones-digit blocks keep the digit in the argument expression instead of a `d`
// local: storing it in the reused u16 local makes local-alloc put the remainder's `subu`
// in the subtrahend's register (`subu v0,a3,v0`) where retail keeps it in place
// (`subu a3,a3,v0`). The `(u16)` casts are retail's `andi 0xffff`.
void BattleDrawSlotNumberDigits(u8 arg0) {
    u16 u;
    u16 d;

    d = D_800CCD1C[arg0].unk1C / 10;
    if (d != 0) {
        BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                            (g_BattlePrimStartIndex[0] * 0x28 + 0x460)),
                                0x104, 0xC6, (d * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
    }
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                        (g_BattlePrimStartIndex[0] * 0x28 + 0x4B0)),
                            0x10C, 0xC6, (u16)((D_800CCD1C[arg0].unk1C % 10) * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
    d = D_800CCD1C[arg0].unk1E / 10;
    if (d != 0) {
        u = (u16)(d * BATTLE_STATUS_DIGIT_WIDTH + 0x78);
        BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                            (g_BattlePrimStartIndex[0] * 0x28 + 0x500)),
                                0x11C, 0xC6, u & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
    }
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                        (g_BattlePrimStartIndex[0] * 0x28 + 0x550)),
                            0x124, 0xC6, (u16)((D_800CCD1C[arg0].unk1E % 10) * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
}




void BattleDrawCommandCellFrames(u8 arg0) {
    u8 *pRec;
    u16 pal;

    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                        (g_BattlePrimStartIndex[0] * 0x28 + 0x3C0)),
                            0xA8, 0xA6, D_800D2F82, D_800D2F83, D_800D2F80);
    pRec = g_BattleGraphicsWork->pPacketPrims - (-(g_BattlePrimStartIndex[0] * 0x28));
    if (D_800D2F81 != 0) {
        pal = g_SystemPalette2;
    } else {
        pal = g_SystemPalette1;
    }
    *(u16 *)(pRec + 0x3CE) = pal;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                        (g_BattlePrimStartIndex[0] * 0x28 + 0x410)),
                            0xEC, 0xC6, D_800D2F7E, D_800D2F7F, g_BattleCommandCellPanelSprites);
    pRec = g_BattleGraphicsWork->pPacketPrims - (-(g_BattlePrimStartIndex[0] * 0x28));
    if (D_800D2F7D != 0) {
        pal = g_SystemPalette2;
    } else {
        pal = g_SystemPalette1;
    }
    *(u16 *)(pRec + 0x41E) = pal;
    BattleDrawSlotNumberDigits(arg0);
    BattleDrawSpritePackage(0x71, (s32)(g_BattleGraphicsWork->pPacketPrims + 0x5A0), 0x118, 0xD1);
    ((BattleMenuPrims *)g_BattleGraphicsWork->pPacketPrims)->numberPrimStart = ((u8 *)g_BattlePrimStartIndex)[0];
}
