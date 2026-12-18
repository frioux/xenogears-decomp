#include "common.h"

#include "psyq/libapi.h"
#include "system/menu.h"
#include "system/graphics.h"
#include "psyq/libcd.h"

#define MENU_STAT_BAR_WIDTH_MAX 6400 // width a stat value is scaled into, see the stat bar quads
#define MENU_STAT_LABEL_ROW_COUNT 7 // stat rows in one stat group, and the ids each group of labels owns
#define MENU_STAT_LABEL_SHADE 0x40 // grey the labels of every other stat row are shaded with
#define MENU_STAT_LABEL_PRIM_STRIDE (sizeof(POLY_FT4) * 2) // one prim per render context, so a row of them is two prims apart
#define MENU_STAT_BAR_QUAD_HEIGHT 6 // height of one stat bar quad
// Digits MenuParseNumberToDigits leaves in the tail of g_Menu->digits that the
// stat bar value and the delta beside it are drawn from.
#define MENU_STAT_VALUE_DIGIT_COUNT 4
#define MENU_STAT_DELTA_DIGIT_COUNT 3
#define MENU_STAT_VALUE_DIGIT_START (MENU_MAX_DIGITS - MENU_STAT_VALUE_DIGIT_COUNT)
#define MENU_STAT_DELTA_DIGIT_START (MENU_MAX_DIGITS - MENU_STAT_DELTA_DIGIT_COUNT)
// Strings of the sound mode submenu, which MenuRunSoundModeMenu loads into g_Menu->unk1BE0.
#define MENU_SOUND_MODE_STRING_COUNT 4

extern u8 g_MenuOverlayIndex; // Index of the menu overlay the menu was entered with
extern u16 D_801EA53C[]; // String IDs of the menu strings
extern u16 D_801EA542[]; // String IDs of the menu strings
extern u16 g_MenuItemRowStringIds[]; // String IDs of the menu strings
extern s32 g_MenuCardSlotTotals;
extern s32 D_801EA904;
extern s32 g_MenuStatBarValue;
extern s32 g_MenuStatBarSavedValue;
extern s32 g_MenuStatBarDelta;
extern s32 g_MenuStatBarValueWidth;
extern s32 g_MenuStatBarDeltaWidth;
extern u8 g_MenuStatBarDeltaColorMode;
extern u8 g_MenuStatBarDeltaSignTexId;
extern u16 D_801E9D78; // X offset of the stat bar value quads
extern u16 D_801E9D7C; // Y offset of the stat bar value quad rows
extern s32 D_801E9D80; // X offset of the stat bar value digits
extern s32 D_801E9D84; // Y offset of the stat bar value digits
extern CdlCB g_MenuSavedCdSyncCallback;
extern CdlCB g_MenuSavedCdReadyCallback;
extern CdlCB g_MenuSavedCdReadCallback;
extern u8 g_MenuSoundModeStringIds[];
extern u8 g_MenuGlyphSjisTable[]; // Glyph id of each character's name strip
extern u16 D_801E9D88[][2]; // Y offset of each equipment row of the equipment panel
extern s32 g_MenuNameTextureX[];
extern s32 D_801EA584[]; // name-strip texture X of the equipment rows
extern u8 g_MenuSubMenuRowXOffsets[];
extern s32 g_MenuShoulderButtonIconTexIds[]; // String IDs of the menu scroll bar textures
extern s32 g_MenuStatRowLabelOffsetX[]; // X offset of each stat row of the stat table
extern s32 g_MenuStatRowLabelOffsetY[]; // Y offset of each stat row of the stat table
extern s32 g_MenuStatRowLabelTexIds[]; // Texture id of each stat row's label, 7 rows per stat group
extern u8* GetWeaponName(s32 itemId);
extern u8* GetGearWeaponName(s32 itemId);
extern u8* GetAccessoryName(s32 itemId);
extern u8* GetGearAccessoryName(s32 itemId);
extern s32 SystemRenderStringEntry(u8* pSrc, void* pDst, s32 length, s32 mode);

#define MENU_CHARACTER_SLOT_COUNT 3 // party slots the character cursor wraps over
#define MENU_STAT_VALUE_COUNT 9 // stat values MenuCopyEquipmentToPanel copies out of the dressing room
#define MENU_EQUIPMENT_ROW_COUNT 5 // rows of the character panel; the two gear panels draw 4

// The buffer g_Menu->pEquipmentPanel points at (HeapAlloc(0x2AC) in MenuLoadEquipmentPanel):
// one MenuString per equipment row, then the ids those rows draw the name of.
typedef struct {
    /* 0x000 */ MenuString strings[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x280 */ u16 statValues[MENU_STAT_VALUE_COUNT];
    /* 0x292 */ u8 unk292[0x2];
    /* 0x294 */ u8 builtRows[MENU_EQUIPMENT_ROW_COUNT]; // one flag per row MenuBuildEquipmentRows drew
    /* 0x299 */ u8 renderContext; // renderContext the string prims were built for
    /* 0x29A */ u8 unk29A[0x2];
    /* 0x29C */ u8 weaponIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2A1 */ u8 extraWeaponIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2A6 */ u8 accessoryIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2AB */ u8 unk2AB;
} MenuEquipmentPanel; // Size: 0x2AC

void MenuSetupPointerCursors(s32 arg0);
void MenuFreeScrollHandle(void);
void MenuFreeWindow(s32 arg0);
void MenuLoadResourceSet(s32 arg0);
void MenuSetStatRowLabelQuads(s32 arg0, s32 arg1, u_char arg2);
void func_801D8644(u_char arg0, s32 arg1, s32 arg2, u_char arg3, u_char arg4);
void MenuLoadStringsFromIds(s32 count, void* pStrings, void* pStringIds, void* pFlags);
void MenuSetRowQuadVertices(s32 arg0, void* pArg1, void* pArg2, void* pArg3, void* pArg4, u8 arg5, u8 arg6, u8 arg7);
void func_801E86C8(s32 arg0);
void MenuSetSubMenuChoicePrims(s32 arg0);
void MenuClearBytes(s32 arg0, void* pArg1);
s32 SoundGetVolumeMode(void);
void SoundSetVolumeMode(s32 arg0);
void MenuClearGlyphTexture(void);
void MenuFreeCellPrimBlocks(void);
void MenuFreePrimBuffer(void);
void Vsync(s32 mode);
void MenuCloseCardEvents(void);
void MenuRenderFrame(void);
u_char func_801C93A8(void);
void MenuCreateWindow2Strings(s32 arg0);
void MenuFreeWindow2Strings(void);
void MenuSetPrimShadingMode(POLY_FT4* pPoly, u_char mode);
void func_801E8F60(s32 mode, u_char index);
s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);
void MenuSetPolySemiTransGrey(P_TAG* pTag);
void ResourceHelperGetTexCoords(MenuResourceDirectory* pDir, u32 index, s32* pDirentCount, s32* pTexPageId, s32* pClutX, s32* pClutY, s32* pTexPageX, s32* pTexPageY);

/* The two address shapes the gear window block needs, both measured:
   the `tpage |= 0x20` read-modify-write only takes retail's base-first `addu`
   with the double-negated offset (lever c-a-double-negated-offset-flips), and the
   loop's four vertex reads only with a base pointer kept apart from the scaled
   offset (lever b-pointer-local-holding-base). Spelling the block as a typed
   POLY_FT4 struct measures 64.37% (592 bytes) - the pointer becomes a hoisted
   loop-invariant - so the byte offsets stay casts here. */
void MenuSetGearWindowQuads(s32 arg0, u_char arg1, u_char arg2) {
    u_char selected = (arg2 == 0);
    u8* pEntry;
    u8* pBase;
    s32 off;
    s32 i;

    ((u8*)g_Menu->pGearWindowPrims)[0x2AED] = 0;
    if (arg1 != 0) {
        for (i = 0; i < 2; i++) {
            func_8002675C(g_Menu->resources, g_MenuShoulderButtonIconTexIds[i],
                          (POLY_FT4*)((u8*)g_Menu->pGearWindowPrims + 0x1E00 + i * 0x50),
                          g_Menu->renderContext, 0x78 + i * 0x20, 0x5A, 0x1000);
            off = (g_Menu->renderContext + i * MENU_RENDER_CONTEXT_COUNT) * 0x28;
            pBase = (u8*)g_Menu->pGearWindowPrims;
            pEntry = pBase + off;
            MenuSetQuadVertices((SVECTOR*)((u8*)g_Menu->pGearWindowPrims + 0x2AA0 + i * 0x20),
                          *(u16*)(pEntry + 0x1E08), *(u16*)(pEntry + 0x1E0A),
                          *(u16*)(pEntry + 0x1E10) - *(u16*)(pEntry + 0x1E08),
                          *(u16*)(pEntry + 0x1E22) - *(u16*)(pEntry + 0x1E0A));
        }
        MenuSetPolySemiTransGrey((P_TAG*)((u8*)g_Menu->pGearWindowPrims + 0x1E00 + (g_Menu->renderContext + selected * MENU_RENDER_CONTEXT_COUNT) * 0x28));
        *(u16*)((u8*)g_Menu->pGearWindowPrims - -((g_Menu->renderContext + selected * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4)) + 0x1E16) |= 0x20;
        *(u8*)((u8*)g_Menu->pGearWindowPrims + (g_Menu->renderContext + selected * MENU_RENDER_CONTEXT_COUNT) * 0x28 + 0x1E04) = 0x20;
        *(u8*)((u8*)g_Menu->pGearWindowPrims + (g_Menu->renderContext + selected * MENU_RENDER_CONTEXT_COUNT) * 0x28 + 0x1E05) = 0x20;
        *(u8*)((u8*)g_Menu->pGearWindowPrims + (g_Menu->renderContext + selected * MENU_RENDER_CONTEXT_COUNT) * 0x28 + 0x1E06) = 0x20;
        ((u8*)g_Menu->pGearWindowPrims)[0x2AEE] = *(u8*)&g_Menu->renderContext;
        ((u8*)g_Menu->pGearWindowPrims)[0x2AED] = 2;
    }
}

void MenuSetStatRowLabelQuads(s32 x, s32 y, u_char statGroup) {
    s32 texCoords[6]; // Filled and ignored
    s32 primOffset;
    s32 start;
    s32 i;
    s32 j;

    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_STRING_DEFENSE, &texCoords[0], &texCoords[1], &texCoords[2], &texCoords[3], &texCoords[4], &texCoords[5]);
    ((u8*)g_Menu->unk35C)[0x32F3] = 0;
    for (i = 0; i < MENU_STAT_LABEL_ROW_COUNT - statGroup; i++) {
        start = ((u8*)g_Menu->unk35C)[0x32F3];
        ((u8*)g_Menu->unk35C)[0x32F3] += func_8002675C(g_Menu->resources, g_MenuStatRowLabelTexIds[statGroup * MENU_STAT_LABEL_ROW_COUNT + i], (POLY_FT4*)((u8*)g_Menu->unk35C + start * MENU_STAT_LABEL_PRIM_STRIDE), g_Menu->renderContext, x + g_MenuStatRowLabelOffsetX[i], y + g_MenuStatRowLabelOffsetY[i], 0x1000);
        if (i & 1) {
            for (j = start; j < ((u8*)g_Menu->unk35C)[0x32F3]; j++) {
                SetShadeTex((POLY_FT4*)((u8*)g_Menu->unk35C + (g_Menu->renderContext + j * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4)), 0);
                ((POLY_FT4*)((u8*)g_Menu->unk35C + (g_Menu->renderContext + j * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4)))->r0 = MENU_STAT_LABEL_SHADE;
                ((POLY_FT4*)((u8*)g_Menu->unk35C + (g_Menu->renderContext + j * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4)))->g0 = MENU_STAT_LABEL_SHADE;
                ((POLY_FT4*)((u8*)g_Menu->unk35C + (g_Menu->renderContext + j * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4)))->b0 = MENU_STAT_LABEL_SHADE;
            }
        }
    }
    for (i = 0; i < ((u8*)g_Menu->unk35C)[0x32F3]; i++) {
        primOffset = (g_Menu->renderContext + i * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4);
        MenuSetQuadVertices((SVECTOR*)((u8*)g_Menu->unk35C + 0x2420) + i * 4,
                      ((POLY_FT4*)((u8*)g_Menu->unk35C + primOffset))->x0,
                      ((POLY_FT4*)((u8*)g_Menu->unk35C + primOffset))->y0,
                      ((POLY_FT4*)((u8*)g_Menu->unk35C + primOffset))->x1 - ((volatile POLY_FT4*)(primOffset + (u32)g_Menu->unk35C))->x0,
                      ((POLY_FT4*)((u8*)g_Menu->unk35C + primOffset))->y3 - ((volatile POLY_FT4*)(primOffset + (u32)g_Menu->unk35C))->y0);
    }
}


void MenuSetStatBarQuadColors(POLY_G4* pPolys, u_char mode) {
    POLY_G4* pPoly;
    u8 rgb[3];
    s32 i;

    switch (mode) {
    case 0:
        rgb[0] = 0xFF;
        rgb[1] = 0x80;
        rgb[2] = 0x80;
        break;
    case 1:
        rgb[0] = 0x80;
        rgb[1] = 0xFF;
        rgb[2] = 0x80;
        break;
    case 2:
        rgb[0] = 0xFF;
        rgb[1] = 0;
        rgb[2] = 0;
        break;
    case 3:
        rgb[0] = 0;
        rgb[1] = 0;
        rgb[2] = 0xFF;
        break;
    }
    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        pPoly = &pPolys[i];
        SetPolyG4(pPoly);
        pPoly->r0 = rgb[0];
        pPoly->g0 = rgb[1];
        pPoly->b0 = rgb[2];
        pPoly->r1 = rgb[0];
        pPoly->g1 = rgb[1];
        pPoly->b1 = rgb[2];
        pPoly->r2 = 0;
        pPoly->g2 = 0;
        pPoly->b2 = 0;
        pPoly->r3 = 0;
        pPoly->g3 = 0;
        pPoly->b3 = 0;
    }
}
void MenuSetStatBarTileColors(POLY_FT4* pPolys, u_char mode, u_char count, u_char startIndex) {
    POLY_FT4* pPoly;
    u8 rgb[3];
    s32 i;

    rgb[1] = 0x40;
    switch (mode) {
    case 0:
        rgb[0] = 0x80;
        rgb[2] = 0x40;
        break;
    case 1:
        rgb[0] = 0x40;
        rgb[2] = 0x80;
        break;
    case 2:
        rgb[0] = 0x40;
        rgb[2] = 0x40;
        break;
    }
    for (i = 0; i < count; i++) {
        pPoly = &pPolys[startIndex + i * MENU_RENDER_CONTEXT_COUNT];
        SetShadeTex(pPoly, 0);
        pPoly->r0 = rgb[0];
        pPoly->g0 = rgb[1];
        pPoly->b0 = rgb[2];
    }
}
void MenuSetStatBarValues(u_short arg0, u_short arg1, s32 arg2) {
    s32 diff;

    g_MenuStatBarValue = arg0;
    g_MenuStatBarSavedValue = arg1;
    diff = arg1 - arg0;
    g_MenuStatBarDelta = diff;
    g_MenuStatBarValueWidth = MENU_STAT_BAR_WIDTH_MAX * (100 * arg0 / arg2) / 10000;
    if (diff >= 0) {
        g_MenuStatBarDeltaColorMode = 2;
        g_MenuStatBarDeltaSignTexId = MENU_TEX_PLUS;
    } else {
        g_MenuStatBarDeltaColorMode = 3;
        g_MenuStatBarDeltaSignTexId = MENU_TEX_MINUS;
        g_MenuStatBarDelta = arg0 - arg1;
    }
    g_MenuStatBarDeltaWidth = MENU_STAT_BAR_WIDTH_MAX * (100 * g_MenuStatBarDelta / arg2) / 10000;
}

s32 MenuMaxStatValue(s32 unusedArg, volatile u16* p0, volatile u16* p1) {
    SVECTOR unusedFrame[3]; // original allocates a 0x18 frame it never writes
    u16 max = 0;
    s32 i;

    for (i = 0; i < MENU_STAT_LABEL_ROW_COUNT; p0++) {
        i++;
        if (max < *p0) {
            max = *p0;
        }
    }
    for (i = 0; i < MENU_STAT_LABEL_ROW_COUNT; p1++) {
        i++;
        if (max < *p1) {
            max = *p1;
        }
    }

    return max;
}

// PARKED 88.01% under XenoMenu260 (gcc 2.6.0): 1964 bytes / 491 insns against retail
// 1952 / 488, frame 0xA0 against retail's 0xA8.
//  WHAT IS RIGHT: the whole shape - the arg3 if/else picking pEquipmentPanel+0x280 against
// pDressingRoom->statValues, MenuMaxStatValue, the MENU_STAT_LABEL_ROW_COUNT-arg4 row loop,
// one MenuSetStatBarQuadColors + MenuSetQuadVertices + MenuParseNumberToDigits + 4-digit loop
// per row, the digit-count quad loop reading the 0xEB8 prims into the 0x2A00 SVECTORs, the
// every-other-row MenuSetStatBarTileColors, the arg3-gated delta block (0x2228 quad, 0x31E0
// quad, 0x1770 prims, 3 delta digits, 0x2D80 SVECTORs) and the seven accumulators with their
// 0x140/0x80/0x48/0x80/8 steps.
//  WHAT MOVED IT: 85.02 first body; 85.69 after spelling every per-row byte access as
// ((u8*)g_Menu->unk35C + i)[0x32C0] (the (p + i)[K] form is the only one that emits retail's
// base-first addu, probed with cc1_probe.sh; p[K + i] emits index-first); 88.01 after
// declaring pStat/pSaved u16* volatile.
//  NAMED RESIDUAL (round 628 measurements): retail's frame has no expand-time local - its
// nine local slots sit 8 bytes apart (0x20 max, 0x28 arg3, 0x30 arg4, 0x38 pStat, 0x40
// pSaved, 0x60 rowOfs, 0x68 deltaVertOfs, 0x70 colorOfs, 0x78 valueVertOfs, in a 12 x 8 slot
// var area with 0x48/0x50/0x58 allocated and never touched), so all nine are reload SPILLS
// and it keeps exactly SEVEN values in registers (arg1 s5, arg2 s6, yOfs s4, valuePrim fp,
// deltaPrim s7, i s1, j s0, with s2/s3 as reload targets). This body instead puts
// pStat/pSaved in 4-byte decl slots at 0x20/0x24 (volatile -> put_var_into_stack pads them
// to 4 while a plain spilled pointer gets an 8-byte reload slot) and keeps `max` in a
// register, so the frame is 8 short and every sp operand differs; the slot count is what
// forces the register numbering to rotate by one (arg1 s4 here, s5 in retail).
//  MEASURED THIS ROUND, all against 88.01 / 1964 / 491:
//   + volatile on max only -> 87.35% / 1968 / 492 (frame 0xA8 reached, but the pointers
//     stay in registers)
//   + volatile on max + all four accumulators -> 84.28% / 1968 / 492
//   + volatile on all four accumulators, plain pStat/pSaved -> 83.80% / 1968 / 492 (396
//     differing lines, the pointers never spill)
//   dropping volatile from pStat/pSaved (plain body) -> 85.69% / 1968 / 492 but retail's
//     EXACT 0xA8 frame, 304 differing lines. So the two ends are: volatile pointers buy the
//     register set and lose the frame, plain pointers buy the frame and lose the register
//     set, and no combination reaches retail's nine spills + seven registers on 2.6.0.
//  ALSO TRIED (dead): an if around the loop instead of the early return (two blez, retail has
// one); a do-while (83.76, moves the accumulator updates out of retail's order); quadX split
// from digitX (kept, 85.09 -> 85.32); g_MenuStatRowLabelOffsetY[7..10] for D_801E9D78..84
// (reverted, renames retail's R_MIPS_LO16 reloc); declaration order sorted into retail's slot
// order with -fschedule-insns off (85.69, same as plain). Presets screened: 2.7.2 87.05,
// -O1 53.95, -O3 30.90, cdk and -G0 do not compile.
//  Smaller residual pieces: the two quad loops read their four u16 prim fields in a different
// order (retail a1=0xEB8, a2=0xEBA, a3=0xEC0, v0=0xEB8, v1=0xEBA, v0=0xED2), and retail
// reads D_801E9D78 / g_MenuStatBarValueWidth with lhu at the value quad (0x3100) but with lw
// at the delta quad (0x31E0) where this body gets lhu at both.
//  RE-MEASURED in a redo lane, all XenoMenu260, retail 488 insns / 1952 bytes:
//   park as stored                          88.01% / 1964 b / 491 i / 329 diff lines, frame 0xA0
//   park minus the redundant early return    86.95% / 1960 b / 490 i / 328, frame 0xA0. That guard
//     duplicates the loop's own test: retail has ONE blez and recomputes 7-arg4 at the back edge,
//     so removing it is structurally right and takes the body 8 bytes from retail, but objdiff
//     scores the guard body's register set higher, so it is kept for now.
//   plain pStat/pSaved (no volatile), no early return  85.75% / 1964 b / 491 i / 307 diff lines -
//     the fewest differing lines of any variant, frame EXACTLY 0xA8 and vars 96, i.e. retail's
//     twelve 8-byte slots with three unused. So the volatile pointers are what cost the 8 bytes:
//     retail has NO addressable local at all (all nine slots are reload spills 8 apart), and the
//     three unused 0x48/0x50/0x58 are the three pseudos that won registers: valuePrimOfs,
//     deltaPrimOfs, yOfs.
//   volatile on pStat/pSaved/max              87.35% / 1968 b / 492 i
//   all four prim reads volatile (both quad loops)  87.95% / 1972 b / 493 i - the load order
//     inside MenuSetQuadVertices' arguments stays wrong, so this is not the lever.
//  CONCLUSION for the next attempt: the residual is WHICH pseudos spill. Retail spills rowOfs
// (0x60), deltaVertOfs (0x68), colorOfs (0x70), valueVertOfs (0x78) and keeps valuePrimOfs (fp),
// deltaPrimOfs (s7), yOfs (s4) plus arg1 (s5), arg2 (s6), i (s1), j (s0). Only the plain-pointer
// body reaches that twelve-slot shape, but there pStat/pSaved/max take registers instead. What is
// needed is a body where all twelve pseudos still want a spill slot while the three that win
// registers are the accumulators - i.e. make pStat/pSaved/max cost a spill slot without the
// 4-byte volatile slot.
// Round 667 re-measured the three open variants, all XenoMenu260 against 88.01 / 1964 / 491:
//   plain pStat/pSaved again 85.7x with retail's EXACT 0xA8 frame, and the diff shows WHY the
//     pointers reach registers: with a plain pointer gcc 2.6.0 STRENGTH-REDUCES pStat[i] into an
//     advancing pointer that it then stores at 0x70/0x78 and reloads every iteration, while retail
//     re-forms `sll v1,i,1 / addu v0,v1,pStat` from the spilled base. So the two slots those giv
//     copies take are exactly the two retail gives pStat/pSaved, and the spill decision follows
//     from the giv, not the other way round.
//   volatile deref ((volatile u16*)pStat)[i] (kills the giv, keeps plain pointers)
//     86.15 / 1968 / 492.   u16* volatile pStat only 87.03 / 1964 / 491.
//   u16* volatile pSaved only 87.55 / 1968 / 492 - 272 differing lines, the fewest of any variant
//     measured so far, but 492 insns. Next idea to try: a spelling that keeps the loop reading the
//     base pointer from its slot (no giv) AND gives it an 8-byte slot, which pSaved-only shows is
//     possible for one pointer.
// PARK 92.26% / 1940 bytes / 485 insns, 267 differing lines, under XenoMenu260
// (gcc-2.6.0); retail is 1952 / 488, frame 0xA8 against this body's 0xA0.
// WHAT THE THREE EDITS BELOW ARE (round 687, each measured on this body):
//  1. plain `u16* pStat/pSaved` instead of `volatile` ones - the volatile pointers took
//     4-byte expand-time slots at 0x20/0x24; plain ones spill as 8-byte reload slots.
//  2. `volatile s32 max` - that is what allocates retail's FIRST slot (0x20) BEFORE the
//     two u_char argument home slots, which then land at 0x28/0x30 exactly as retail has
//     them. With it the frame is retail's 0xA8 in the for-loop form and the arg3==0/else
//     pointer stores hit 0x38/0x40 like retail. This is the single finding of the round.
//  3. the outer row loop spelled as `i = 0; if (i < N) { inits; row: ... i++; if (i < N)
//     goto row; }` (lever a-goto-back-edge-stops-loop-c-hoisting-an-invariant-symbol-
//     address): with no loop note, loop.c never strength-reduces pStat[i]/pSaved[i], so
//     the two pointers keep their expand-time pseudos and take slots 0x38/0x40 (retail)
//     instead of the giv pointer's late slot pair, and the accumulator inits are emitted
//     AFTER the entry blez in retail's order. 85.75 (plain+volatile max, for loop) ->
//     90.86 (goto) -> 92.26 with the inits moved inside the guard in retail's emission
//     order (deltaPrim, deltaVert, yOfs, valuePrim, valueVert, rowOfs, colorOfs).
// NAMED RESIDUAL: retail spills SIX values into 8-apart slots and keeps seven in the
// callee-saved set (arg1 s5, arg2 s6, yOfs s4, valuePrim fp, deltaPrim s7, i s1, j s0);
// this body spills five and keeps one more (colorOfs wins $s2), so the frame is 8 short
// and every s-register number is one lower. The slot POSITIONS are otherwise identical:
// max 0x20, arg3 0x28, arg4 0x30, pStat 0x38, pSaved 0x40, then retail's three
// allocate-and-free temps 0x48/0x50/0x58 and its four accumulators at 0x60/0x68/0x70/
// 0x78 where this body reuses 0x48/0x50/0x58 (assign_stack_temp reuses the freed slots)
// and keeps colorOfs in a register. Not source-reachable by ref count: volatile
// colorOfs (89.71) and volatile on the value quad reads (87.95) both cost more than they
// buy. Remaining smaller pieces: the delta quad (0x31E0) loads D_801E9D78 and
// g_MenuStatBarValueWidth with lw where this body gets lhu (the value quad, 0x3100, is
// lhu in both), and the two inner count loops read their four prim u16 fields in retail's
// order only sometimes.
// Presets screened earlier and re-confirmed dead on this body by the round-628 note:
// 2.7.2 87.05, -O1 53.95, -O3 30.90, cdk and -G0 do not compile.
// ROUND 713 re-measured this body from a clean un-park: 92.26% / 1940 b / 485 insns, 267
// differing lines, frame 0xA0, and CLOSED the frame accounting: cc1 says
// ".frame $sp,160 # vars= 88, regs= 10/0, args= 32" against retail 0xA8, and BOTH bodies save
// the SAME ten words (s0-s7, fp, ra), so the 8 bytes are one dead RELOAD slot, not a register.
// Retail opens all twelve var slots - 0x20 max, 0x28/0x30 arg homes, 0x38/0x40 the pointers,
// 0x48/0x50/0x58 allocated and never touched, 0x60/0x68/0x70/0x78 the four loser accumulators
// (rowOfs, deltaVertOfs, colorOfs, valueVertOfs) - i.e. retail spills ALL FOUR and keeps only
// three accumulators (yOfs s4, valuePrim fp, deltaPrim s7), while this body spills three and
// keeps the fourth in $s6. That is the entire rotation, so the residual is spill PRESSURE
// (three more slot-wanting pseudos in retail), not the frame size: an expand-time pad proves
// the frame itself is reachable - "u_long pad[2];" as the FIRST declaration takes 0x28 and
// gives exactly vars= 96 / frame 0xA8 with the ten save words on retail 0x80..0xA4 and 259
// differing lines instead of 267 - but the score and size stay 92.26 / 1940 / 485 because it
// fixes the frame without moving the spill set. Not shipped (a dead over-sized array is not
// source the original wrote). The same pad declared LAST gets no slot at all, and a dead
// SCALAR gets none either (frame stays 0xA0), so an expand-time pad only works first in the
// list. NEW FACT about the unit data: the delta quad reads D_801E9D78 and
// g_MenuStatBarValueWidth with lw (801D8A24 / 801D8A2C) while the value quad 0x27C bytes
// earlier reads the SAME D_801E9D78 with lhu (801D87AC), so the original TU sees one address
// through two typed objects and a u16-only declaration cannot give the delta site its lw.
// ROUND 718 re-measure from a clean un-park: 92.26% / 1940 bytes / 485 insns (retail 1952 / 488), 267 differing lines, frame 0xA0.
// WHAT THE REGISTER GAP IS, named exactly (this is the round's one finding): retail holds TWELVE cross-call
// values and this body ELEVEN. Retail's set is j s0, i s1, digitX s2, a COPY of deltaPrimOfs s3, yOfs s4,
// arg1 s5, arg2 s6, deltaPrimOfs s7, valuePrimOfs s8, plus the four spilled accumulators rowOfs 0x60 /
// deltaVert 0x68 / colorOfs 0x70 / valueVert 0x78. The copy is real and visible: move s3,s7 immediately
// before the delta digit loop (next to move s0,zero and li s2,0x28), used at the digit prim address
// addu t0,s3,t0 where the tile-colors site 0x13D08 still uses s7. So colorOfs is spilled because the copy
// takes the ninth register, not because of any spelling of colorOfs.
// MEASURED: adding that copy as a source local (s32 digitPrimOfs, assigned deltaPrimOfs right after
// MenuParseNumberToDigits(g_MenuStatBarDelta) and used at digitPrimOfs + unk35C + count*0x50) DOES reach
// retail's frame 0xA8 and cuts differing lines 267 -> 234, but the new allocno wins its register off
// deltaPrimOfs instead of off colorOfs (deltaPrim then reads lw 0x48(sp) at the copy site): 90.30% /
// 1960 bytes / 490 insns, so 8 bytes over retail and not shippable. The next attempt should keep the copy
// AND make colorOfs the loser - the two candidates for that are a colorOfs with a shorter live range or a
// copy whose allocno ranks below deltaPrimOfs's (loop-depth weighting is what makes the in-loop copy win).
// ALSO MEASURED DEAD this round: moving the rowOfs/colorOfs inits after valueVertOfs (byte-identical to the
// parked body, 92.26 / 1940 / 485, slot order unchanged).
// ROUND 740: the accumulator INCREMENTS at the bottom of the row loop are emitted in SOURCE order on 2.6.0,
// and writing them in retail's order (deltaPrimOfs, rowOfs, yOfs, deltaVertOfs, colorOfs, valueVertOfs,
// [0x32EA store], i++, valuePrimOfs) makes the whole 0x801D8D40 tail - including the valuePrimOfs += 0x140
// reorg pulls into the loop's delay slot - INSTRUCTION-IDENTICAL to retail; 92.26 -> 92.30, still 1940 / 485,
// 267 differing lines (the tail's only remaining difference is which sp slot each accumulator owns).
// Re-measured with that order in place, the round-718 digitPrimOfs copy is still a loss: 90.52 / 1960 / 490,
// 244 differing lines - the copy wins the ninth callee-saved register off deltaPrimOfs (which then reads
// 0x48(sp) at the copy site) instead of off colorOfs, exactly as round 718 measured at 90.30.
// 92.30 (was 92.26)
/*
void func_801D8644(u_char arg0, s32 arg1, s32 arg2, u_char arg3, u_char arg4) {
    u16* pStat;
    u16* pSaved;
    volatile s32 max;
    s32 rowOfs;
    s32 valuePrimOfs;
    s32 deltaPrimOfs;
    s32 colorOfs;
    s32 valueVertOfs;
    s32 deltaVertOfs;
    s32 yOfs;
    s32 digitX;
    s32 quadX;
    s32 primOfs;
    s32 i;
    s32 j;

    if (arg3 == 0) {
        pSaved = g_Menu->pDressingRoom->statValues;
        pStat = pSaved;
    } else {
        pStat = (u16*)((u8*)g_Menu->pEquipmentPanel + 0x280);
        pSaved = g_Menu->pDressingRoom->statValues;
    }
    max = MenuMaxStatValue(0, pStat, pSaved);
    i = 0;
    if (i < MENU_STAT_LABEL_ROW_COUNT - arg4) {
        deltaPrimOfs = 0x1770;
        deltaVertOfs = 0x2D80;
        yOfs = 0;
        valuePrimOfs = 0xEB0;
        valueVertOfs = 0x2A00;
        rowOfs = 0;
        colorOfs = 0;
    row:
        ((u8*)g_Menu->unk35C + i)[0x32C0] = 0;
        ((u8*)g_Menu->unk35C + i)[0x32CE] = 0;
        MenuSetStatBarValues(pStat[i], pSaved[i], max);
        MenuSetStatBarQuadColors((POLY_G4*)(colorOfs + 0x2030 + (u32)g_Menu->unk35C), 0);
        MenuSetQuadVertices((SVECTOR*)(i * 0x20 + 0x3100 + (u32)g_Menu->unk35C),
                            D_801E9D78 + arg1,
                            arg2 + D_801E9D7C + yOfs,
                            g_MenuStatBarValueWidth, MENU_STAT_BAR_QUAD_HEIGHT);
        ((u8*)g_Menu->unk35C + i)[0x32DC] = g_Menu->renderContext;
        MenuParseNumberToDigits(g_MenuStatBarValue);
        for (j = 0; j < MENU_STAT_VALUE_DIGIT_COUNT; j++) {
            if (g_Menu->digits[MENU_STAT_VALUE_DIGIT_START + j] != MENU_DIGIT_NONE) {
                ((u8*)g_Menu->unk35C + i)[0x32C0] +=
                    func_8002675C(g_Menu->resources, g_Menu->digits[MENU_STAT_VALUE_DIGIT_START + j],
                                  (POLY_FT4*)(valuePrimOfs + (u32)g_Menu->unk35C +
                                              ((u8*)g_Menu->unk35C + i)[0x32C0] * 0x50),
                                  g_Menu->renderContext,
                                  arg1 + D_801E9D80 + j * MENU_DIGIT_SPACING,
                                  arg2 + D_801E9D84 + yOfs, 0x1000);
            }
        }
        for (j = 0; j < ((u8*)g_Menu->unk35C + i)[0x32C0]; j++) {
            primOfs = rowOfs + (g_Menu->renderContext + j * 2) * sizeof(POLY_FT4);
            MenuSetQuadVertices((SVECTOR*)(valueVertOfs + (u32)g_Menu->unk35C + j * 0x20),
                                *(u16*)((u8*)g_Menu->unk35C + primOfs + 0xEB8),
                                *(u16*)((u8*)g_Menu->unk35C + primOfs + 0xEBA),
                                *(u16*)((u8*)g_Menu->unk35C + primOfs + 0xEC0) -
                                    *(volatile u16*)((u8*)g_Menu->unk35C + primOfs + 0xEB8),
                                *(u16*)((u8*)g_Menu->unk35C + primOfs + 0xED2) -
                                    *(volatile u16*)((u8*)g_Menu->unk35C + primOfs + 0xEBA));
        }
        if (i & 1) {
            MenuSetStatBarTileColors((POLY_FT4*)(valuePrimOfs + (u32)g_Menu->unk35C), 2,
                                     ((u8*)g_Menu->unk35C + i)[0x32C0], g_Menu->renderContext);
        }
        ((u8*)g_Menu->unk35C + i)[0x32C7] = g_Menu->renderContext;
        if (arg3 != 0) {
            MenuSetStatBarQuadColors((POLY_G4*)(colorOfs + 0x2228 + (u32)g_Menu->unk35C), g_MenuStatBarDeltaColorMode);
            if (g_MenuStatBarDeltaColorMode == 2) {
                quadX = D_801E9D78 + arg1 + g_MenuStatBarValueWidth;
            } else {
                quadX = D_801E9D78 + arg1 + g_MenuStatBarValueWidth - g_MenuStatBarDeltaWidth;
            }
            MenuSetQuadVertices((SVECTOR*)(i * 0x20 + 0x31E0 + (u32)g_Menu->unk35C), quadX,
                                arg2 + D_801E9D7C + yOfs,
                                g_MenuStatBarDeltaWidth, MENU_STAT_BAR_QUAD_HEIGHT);
            ((u8*)g_Menu->unk35C + i)[0x32E3] = g_Menu->renderContext;
            if (arg3 != 0 && g_MenuStatBarDelta != 0) {
                ((u8*)g_Menu->unk35C + i)[0x32CE] +=
                    func_8002675C(g_Menu->resources, g_MenuStatBarDeltaSignTexId,
                                  (POLY_FT4*)(deltaPrimOfs + (u32)g_Menu->unk35C),
                                  g_Menu->renderContext, arg1 + D_801E9D80 + 0x20,
                                  arg2 + D_801E9D84 + yOfs, 0x1000);
                MenuParseNumberToDigits(g_MenuStatBarDelta);
                digitX = 0x28;
                for (j = 0; j < MENU_STAT_DELTA_DIGIT_COUNT; j++) {
                    if (g_Menu->digits[MENU_STAT_DELTA_DIGIT_START + j] == MENU_DIGIT_NONE) {
                        continue;
                    }
                    ((u8*)g_Menu->unk35C + i)[0x32CE] +=
                        func_8002675C(g_Menu->resources, g_Menu->digits[MENU_STAT_DELTA_DIGIT_START + j],
                                      (POLY_FT4*)(deltaPrimOfs + (u32)g_Menu->unk35C +
                                                  ((u8*)g_Menu->unk35C + i)[0x32CE] * 0x50),
                                      g_Menu->renderContext, arg1 + D_801E9D80 + digitX,
                                      arg2 + D_801E9D84 + yOfs, 0x1000);
                    digitX += MENU_DIGIT_SPACING;
                }
                for (j = 0; j < ((u8*)g_Menu->unk35C + i)[0x32CE]; j++) {
                    primOfs = rowOfs + (g_Menu->renderContext + j * 2) * sizeof(POLY_FT4);
                    MenuSetQuadVertices((SVECTOR*)(deltaVertOfs + (u32)g_Menu->unk35C + j * 0x20),
                                        *(u16*)((u8*)g_Menu->unk35C + primOfs + 0x1778),
                                        *(u16*)((u8*)g_Menu->unk35C + primOfs + 0x177A),
                                        *(u16*)((u8*)g_Menu->unk35C + primOfs + 0x1780) -
                                            *(volatile u16*)((u8*)g_Menu->unk35C + primOfs + 0x1778),
                                        *(u16*)((u8*)g_Menu->unk35C + primOfs + 0x1792) -
                                            *(volatile u16*)((u8*)g_Menu->unk35C + primOfs + 0x177A));
                }
                MenuSetStatBarTileColors((POLY_FT4*)(deltaPrimOfs + (u32)g_Menu->unk35C),
                                         g_MenuStatBarDeltaColorMode - 2, ((u8*)g_Menu->unk35C + i)[0x32CE],
                                         g_Menu->renderContext);
                ((u8*)g_Menu->unk35C + i)[0x32D5] = g_Menu->renderContext;
                ((u8*)g_Menu->unk35C)[0x32F2] = 1;
            }
        }
        deltaPrimOfs += 0x140;
        rowOfs += 0x140;
        yOfs += MENU_DIGIT_SPACING;
        deltaVertOfs += 0x80;
        colorOfs += 0x48;
        valueVertOfs += 0x80;
        ((u8*)g_Menu->unk35C + i)[0x32EA] = 1;
        i++;
        valuePrimOfs += 0x140;
        if (i < MENU_STAT_LABEL_ROW_COUNT - arg4) {
            goto row;
        }
    }
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc8", func_801D8644);









void MenuDrawStatTable(s32 arg0, u_char arg1, s32 arg2, s32 arg3) {
    s32 width = 0x98;
    s32 height = 0x26;
    u_char value;

    if (arg1 != 0) {
        width = 0x80;
        height = 0x90;
    }
    value = arg3;
    MenuSetStatRowLabelQuads(width, height, value);
    func_801D8644(arg0, width, height, arg2, value);
    g_Menu->pManager->shouldRenderUnk35C = 1;
    g_Menu->unk35C->renderContext = *(u_char*)&g_Menu->renderContext;
}

// Draws the name rows of the equipment panel: one row per equipped weapon or
// accessory, its name rendered into the row's MenuString and the row's quad set
// from that width. arg0 is the party slot whose ids are shown, arg1 picks the row
// group (0 the character's own equipment, 1 and 2 the two gear panels), arg2 reads
// the ids the panel itself holds instead of the live records, and arg3 takes the
// names from the character's gear rather than the character.
// PARK 94.61% / 2160 bytes / 540 insns (retail 2144 / 536), 218 differing lines, under
// XenoMenu260 (gcc 2.6.0). Body below = the row dispatch spelled as a SWITCH over `i`
// with cases 0 and 1..4 (this round's find). That spelling reproduces retail's ENTIRE
// dispatch verbatim: the `bltz`/`slti 5`/`beqz` signed range check, `j <the i==4 test>`
// with `li v0,4` in the slot, `beqz s0 -> case 0` with `li v0,2` in the slot, and
// `beq s7,v0` for the case-4 guard. No if/else chain emits the range check: that body
// is 93.56% / 2140 / 535, ONE instruction short of retail and therefore unlinkable.
// 2.6.0 picks a decision tree over a jump table for these five values (no `jr`, no
// .rodata), which is why menu/main/misc8 needs no own_rodata.py. The odd-looking
// `if (i != 4 || arg3 != 0)` is what makes case 4 share cases 1-3's body in ONE block,
// which is retail's shape: i==4 falls into the same .L801D91C8 arm when arg3 != 0 and
// skips the render otherwise. (An earlier, different switch spelling - case 0 plus a
// `default:` shared arm - measured 64.99% at 2144/536; do not conflate the two.)
// REMAINING residuals, all measured:
// - +4 instructions/16 bytes over retail, and the i==4 arm is where they are: retail
//   re-forms `a0 = s1 + panel` (index-first `addu a0,s1,a0`) and then `v0 = ctx*0x28 + a0`
//   once per store group; ours builds `ctx*0x28 + s1` first and adds the panel base last,
//   so the arm carries an extra `lw v0,776(a1)` reload and a `nop` (about 14 lines).
// - the callee-saved ROTATION, the largest remaining block (~40 lines): retail TextureX
//   base=$s6, Glyph base=$s5, arg1&0xff=$s7, pExtraId cursor=$s4; ours $s5/$s4/$s6/$s7 -
//   the set is rotated by one and the cursor sits LAST. Retail's cursor reuses the
//   register arg1's raw value vacates (`andi s7,s4,0xff` kills arg1 before retail's
//   `lw s4,0x40(sp)`); ours loads it into $s7 in the `beqz` delay slot BEFORE the two
//   table bases, so the two live ranges overlap and the reuse is impossible. First
//   -da -dl -dg read (cc1 2.6.0 -O2 -G8 on build/src/menu/main/misc8.c.i):
//   `26 regs to allocate: 360 89 87 638 640 132 86 217 71 90 461 439 137 215 85 84 82
//   77 83 88 73 75 81 79 393 80`, dispositions `89 in 16` (i, 72 refs / 366 insns),
//   `86 in 18` (pHeap, 24 / 371), `71 in 17`, `137 in 19` + `217 in 19`, `73 in 20`,
//   `439 in 21`, `215 in 22`, and NOTHING in 23: the cursor is a block-local qty
//   local-alloc hands $s7, where retail's came out of global-alloc in $s4.
//   Unresolved: how to make the cursor's def land after arg1's last use.
// - rowX (u16, 0x28(sp)): retail stores it with `sw` and reads it back with `lhu`;
//   `u16` gives `sh` (2 rows) and `u32` gives `lw` + `andi` at 2152 / 538 (93.10% on the
//   if-chain body). No spelling found for sw-store + lhu-load.
// - `sw s1,0x50(sp)` (the masked arg0 the i==4 arm re-reads) and `lw s4,0x40(sp)` (the
//   cursor) sit after the two table bases in retail and before/among them here.
// Measured dead before this round (do not re-try): `u_char rowGroup = arg1;` everywhere
// (byte identical), `s32 arg0` (90.50), -O1 63.48, -O3 90.50, gcc 2.7.2 90.35,
// 2.7.2-cdk 80.65, and a 4-minute permuter run (base 5420 -> best 4965) whose only find
// was the u_char arg0 parameter. All of those were measured on the if-chain body.
// Ghidra/asm facts worth keeping: pEquipmentPanel is a 0x2AC buffer of 5 MenuString plus
// its own id copies; g_MenuNameTextureX is s32[] (lw, stride 4); g_MenuGlyphSjisTable is
// read as u8 with stride 4; D_801E9D88 is u16[][2] with stride 4; rect.x = 0x140 +
// ((i / 2) & 1) * 0x20 and rect.y = 0x27 + (i / 4) * FONT_LETTER_HEIGHT; the polys of one
// MenuString start at 0x200 and are 0x28 bytes each (u0 0xC, u1 0x14, u2 0x1C, u3 0x24,
// clut 0xE, tpage 0x16). The masked arg3 lives in $s3 in both, pHeap in $s2, i in $s0.
// PARK 98.93% / 2140 bytes / 535 insns (retail 2144 / 536), 111 differing lines, under
// XenoMenu260 (gcc 2.6.0). Round 602 redo: 94.61 -> 98.93 with THREE finds, all measured.
// (1) THE PALETTE `?:` (94.61 -> 97.45, -35 differing lines, -8 insns): retail computes the
// clut store's ADDRESS BEFORE the palette branch and puts `addu v1,v1,a0` in the `beqz`
// delay slot, which only a conditional expression on the RIGHT of the assignment does -
// `p->clut = ((cond) ? g_SystemPalette2 : g_SystemPalette1);`. The `if/else` + separate
// store body leaves the whole address (lui/lw/spill reload, 12 insns) in the fall-through
// block after the branch.
// (2) THE TWO POLY INDEX SUMS ARE TWO DIFFERENT SPELLINGS (97.45 -> 97.99 -> 98.93). Retail
// sums the ROW first (`addu a0,s1,a0` = i*0x80 + panel, then `addu v0,v0,a0` for
// renderContext*0x28) for the eight u/v stores, and the typed `strings[i].polys[rc].X`
// subscript sums the two scaled indices first (`addu v0,v0,s1 / addu a0,a0,v0`). The
// offset-term-first cast sum (lever c-cast-sum-with-the-offset-term-first, measure
// `(POLY_FT4*)(renderContext*sizeof(POLY_FT4) + (u32)(panel->strings + i)))->X`) gives
// retail's pair at all eight. tpage and clut must KEEP the typed subscript: their index is
// the constant 0x200 (gcc folds i*128 for the known i==4), and there fold reassociates to
// retail's base-last `addu a0,a0,v1` instead - the cast sum costs those two stores.
// (3) D_801EA584, NOT g_MenuNameTextureX: retail's relocation names 0x801EA584, the 3-word
// name-strip texture-X table after g_MenuNameTextureX (asm/menu/data agree; misc6.c already
// declares `extern s32 D_801EA584[]`). The u0..u3 sources are D_801EA584[arg0]*4.
// REMAINING, one residual: the callee-saved ROTATION plus the instruction it costs. Retail
// preheader emits `[nop][beqz][move s2,v0][andi s7,s4,0xff][andi s1,s1,0xff][base s6][base
// s5][sw s1,0x50(sp)][move s1,zero][lw s4,0x40(sp)]` - the cursor's load is LAST and takes
// the register arg1's raw value vacated. Ours emits `[lw s7,64(sp)][beqz]...[andi s6]...
// [addu s4][move s1,zero]`: the cursor's def is hoisted into the load-delay slot of
// `lw t0,32(sp)` (filling retail's `nop`, hence 535 vs 536), so it takes $s7 and every other
// hand-out rotates down one ($s4/s5 vs retail's $s5/$s6). Measured dead on this round:
// `for (i = 0, pExtraId = pExtraIds; ...)` (byte-identical - the front end hoists the
// init), and the older `u_char rowGroup = arg1;`, `s32 arg0`, -O1/-O3, 2.7.2, 2.7.2-cdk.
// Also still open: rowX is `u16` so the two stores are `sh` where retail has `sw`, while the
// call reads it with retail's `lhu`; `s32 rowX` gives `sw` + `lw`/`andi` (+3 insns, 94.16%),
// and `u32 rowX` + `(u16)rowX` at the call buys retail's two `sw` stores but turns the read into
// `lw t0,40(sp)` + `andi` (538 / 98.48%): the store width and the load width cannot be fixed
// independently, so the u16 body stays. Round 611 also measured, for the cursor's block:
// `if (rowCount > 0) { pExtraId = pExtraIds; for (i = 0; ...) }` puts the init after a guard but
// gcc keeps its own as well (537 insns, 98.26%).
// Round 653 redo, re-scored first: the stored body is still 98.93% / 2140 / 535, and the diff is
// ONE named thing - retail's `sw s1,80(sp)` (the masked arg0's spill) sits AFTER the two table
// bases, right before `move s1,zero`, where ours emits it BEFORE them, and the cursor's `lw` is
// therefore the first insn of the loop preheader in ours, so reorg fills retail's `nop` with it
// and it takes $s7 (retail's $s4, the register arg1's raw value vacated) - every other callee-saved
// name rotates and the function is 1 insn short. So the whole residual is WHERE the two table
// bases are emitted relative to the front-end code, which needs the bases to be source statements.
// Measured this round, both against 98.93 / 2140 / 535:
//  + the bases as source locals `pNameTextureX = &D_801EA584[arg0]; pGlyphIds =
//    &g_MenuGlyphSjisTable[arg0 * 4];` before the loop (`*pNameTextureX * 4`, `*pGlyphIds` in the
//    eight u/v stores) -> 95.80% / 2148 / 537: they do move ahead of the spill, but the two extra
//    instructions and 185 differing lines say the pointer locals cost more than the ordering buys.
//  + `i = 0; do { } while (0); pExtraId = pExtraIds; for (; i < rowCount; i++)` (split init plus a
//    block-boundary barrier) -> byte-identical to the stored body, so the empty do-while does not
//    split a 2.6.0 preheader here (same as the two sound func_8003E04C-family measurements).
// Round 654 redo, re-scored first: 98.93% / 2140 / 535, same single preheader residual. The second
// residual is the u16 rowX's two `sh` stores where retail has `sw` (0xD0 and 0x28 to the same slot)
// against an `lhu` read at the MenuSetQuadVertices call - a WORD store read as a HALFWORD, so retail's
// local was word-typed and its call argument reached reload as a HImode subreg of a spilled pseudo,
// which alter_subreg folds to `lhu`. Both word spellings give the stores and lose the read:
//  + `s32 rowX` -> `sw`/`sw` exact, but the argument becomes `lw 40(sp)` + `andi 0xffff` (+2 insns),
//    98.48% / 2152 / 538.  + `u32 rowX` -> same stores, same 98.48 / 2152 / 538. So the fold is not
// reachable from a word-typed local here and the u16 body (which owns the `lhu`) stays.
//  + `pExtraId = pExtraIds;` as a statement before the loop instead of in the for-init ->
//    byte-identical to the stored body (98.93 / 2140 / 535).
// ROUND 674 (re-measured un-parked: 98.93% / 2140 bytes / 535 insns against retail 2144 / 536, 111 differing lines)
// NORMALIZED-DIFF PROOF that this park has exactly two residuals and no third: read the whole diff and canonicalise
// every s-register/argument register name, and of the 111 differing lines only these are real - (a) the two rowX
// stores `sw t0,0x28(sp)` vs `sh` (0xD0 and 0x28, and retail's call reads the same slot with `lhu a1,0x28(sp)` at
// 14648), and (b) ONE preheader window: retail emits `lw t0,32(sp) / nop / beqz / move s2,v0 / andi s7,s4,0xff /
// andi s1,s1,0xff / [texX base s6] / [glyph base s5] / sw s1,80(sp) / move s1,zero / lw s4,64(sp)`, ours emits
// `lw t0,32(sp) / lw s7,64(sp) / beqz / move s2,v0 / andi s6,s4,0xff / andi s1,s1,0xff / sw s1,80(sp) /
// [texX base s5] / [glyph base s4] / move s1,zero`. Every other differing line is a branch-target offset shifted
// by the one missing instruction (all `+0x...` operands read 4 lower on ours) - there is NO other structural
// difference, so the function is one preheader order away plus the rowX pair, and the two are independent.
// The rotation is therefore ONE fact: among {cursor, texX base, glyph base, arg1&0xff} retail hands out s4/s5/s6/s7
// and ours s7 for the cursor and s4/s5/s6 for the other three, i.e. exactly retail's list rotated by one with the
// cursor last. Both allocator-placed insns (the cursor's `lw 64(sp)` and the masked-arg0 spill `sw s1,80(sp)`)
// sit EARLY in ours and LATE in retail, which says retail's preheader RTL is [hoisted invariants][loop init] and
// ours has the cursor's definition ahead of the invariant motion - the note's open question stands.
// New this round, measured dead: `for (i = 0, pExtraId = pExtraIds; i < rowCount; i++, pExtraId++)` (the cursor
// increment moved into the for-clause, i.e. the spelling that could make it a loop.c biv init) -> 111 differing
// lines, 2140 / 535, byte-identical to the stored body.
// Do not re-try (all measured on this body or the earlier if-chain body): u16->s32/u32 rowX (98.48 / 2152 / 538 and
// 93.10), `pExtraId = pExtraIds;` hoisted out of the for-init (identical), the `if (rowCount > 0)` guard (537),
// a do-while barrier between the split init and the loop (identical), the two table bases as source pointer locals
// (95.80 / 2148 / 537), u_char rowGroup (identical), -O1/-O3, 2.7.2, 2.7.2-cdk, and a 4-minute permuter run.
// Below 99% there is no permuter run, so the next lane should re-measure once, read this note, and leave.
// ROUND 697: re-measured un-parked as stored -> 98.93% / 2140 / 535 (retail 2144 / 536), 111 differing lines, so the
// note above is current. The one-instruction deficit and the register rotation are now NAMED from the retail stream at
// 0x14040: retail's preheader emits NO invariant before the loop-entry test - the stream is `lw t0,0x20(sp)` (rowCount),
// then a load-delay `nop`, then `beqz t0` with the HeapAlloc result `addu s2,v0,zero` in the branch's delay slot, and the
// WHOLE invariant group follows the branch (andi s7,s4,0xff / andi s1,s1,0xff / the two table bases / `sw s1,0x50(sp)` /
// `addu s1,zero,zero` for i / `lw s4,0x40(sp)` for the cursor). Ours lands the cursor's `lw s7,0x40(sp)` before the test,
// reorg pushes the beqz past it to fill the load-delay slot, and that is exactly the missing nop; every other insn of the
// 535 is retail's. Slot 0x40(sp) is pExtraIds (stored at 0x13F40 from the character pointer and at 0x14030 from the
// panel's), so the early load is `pExtraId = pExtraIds`, nothing else. Consequence for the rotation: retail's cursor takes
// $s4 - arg1's ENTRY register, free exactly because `andi s7,s4,0xff` moved the mask to $s7 - and only gets its load at
// the end of the preheader, whereas ours allocates the cursor LAST ($s7) and the other three $s6/$s5/$s4. So the five
// s-registers are NOT an independent puzzle: both residuals are one fact, the position of the cursor's init relative to
// the loop-entry branch, i.e. the cursor's allocno priority/live range, and a body cannot reach it while the guard is a
// plain `i < rowCount` test - the invariant group has to belong to the loop-head block. Next lane: attack that, not the
// register names (all the register-name spellings above were measured dead).
// AND the rowX residual has a measured answer this note does not use: lever
// `spill-a-word-store-read-back-with-lhu-is-one-spilled-si-pseudo` (round 489, same 2.6.0 compiler) says a `sw` slot read
// back with `lhu` in the SAME slot is ONE spilled SImode local used as a u16 rvalue - so retail's rowX IS word-typed and the
// u16 body above is the wrong direction (its `sh`/`sh` cannot be retail). The s32 body's +2 instructions are therefore the
// real residual to attack: with a word local the value gets HOISTED into a register and truncated per iteration
// (`lw 0x28(sp)` + `andi 0xffff`) where retail reloads it with `lhu`; the fix is to keep that value in memory, i.e. raise
// loop register pressure elsewhere, not to go back to u16.
/*
void func_801D8EA4(u_char arg0, u_char arg1, u_char arg2, u_char arg3) {
    s32 rowCount;
    u16 rowX;
    s32 rowTableOfs;
    RECT rect;
    u8* pWeaponIds;
    u8* pExtraIds;
    u8* pAccessoryIds;
    u8* pExtraId;
    u8* pHeap;
    u16 palette;
    u_char loadImage;
    s32 i;

    rowCount = MENU_EQUIPMENT_ROW_COUNT;
    rowX = 0xD0;
    rowTableOfs = 0;
    pWeaponIds = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].weaponId;
    pExtraIds = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].extraWeaponIds;
    pAccessoryIds = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].accessorySlots;
    if (arg1 != 0) {
        rowCount = MENU_EQUIPMENT_ROW_COUNT - 1;
        rowX = 0x28;
        rowTableOfs = 9;
        if (arg1 == 1) {
            rowTableOfs = 5;
        }
        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->builtRows[MENU_EQUIPMENT_ROW_COUNT - 1] = 0;
    }
    if (arg3 != 0) {
        pWeaponIds = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].weaponId;
        pExtraIds = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].extraWeaponIds;
        pAccessoryIds = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].accessorySlots;
    }
    if (arg2 != 0) {
        pWeaponIds = ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->weaponIds;
        pExtraIds = ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->extraWeaponIds;
        pAccessoryIds = ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->accessoryIds;
    }
    pHeap = HeapAlloc(0x3F6, 0);
    for (i = 0, pExtraId = pExtraIds; i < rowCount; i++) {
        switch (i) {
        case 0:
            if (arg1 != 2) {
                if (arg3 == 0) {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[0].width = SystemRenderStringEntry(GetWeaponName(pWeaponIds[0]), pHeap, 0x24, 0);
                } else {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[0].width = SystemRenderStringEntry(GetGearWeaponName(pWeaponIds[0]), pHeap, 0x24, 0);
                }
            } else if (arg3 == 0) {
                ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[0].width = SystemRenderStringEntry(GetWeaponName(pExtraIds[0]), pHeap, 0x24, 0);
            } else {
                ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[0].width = SystemRenderStringEntry(GetGearWeaponName(pExtraIds[0]), pHeap, 0x24, 0);
            }
            break;
        case 1:
        case 2:
        case 3:
        case MENU_EQUIPMENT_ROW_COUNT - 1:
            // The character panel leaves its fifth row empty on the character screen.
            if (i != MENU_EQUIPMENT_ROW_COUNT - 1 || arg3 != 0) {
            if (arg1 < 2) {
                if (arg3 == 0) {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetAccessoryName(pAccessoryIds[i - 1]), pHeap, 0x24, i % 2);
                } else if (arg1 == 0) {
                    if (i == 1) {
                        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearWeaponName(pWeaponIds[3]), pHeap, 0x24, 1);
                    } else {
                        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearAccessoryName(pAccessoryIds[i - 2]), pHeap, 0x24, i % 2);
                    }
                } else {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearAccessoryName(pAccessoryIds[i - 1]), pHeap, 0x24, i % 2);
                }
            } else if (arg3 == 0) {
                ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetWeaponName(*pExtraId), pHeap, 0x24, i % 2);
            } else {
                ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearWeaponName(*pExtraId), pHeap, 0x24, i % 2);
            }
        }
        }
        if (i & 1) {
            loadImage = 1;
        } else if (arg3 == 0) {
            loadImage = 0;
        } else if (arg1 == 0 && i == MENU_EQUIPMENT_ROW_COUNT - 1) {
            loadImage = 1;
        }
        if (loadImage != 0) {
            rect.x = 0x140 + ((i / 2) & 1) * 0x20;
            rect.y = 0x27 + (i / 4) * FONT_LETTER_HEIGHT;
            rect.w = 0x28;
            rect.h = FONT_LETTER_HEIGHT;
            LoadImage(&rect, pHeap);
            DrawSync(0);
        }
        MenuSetStringPrimitives(&((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i], i, 0xC, 0);
        if (i == MENU_EQUIPMENT_ROW_COUNT - 1 && arg3 == 0) {
            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].polys[g_Menu->renderContext].tpage = GetTPage(0, 0, 0x180, 0);
            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].polys[g_Menu->renderContext].clut =
                ((g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId + 0xB) & 1) ? g_SystemPalette2 : g_SystemPalette1;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->u0 = D_801EA584[arg0] * 4;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->v0 = g_MenuGlyphSjisTable[arg0 * 4];
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->u1 = D_801EA584[arg0] * 4 + 0x60;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->v1 = g_MenuGlyphSjisTable[arg0 * 4];
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->u2 = D_801EA584[arg0] * 4;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->v2 = g_MenuGlyphSjisTable[arg0 * 4] + FONT_LETTER_HEIGHT;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->u3 = D_801EA584[arg0] * 4 + 0x60;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->v3 = g_MenuGlyphSjisTable[arg0 * 4] + FONT_LETTER_HEIGHT;
            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = 0x60;
        }
        MenuSetQuadVertices(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].vertices, rowX,
                            D_801E9D88[i + rowTableOfs][0],
                            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width, FONT_LETTER_HEIGHT);
        pExtraId++;
        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->builtRows[i] = 1;
    }
    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->renderContext = g_Menu->renderContext;
    g_Menu->pManager->shouldRenderPanel[1] = 1;
    HeapFree(pHeap);
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc8", func_801D8EA4);














// Steps the character cursor one slot in `direction` (0 down, 1 up) and returns
// the first slot it lands on that `gearScreen` selects: an assigned character
// (currentCharacterIDs) or a live gear screen (isGearScreenActive).
s32 MenuStepPartySlot(s32 slot, u_char direction, u_char gearScreen) {
    switch (direction) {
    case 0:
        while (1) {
            if (++slot >= MENU_CHARACTER_SLOT_COUNT) {
                slot = 0;
            }
            if (gearScreen == 0) {
                if (g_Menu->pManager->currentCharacterIDs[slot] != CHARACTER_ID_NONE) {
                    break;
                }
            } else if (g_Menu->pManager->isGearScreenActive[slot] != 0) {
                break;
            }
        }
        break;
    case 1:
        while (1) {
            if (--slot < 0) {
                slot = MENU_CHARACTER_SLOT_COUNT - 1;
            }
            if (gearScreen == 0) {
                if (g_Menu->pManager->currentCharacterIDs[slot] != CHARACTER_ID_NONE) {
                    break;
                }
            } else if (g_Menu->pManager->isGearScreenActive[slot] != 0) {
                break;
            }
        }
        break;
    }
    return slot;
}



s32 MenuRunSoundModeMenu(void) {
    u_char quit = 1;
    u_char firstPass = 1;
    u_char accepted = 0;
    s32 choice;

    do {
        MenuRenderFrame();
        if (firstPass != 0) {
            MenuLoadStringsFromIds(MENU_SOUND_MODE_STRING_COUNT, g_Menu->unk1BE0, g_MenuSoundModeStringIds, g_Menu->pManager->shouldRenderStrings1BE0);
            func_801E86C8(0);
            g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
            switch (SoundGetVolumeMode()) {
            case 0:
                choice = 0;
                break;
            case 1:
                choice = 2;
                break;
            case 2:
                choice = 1;
                break;
            }
            g_Menu->subMenuChoice = choice;
            firstPass = 0;
        }
        if (g_Menu->subMenuChoice != g_Menu->subMenuPrevChoice) {
            MenuSetRowQuadVertices(6, g_Menu->unk1BE0, g_MenuNameTextureX, g_MenuSubMenuRowXOffsets, g_Menu->pManager->shouldRenderStrings1BE0,
                          g_Menu->subMenuChoice, 7, 0);
            MenuSetSubMenuChoicePrims(0);
            g_Menu->subMenuPrevChoice = g_Menu->subMenuChoice;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            accepted = 1;
        case MENU_INPUT_BACK:
            quit = 0;
            break;
        case MENU_INPUT_DOWN:
            if (g_Menu->subMenuChoice != 0) {
                g_Menu->subMenuChoice--;
            } else {
                g_Menu->subMenuChoice = g_Menu->subMenuNumChoices - 1;
            }
            break;
        case MENU_INPUT_UP:
            if (++g_Menu->subMenuChoice >= g_Menu->subMenuNumChoices) {
                g_Menu->subMenuChoice = 0;
            }
            break;
        }
    } while (quit != 0);
    if (accepted != 0) {
        switch (g_Menu->subMenuChoice) {
        case 0:
            choice = 0;
            break;
        case 1:
            choice = 2;
            break;
        case 2:
            choice = 1;
            break;
        }
        SoundSetVolumeMode(choice);
    }
    MenuClearBytes(MENU_SOUND_MODE_STRING_COUNT, g_Menu->pManager->shouldRenderStrings1BE0);
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    return 1;
}

void MenuOpenCardEvents(void) {
    MenuCloseCardEvents();
    Vsync(0);
    InitCARD(1);
    StartCARD();
    _bu_init();
    DrawSync(0);
    Vsync(0);
    EnterCriticalSection();
    g_Menu->menuUnk2->cardEvents[0] = OpenEvent(SwCARD, EvSpIOE, EvMdNOINTR, NULL);
    g_Menu->menuUnk2->cardEvents[1] = OpenEvent(SwCARD, EvSpERROR, EvMdNOINTR, NULL);
    g_Menu->menuUnk2->cardEvents[2] = OpenEvent(SwCARD, EvSpTIMOUT, EvMdNOINTR, NULL);
    g_Menu->menuUnk2->cardEvents[3] = OpenEvent(SwCARD, EvSpNEW, EvMdNOINTR, NULL);
    EnableEvent(g_Menu->menuUnk2->cardEvents[0]);
    EnableEvent(g_Menu->menuUnk2->cardEvents[1]);
    EnableEvent(g_Menu->menuUnk2->cardEvents[2]);
    EnableEvent(g_Menu->menuUnk2->cardEvents[3]);
    ExitCriticalSection();
}
