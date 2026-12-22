#include "common.h"

#include "system/menu.h"
#include "main/game.h"

// Percentage at or above which a dressing-room row gets its stat-value bar drawn.
#define MENU_STAT_PERCENT_BAR_MIN 50

// Limits MenuComputeCharacterStats puts on the dressing room's stat values.
#define MENU_STAT_MAX 250
#define MENU_STAT_PERCENT_MAX 99 // hit and evade
#define MENU_STAT_AGILITY_MAX 20
#define MENU_STAT_AGILITY_CAPPED 16 // what agility above the maximum is set to

// Dressing-room rows: one per stat the room shows, each with its own MenuString and
// stat-value bar.
#define MENU_DRESSING_ROOM_ROW_COUNT 13
// Digit slots in one row's g_MenuRowDigitTextureIds entry; MENU_DIGIT_NONE means
// the slot is empty.
#define MENU_DRESSING_ROOM_DIGIT_COUNT 5

// Glyph code drawn where a digit is absent.
#define MENU_GLYPH_BLANK 0xC3

// Glyph code of the digit 0; a digit's glyph code is the digit value plus this.
#define MENU_GLYPH_DIGIT_BASE 0x10

// MenuShopAccessory.statFlags bits, tested through the halfword at 0xC so that the
// effectAmount byte sits in the same load: one bit per stat the accessory's
// effectAmount is added to. The 0x4000 bit adds to defenseFromEquipment, the 0x100
// bit to defenseFromAccessories.
#define MENU_ACCESSORY_STAT_ATTACK 0x8000
#define MENU_ACCESSORY_STAT_DEFENSE 0x4000
#define MENU_ACCESSORY_STAT_AGILITY 0x2000
#define MENU_ACCESSORY_STAT_ETHER 0x1000
#define MENU_ACCESSORY_STAT_ETHER_DEFENSE 0x800
#define MENU_ACCESSORY_STAT_HIT_PERCENT 0x400
#define MENU_ACCESSORY_STAT_EVADE_PERCENT 0x200
#define MENU_ACCESSORY_STAT_DEFENSE_FLAT 0x100


extern u8 g_MenuUnk17E0StringIds[];
extern u8 g_MenuUnk18E0StringIdSets[];
extern u8 g_GearPilotIds[];
extern u8 D_801E9811;
extern u8 g_MenuPanelRowXOffsets[];
extern u8 D_801EA56E[];
extern u32 g_MenuGearStringIdTable[];
extern u8 g_FieldPlayerWalkmeshMaterial;
extern u8 g_MenuRowDigitTextureIds[];

void MenuLoadStringsFromIds(u8, void*, u8*, void*);
u32 MenuAndBitMaskMsbFirst(u32, u8);
u8* GetStringEntryFromBank(s32, s32);
void MenuSetStringTexturePrims(MenuString*, u8, s32, s32);
void MenuBuildDressingRoomRowPrims(u8, u8, u8*, u32);
void MenuApplyGearFrame(MenuDressingRoom*, u8);
void MenuApplyGearArmor(MenuDressingRoom*, u8);
void MenuApplyGearEngine(MenuDressingRoom*, u8);
void MenuApplyGearAccessories(MenuDressingRoom*, u8);
void MenuApplyGearWeapons(MenuDressingRoom*, u8);
void MenuLoadResourceSet(u8);
void MenuFreeShoulderButtonUi(void);
void MenuFreeWindow(u8);
void MenuRenderFrame(void);
void MenuClearBytes(u8, u8*);
void MenuLoadSubMenuChoiceStrings(u8);
void MenuCreateShoulderButtonUi(u8, u8);
void func_801E05D0(u8, u8, u8);
void MenuShutdown(void);
void MenuFreeUnk430Panel(u8);
void MenuFreeUnk42CPanel(void);
void MenuFreeCharacterSpriteRecords(void);
void MenuFreeUnk35CPanel(void);
void MenuClearSubMenuChoiceFlags(void);
void MenuPlaySoundEffect(u8);
s32 func_8002675C(MenuResourceDirectory*, u32, POLY_FT4*, s32, s32, s32, s32);
void SystemDecodeGlyphCodesN(u16*, u8*, int);
s32 SystemRenderStringEntry(u8*, void*, s32, s32);
void MenuSetStringPrimitives(MenuString*, s32, s32, s32);
s32 MenuStepPartySlot(s32, u8, u8);
void MenuInitializeUnk438Panel(void);
void MenuBuildDressingRoomRows(u8);
void MenuSetRowQuadVertices(s32, void*, void*, void*, void*, u8, u8, u8);
void MenuCreateWindow(u_char, u_char, u_char, u_char, u16, u_char, u_char, u32, u_char);
void MenuApplyEquippedItemBonuses(MenuDressingRoom*, u8);
void MenuComputeCharacterStats(MenuDressingRoom*, u8);
void MenuSetSubMenuChoiceStringVertices(void);
void MenuTweenCharacterWindows(s32, s32);
void func_801D8EA4(u8, u8, u8, u8);
void func_801DDF24(u8, u8, u_short);
void func_801E86C8(u8);
void MenuStartOpenAnimation(void);
void MenuResetSelectionCursorFlags(void);
void MenuMovePointerCursor(s32, u8);
void MenuUpdateDressingRoomTotals(u_char);
void MenuSetGearWindowQuads(s32, u8, u8);
void MenuDrawStatTable(u8, u8, u8, u8);
void MenuDrawGearScreen(u_char, u_char);
void MenuSetSubMenuChoicePrims(u8);

int MenuInitializeUnk35CPanel(u8 arg0, u8 arg1) {
    g_Menu->unk35C = HeapAlloc(0x32F4, 0);
    bzero(g_Menu->unk35C, 0x32F4);
    g_Menu->pEquipmentPanel = HeapAlloc(0x2AC, 0);
    bzero(g_Menu->pEquipmentPanel, 0x2AC);
    MenuLoadResourceSet(3);
    func_801E05D0(arg0, arg1, 0);
    MenuLoadResourceSet(3 | MENU_PANEL_FREE_OFFSET);
    return 1;
}
void MenuInitializeUnk438Panel(void) {
    MenuManager* pManager;
    int i;
    /* One variable for both the count and the inner POLY_G4 index below: it has
       to stay live across MenuCreateShoulderButtonUi so that it lands in a call-saved
       register, which is where retail keeps it. */
    int count;

    g_Menu->unk438 = HeapAlloc(0x25C0, 0);
    bzero(g_Menu->unk438, 0x25C0);
    MenuLoadResourceSet(4);
    MenuLoadStringsFromIds(2, g_Menu->unk17E0, g_MenuUnk17E0StringIds, g_Menu->pManager->shouldRenderStrings17E0);
    MenuSetRowQuadVertices(2, g_Menu->unk17E0, g_MenuUnk17E0StringIds, g_MenuPanelRowXOffsets, g_Menu->pManager->shouldRenderStrings17E0, 0, 0, 4);
    MenuCreateWindow(2, 0x44, 0xA, 0xE4, 0xC4, 0, 1, 4, 0);
    g_Menu->pManager->playTimeDigitsActive = 0;
    g_Menu->pManager->shouldRenderWindow[1] = 0;
    pManager = g_Menu->pManager;
    i = 0;
    count = 0;
    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE && (u8)(pManager->currentCharacterIDs[i] - 7) >= 2) {
            count++;
        }
    }
    if (count >= 2) {
        MenuCreateShoulderButtonUi(3, 0);
    } else {
        g_Menu->pManager->shoulderButtonUiActive = 0;
    }
    for (i = 0; i < MENU_DRESSING_ROOM_ROW_COUNT; i++) {
        for (count = 0; count < 2; count++) {
            /* (i * 0x48 + 0x21D0) must stay grouped for retail's address build:
               retail increments the pre-scaled i and count indices and folds
               0x21D0 into the store displacement. Spelling this as
               ((MenuDressingRoomRowBlock*)g_Menu->unk438)->bars[i][count] is
               91.63% (864 bytes), because gcc then forms (i * 2 + count) * 0x24. */
            SetPolyG4((POLY_G4*)((u8*)g_Menu->unk438 + (i * 0x48 + 0x21D0) + count * 0x24));
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->r0 = 0;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->g0 = 0xFF;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->b0 = 0;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->r1 = 0;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->g1 = 0xFF;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->b1 = 0;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->r2 = 0;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->g2 = 0;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->b2 = 0;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->r3 = 0;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->g3 = 0;
            ((POLY_G4*)((u8*)g_Menu->unk438 + i * 0x48 + count * 0x24 + 0x21D0))->b3 = 0;
        }
    }
}
void MenuFreeUnk438Panel(void) {
    MenuFreeShoulderButtonUi();
    g_Menu->pManager->shouldRenderPanel[3] = 0;
    MenuFreeWindow(2);
    MenuRenderFrame();
    MenuClearBytes(2, &g_Menu->pManager->shouldRenderPanel[4]);
    MenuLoadResourceSet(4 | MENU_PANEL_FREE_OFFSET);
    HeapFree(g_Menu->unk438);
}
// objdiff 99.13% / 300 bytes / 75 insns = retail's exact size (round 628 rewrite; the
// old park was 81.47% at 296 bytes, i.e. one instruction SHORT, so it could never
// link). The residual is now a pure register swap: retail keeps the loop counter i in
// $t1 and the weight pointer in $t2, this body the reverse (18 differing lines, every
// other instruction, the frame and the call-free register set exact).
// What closed 81.47 -> 99.13, each measured with diff_func.sh:
// 1. THE LOOP MUST BE A BACKWARD GOTO, not a for/while: retail rebuilds
//    pTable + charId*0x110 and index*0xE inside the loop and hoists only the pTable
//    LOAD, i.e. loop.c never ran on it (see the levers entry on this function). With
//    `row:` + `if (i < 7) goto row;` the rebuild appears, the size reaches retail's
//    300 (the for-loop body is 296), but the two address chains come out in the wrong
//    order and the base lands in the second addu operand: 79.13.
// 2. pCharTable = (u16*)((u8*)pTable + charId * 0x110); as its OWN statement inside
//    the loop, then value = *(u16*)((u8*)pCharTable + row * 0xE + iByte): the charId
//    chain is emitted first and the base-first addu comes out right (88.07 -> 95.47).
//    Folding it back into one expression (byte-pointer or u16-pointer spelling) is
//    byte-identical to each other and 88.07.
// 3. iByte = i * 2; as its own statement above pCharTable puts the scale at the loop
//    top where retail has it (sll a0,t1,1 before the chains): 95.47 -> 99.13. The
//    permuter found this one from the 95.47 body (base 330 -> 80).
// 4. u32 charId (not u8) and u32 row = index (not u8 index used directly) remove two
//    andi's: with u8 charId gcc emits andi on every use of charId in the loop, and
//    with `u8 row` the index mask stays inside the loop instead of the preheader's
//    andi a1,a1,0xff, which is 4 bytes long at retail's size.
// Measured dead on this body, all 300 bytes: `weight = *pWeight++;` at the loop top
// (sched2 hoists the weight load above both chains, 93.67), every local-declaration
// order permutation (byte-identical), and a second permuter run from the 99.13 body
// (PERMUTER_NONE, base=65 best=65, 1242 iterations), so the i/t1-pWeight/t2 tie is
// not reachable from source by spelling or by the permuter.
// objdiff 99.13% (round 632 re-measured from this body: 300 bytes / 75 insns = retail's
// exact size, 18 differing lines = 9 instructions, every one a register name or the
// final addu's operand order).
// Round 632 read the -dl/-da/-dg dumps this note had left UNREAD. They close the pair by
// arithmetic: 12 allocnos, processing order 84 85 129 77 73 78 76 80 75 71 79 81,
// dispositions 71 in 3  73 in 5  75 in 10  76 in 8  77 in 6  78 in 7  79 in 5  80 in 9
// 81 in 11. The loop counter i is pseudo 75 'used 5 times across 54 insns' (2*5/54 =
// 0.185) and pWeight is pseudo 80 'used 4 times across 38 insns; pointer' (2*4/38 =
// 0.21), so pWeight is processed two places earlier and takes $t1 where retail keeps it
// in $t2. The flip needs i at 6 refs (one extra instruction, i.e. 304 bytes) or a live
// range of 47 insns or less, or pWeight live for 44 insns or more; all three are pinned
// by retail's own instruction stream, which is why two permuter runs came back flat -
// read this as a closed allocno pair, not a missing spelling.
// The final addu's operand order is a SECOND allocator tie, not source order: `value =
// *(u16*)(iByte + ((u8*)pCharTable + row * 0xE));` compiles byte-identically to the
// shipped body (verified from cc1 directly, no diff run spent), because local-alloc ties
// the add's result to the sum temp through the commutative constraint and prints `addu
// v0,v0,a0` against retail's `addu a0,a0,v0`.
// Measured and reverted this round: a one-iteration `do { ... } while (0);` around the
// loop body DOES flip i/pWeight into retail's $t1/$t2, but it rotates total and charId
// the other way ($a3/$t0 to $t0/$a3, which is the lbu plus both charId*0x110 chains and
// the two total adds) for 9 -> 16 differing instructions. Moving `i = 0;` down below the
// pWeight init leaves i in $t2 and moves the `move t1,zero` out of retail's prologue
// position, so neither is a keep.
// Recipe for the dumps: cpp the unit with -DSKIP_ASM into build/, then
// tools/gcc-2.6.0-psx/cc1 with the unit's cc_flags plus -O2 -G8 -da -dl -dg; the dumps
// land beside the object as <input>.greg/.lreg.
// Round 640 (redo lane): re-measured LIVE - 99.13%, 300 bytes / 75 insns, 18 differing
// lines, so this note is accurate and not stale. New negatives, every one a full-scoring
// diff run: the giv spelling `weight = g_GameState.characters[charId].statWeights[i]`
// (no pWeight local at all) lets loop.c run and strength-reduces the whole loop,
// 71.25% / 304 bytes / 76 insns; an EMPTY `do { } while (0);` after `iByte = i * 2;` is
// BYTE-IDENTICAL to the parked body (99.13), and one wrapping only the if-chain rotates
// the weight/value loads too, 97.67 / 54 lines. So the latch split recorded above (98.93,
// i/pWeight right, total/charId rotated the other way) is the only block boundary that
// moves the hand-out, and it trades one closed pair for another. gcc-2.7.2 and
// 2.7.2-cdk both reject this unit's own .i (try_flags.sh: compile-failed on both), so the
// 2.6.0 preset is pinned by compilability, not by a scoring contest.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc10", func_801E1418);
#else
u32 func_801E1418(u8 slot, u8 index) {
    int i;
    u32 total;
    u32 count;
    u32 charId;
    u32 row;
    u16* pWeight;
    u16* pTable;
    u16* pCharTable;
    u32 iByte;
    u32 weight;
    u32 value;
    u32 pct;

    total = 0;
    if (index >= 7 && (g_GameState.unk22B6 & 0x4000) == 0) {
        return 0;
    }
    i = 0;
    count = 0;
    row = index;
    charId = g_Menu->pManager->currentCharacterIDs[slot];
    pWeight = g_GameState.characters[charId].statWeights;
    pTable = *(u16**)((u8*)g_Menu->unk438 + 0x2578);
row:
    iByte = i * 2;
    pCharTable = (u16*)((u8*)pTable + charId * 0x110);
    value = *(u16*)((u8*)pCharTable + row * 0xE + iByte);
    weight = *pWeight;
    if (weight != 0) {
        if (value != 0) {
            if (value == 0xFFFF) {
                count++;
            } else {
                pct = weight * 100 / value;
                if (pct >= 100) {
                    total += 100;
                } else {
                    total += pct;
                }
                count++;
            }
        }
    } else if (value != 0) {
        count++;
    }
    i++;
    pWeight++;
    if (i < 7) {
        goto row;
    }
    if (count == 0) {
        return 0;
    }
    return total / count;
}
#endif







// The 0x25C0-byte block g_Menu->unk438 points at, as far as this unit reaches:
// one record per dressing-room row (13 of them), each with the MenuString for its
// number and the digit prims the number is built from, then the per-row state
// bytes and the stat-table pointer MenuComputeCharacterStats reads.

// One equipment slot record of pDressingRoom->pCharacterSlots[], as far as this
// unit reaches (misc9 walks the same records at a 0x28 stride).
typedef struct {
    /* 0x00 */ u8 unk0[0x11];
    /* 0x11 */ u8 unk11; // multiplies the wearer's ether into the slot's hp bonus
    /* 0x12 */ u8 unk12[0x16];
} MenuEquipmentSlot; // Size: 0x28

typedef struct {
    /* 0x0000 */ MenuString slotStrings[MENU_DRESSING_ROOM_ROW_COUNT]; // polys[]: the row's leading character, one per render context
    /* 0x0680 */ MenuString numberStrings[MENU_DRESSING_ROOM_ROW_COUNT]; // polys[]: the number's quad, one per render context
    /* 0x0D00 */ MenuString unk0D00;
    /* 0x0D80 */ POLY_FT4 digitPrims[MENU_DRESSING_ROOM_ROW_COUNT][5][2]; // per digit: one prim per render context
    /* 0x21D0 */ POLY_G4 bars[MENU_DRESSING_ROOM_ROW_COUNT][2];
    /* 0x2578 */ u16* pStatTable; // stat values per character and row, see func_801E1418
    /* 0x257C */ u8 digitPrimCount[MENU_DRESSING_ROOM_ROW_COUNT]; // digit prims used so far in digitPrims[]
    /* 0x2589 */ u8 rowRenderContext[MENU_DRESSING_ROOM_ROW_COUNT]; // render context the row's digit prims were built with
    /* 0x2596 */ u8 shouldRender[MENU_DRESSING_ROOM_ROW_COUNT];
    /* 0x25A3 */ u8 hasBar[MENU_DRESSING_ROOM_ROW_COUNT];
    /* 0x25B0 */ u8 barPrimIndex[MENU_DRESSING_ROOM_ROW_COUNT]; // which of the row's bars to add
    /* 0x25BD */ u8 unk25BD[3];
} MenuDressingRoomRowBlock; // Size: 0x25C0

void MenuBuildDressingRoomRowPrims(u8 slot, u8 mode, u8* pWorkspace, u32 value) {
    u8 digitCodes[8];
    u8 text[8];
    RECT rect;
    u8 texId;
    s32 i;
    u32 tens;

    digitCodes[5] = 0;
    digitCodes[3] = 0;
    digitCodes[1] = 0;
    switch (mode) {
    case 1:
        for (i = 0; i < MENU_DRESSING_ROOM_DIGIT_COUNT; i++) {
            texId = g_MenuRowDigitTextureIds[slot * MENU_DRESSING_ROOM_DIGIT_COUNT + i];
            if (texId != MENU_DIGIT_NONE) {
                ((MenuDressingRoomRowBlock*)g_Menu->unk438)->digitPrimCount[slot] +=
                    func_8002675C(g_Menu->resources, texId,
                        &((MenuDressingRoomRowBlock*)g_Menu->unk438)
                             ->digitPrims[slot][((MenuDressingRoomRowBlock*)g_Menu->unk438)->digitPrimCount[slot]][0],
                        g_Menu->renderContext, 0xD4 + i * 0x10, slot * FONT_LETTER_HEIGHT + 0x1F, 0x1000);
            }
        }
        ((MenuDressingRoomRowBlock*)g_Menu->unk438)->rowRenderContext[slot] = *(u8*)&g_Menu->renderContext;
        break;
    case 2:
        if (value / 100 != 0) {
            digitCodes[0] = 0x11;
            value -= 100;
        } else {
            digitCodes[0] = MENU_GLYPH_BLANK;
        }
        tens = value / 10;
        if (tens != 0 || digitCodes[0] != 0) {
            digitCodes[2] = tens + MENU_GLYPH_DIGIT_BASE;
            digitCodes[4] = value % 10 + MENU_GLYPH_DIGIT_BASE;
        } else {
            digitCodes[2] = MENU_GLYPH_BLANK;
            digitCodes[4] = MENU_GLYPH_BLANK;
        }
        SystemDecodeGlyphCodesN((u16*)digitCodes, text, 3);
        ((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].width =
            SystemRenderStringEntry(text, pWorkspace, 0x24, 1);
        rect.x = 0x180 + (slot & 1) * 0x18;
        rect.y = 0x80 + (slot / 2) * FONT_LETTER_HEIGHT;
        rect.w = 0x28;
        rect.h = FONT_LETTER_HEIGHT;
        LoadImage(&rect, (u_long*)pWorkspace);
        DrawSync(0);
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].polys + g_Menu->renderContext)->x0 = 0x10A;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].polys + g_Menu->renderContext)->y0 = slot * FONT_LETTER_HEIGHT + 0x1F;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].polys + g_Menu->renderContext)->x1 =
            0x10A + ((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].width;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].polys + g_Menu->renderContext)->y1 = slot * FONT_LETTER_HEIGHT + 0x1F;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].polys + g_Menu->renderContext)->x2 = 0x10A;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].polys + g_Menu->renderContext)->y2 = slot * FONT_LETTER_HEIGHT + 0x2C;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].polys + g_Menu->renderContext)->x3 =
            0x10A + ((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].width;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot].polys + g_Menu->renderContext)->y3 = slot * FONT_LETTER_HEIGHT + 0x2C;
        /* The value becomes the bar's width in pixels (54 at 100). */
        value = (5400 * value) / 10000;
        MenuSetStringPrimitives(&((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[slot], slot, 0x80, 0x82);
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->bars[slot] + g_Menu->renderContext)->x0 = 0xD4;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->bars[slot] + g_Menu->renderContext)->y0 = slot * FONT_LETTER_HEIGHT + 0x23;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->bars[slot] + g_Menu->renderContext)->x1 = 0xD4 + value;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->bars[slot] + g_Menu->renderContext)->y1 = slot * FONT_LETTER_HEIGHT + 0x23;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->bars[slot] + g_Menu->renderContext)->x2 = 0xD4;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->bars[slot] + g_Menu->renderContext)->y2 = slot * FONT_LETTER_HEIGHT + 0x2B;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->bars[slot] + g_Menu->renderContext)->x3 = 0xD4 + value;
        (((MenuDressingRoomRowBlock*)g_Menu->unk438)->bars[slot] + g_Menu->renderContext)->y3 = slot * FONT_LETTER_HEIGHT + 0x2B;
        ((MenuDressingRoomRowBlock*)g_Menu->unk438)->barPrimIndex[slot] = *(u8*)&g_Menu->renderContext;
        ((MenuDressingRoomRowBlock*)g_Menu->unk438)->hasBar[slot] = 1;
        break;
    }
}








void MenuBuildDressingRoomRows(u8 slot) {
    RECT rect;
    u8 code[2];
    u8 text[8];
    u8* pWorkspace;
    u8 found;
    u8 mode;
    u8 draw;
    u16 hit;
    s32 top;
    u32 percent;
    s32 bottom;
    s32 i;
    u8 row;

    code[1] = 0;
    pWorkspace = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    i = 0;
    bottom = 0x2C;
    top = 0x1F;
    for (; i < MENU_DRESSING_ROOM_ROW_COUNT; i++) {
        ((MenuDressingRoomRowBlock*)g_Menu->unk438)->hasBar[i] = 0;
        row = i;
        hit = MenuAndBitMaskMsbFirst(
            g_GameState.conditionRows[g_Menu->pManager->currentCharacterIDs[slot]].commandMask, row);
        if (hit != 0) {
            draw = 1;
            mode = 1;
            found = 1;
        } else {
            percent = func_801E1418(slot, row);
            if (percent >= MENU_STAT_PERCENT_BAR_MIN) {
                draw = 1;
                mode = 2;
            } else {
                draw = 0;
                mode = 0;
            }
            /* After the inner if/else so that `found` only becomes live once `row`
               is dead: retail reuses $s0 for both. */
            found = 0;
        }
        if (draw != 0) {
            ((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings[i].width =
                SystemRenderStringEntry(GetStringEntryFromBank(g_Menu->pManager->currentCharacterIDs[slot], i),
                    pWorkspace, 0x24, 0);
            if (i < 7 && found != 0) {
                code[0] = ((u8*)g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[slot]])
                              [i * sizeof(MenuEquipmentSlot) + 0x12F] +
                    0x10;
            } else {
                code[0] = 0xF;
            }
            SystemDecodeGlyphCodesN((u16*)code, text, 1);
            ((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[i].width =
                SystemRenderStringEntry(text, pWorkspace, 0x24, 1);
            rect.x = 0x180 + (i & 1) * 0x18;
            rect.y = 0x80 + (i / 2) * FONT_LETTER_HEIGHT;
            rect.w = 0x28;
            rect.h = FONT_LETTER_HEIGHT;
            LoadImage(&rect, (u_long*)pWorkspace);
            DrawSync(0);
            MenuSetStringPrimitives(&((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings[i], i, 0x80, 0x81);
            MenuSetStringPrimitives(&((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[i], i, 0x80, 0x82);
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings + i)))->x0 = 0x5C;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings + i)))->y0 = top;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings + i)))->x1 =
                0x5C + ((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings[i].width;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings + i)))->y1 = top;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings + i)))->x2 = 0x5C;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings + i)))->y2 = bottom;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings + i)))->x3 =
                0x5C + ((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings[i].width;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings + i)))->y3 = bottom;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings + i)))->x0 = 0xC8;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings + i)))->y0 = top;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings + i)))->x1 =
                0xC8 + ((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[i].width;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings + i)))->y1 = top;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings + i)))->x2 = 0xC8;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings + i)))->y2 = bottom;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings + i)))->x3 =
                0xC8 + ((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings[i].width;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuDressingRoomRowBlock*)g_Menu->unk438)->numberStrings + i)))->y3 = bottom;
            ((MenuDressingRoomRowBlock*)g_Menu->unk438)->slotStrings[i].renderContext = *(u8*)&g_Menu->renderContext;
            ((MenuDressingRoomRowBlock*)g_Menu->unk438)->shouldRender[i] = 1;
        } else {
            ((MenuDressingRoomRowBlock*)g_Menu->unk438)->shouldRender[i] = 0;
        }
        ((MenuDressingRoomRowBlock*)g_Menu->unk438)->digitPrimCount[i] = 0;
        MenuBuildDressingRoomRowPrims(i, mode, pWorkspace, percent);
        bottom += FONT_LETTER_HEIGHT;
        top += FONT_LETTER_HEIGHT;
    }
    HeapFree(pWorkspace);
    MenuSetStringTexturePrims(&((MenuDressingRoomRowBlock*)g_Menu->unk438)->unk0D00, slot, 0, 2);
    g_Menu->pManager->shouldRenderPanel[3] = 1;
}





u8 MenuRunUnk438PanelLoop(u8 slot) {
    u8 active;
    u8 lastSlot;

    active = 1;
    lastSlot = 0xFF;
    if ((u8)(g_Menu->pManager->currentCharacterIDs[slot] - 7) < 2) {
        MenuPlaySoundEffect(MENU_SOUND_ERROR);
        return 1;
    }
    MenuInitializeUnk438Panel();
    do {
        MenuRenderFrame();
        if (slot != lastSlot) {
            MenuBuildDressingRoomRows(slot);
            lastSlot = slot;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_BACK:
            active = 0;
            break;
        case MENU_INPUT_NEXT:
            do {
                slot = MenuStepPartySlot(slot, 0, 0);
            } while ((u8)(g_Menu->pManager->currentCharacterIDs[slot] - 7) < 2);
            break;
        case MENU_INPUT_PREV:
            do {
                slot = MenuStepPartySlot(slot, 1, 0);
            } while ((u8)(g_Menu->pManager->currentCharacterIDs[slot] - 7) < 2);
            break;
        }
    } while (active != 0);
    MenuFreeUnk438Panel();
    return 1;
}


u8 MenuInitializeGearScreenBuffers(void) {
    u32 i;

    g_Menu->pGearWindowPrims = HeapAlloc(0x2AF0, 0);
    bzero(g_Menu->pGearWindowPrims, 0x2AF0);
    g_Menu->unk35C = HeapAlloc(0x32F4, 0);
    bzero(g_Menu->unk35C, 0x32F4);
    g_Menu->pEquipmentPanel = HeapAlloc(0x2AC, 0);
    bzero(g_Menu->pEquipmentPanel, 0x2AC);
    MenuLoadResourceSet(3);
    i = 0;
    while (1) {
        if (g_Menu->pManager->isGearScreenActive[i] != 0) {
            break;
        }
        i++;
    }
    MenuCreateShoulderButtonUi(0, 1);
    return i;
}
void MenuLoadUnk18E0Strings(u8 arg0) {
    MenuLoadStringsFromIds(6, g_Menu->unk18E0, g_MenuUnk18E0StringIdSets + arg0, g_Menu->pManager->shouldRenderStrings18E0);
}
void MenuFreeGearScreenBuffers(void) {
    HeapFree(g_Menu->pGearWindowPrims);
    HeapFree(g_Menu->unk35C);
    HeapFree(g_Menu->pEquipmentPanel);
    MenuLoadResourceSet(3 | MENU_PANEL_FREE_OFFSET);
}
/* PARKED 99.66% - 1812 bytes, retail's exact size; 453 instructions, the same
   instruction multiset. Re-measured round 457 and again round 470 (un-parked,
   whole diff read): still 99.66% / 1812 bytes / 453 insns, residual unchanged. The
   ONLY residual is the callee-saved mirror - retail keeps `s32 slot` in $s2 and
   `u8 lastSlot` in $s1 (andi $s2,$v0,0xFF after
   MenuInitializeGearScreenBuffers; ori $s1,$zero,0xF3 for lastSlot's init) and
   this body gets the exact mirror
   (slot $s1, lastSlot $s2). Every one of slot's and lastSlot's uses swaps; case
   order, the jump table, the delay slots, frame 0x48 and the whole save set
   agree. jtbl_801C518C vs .rodata is this unit's own rodata and is expected in
   diff_func.

   WHY NO SPELLING MOVES IT (see tools/rounds/levers.md,
   a-global-allocno-priority-is): gcc-2.6.0 global.c sorts allocnos by
   floor_log2(n_refs) * n_refs * 10000 * allocno_mode_size / live_length and
   hands the callee-saved registers out in ascending order along that list, so a
   mirrored pair is one whose two allocnos came out in the wrong order. Here the
   two are ~10x apart (slot SI, 22 refs -> 4*22; lastSlot QI, 11 refs -> 3*11,
   times size 4 vs 1, same live length), i.e. slot always wins. The ref count is
   fixed by the emitted code once cse has run, the mode size is fixed by retail's
   own andis, and the live length is the loop in both cases, so no C spelling of
   these 453 instructions can reverse the pair - and a spelling that changes the
   instructions cannot link.

   Round 457 read the quotients out of `-dl` instead of trusting the estimate
   above: slot is pseudo 75, "used 40 times across 290 insns" SI ->
   5*40*10000*4/290 = 2.76; lastSlot is pseudo 72, "used 15 times across 224
   insns; 1 bytes" -> 3*15*10000*1/224 = 0.20, a 13.7x gap. lastSlot would have
   to be live for at most 16 insns (it is live across the render call and the
   whole switch) and slot for 3982 (it is 290), so no spelling of these 453
   instructions reverses them - the same verdict as `a-global-allocno-priority-is`
   and `a-lreg-dump-gives-the`, now with the numbers in the note. That is why
   round 457 spent no fourth permuter run (three already returned base=145
   best=145 over 1304-2400 iterations each).

   The function takes NO parameters: its only caller (misc1 801C53D0) does jal
   with a nop delay slot and no $a0 setup, so slot is a LOCAL and retail reads it
   uninitialised at the entry call (addu $a0,$s2,$zero before anything writes
   $s2); as a parameter the body is 1808 bytes. Keep active = 1 before the entry
   call (retail's ori $s6,$zero,0x1 before the a0 copy) - that is what fixes the
   prologue save order (98.69 -> 99.66). MenuInitializeGearScreenBuffers returns
   u8 (retail's andi $s2,$v0,0xFF) and slot must stay s32 or cases 9/10 gain an
   andi. lastSlot must stay u8: retail narrows it twice (andi v0,s1,0xFF at the
   loop test, andi s0,s1,0xFF reused by MenuUpdateDressingRoomTotals and
   MenuDrawGearScreen); s32 lastSlot with explicit (u8) casts keeps those andis
   but measures 99.12% at 1804 bytes.

   Tried, one line each, no new best: every local declaration order (the tie is
   not sensitive to pseudo numbering); slot or lastSlot given the other width;
   s32 lastSlot with casts (99.12 / 1804); gcc-2.7.2-cdk (89.55), 2.7.2-psx
   (lower), gcc-2.6.0 -O3 (86.36), -G0 (does not compile); permuter 3 runs from
   the 98.69/98.48 bodies and this one (PERMUTER_NONE 543, 145 and, round 431,
   base 145 best 145 over 1304 iterations). Converting the switch owns
   jtbl_801C518C (the unit's first table), so this is not JTBL_LAYOUT.

   Round 470 re-checked the arithmetic from the other side before parking again:
   lastSlot would need a live range of <= 16 insns (it is loop-carried, 224) or
   slot at most 7 references (it is named by ~40 of the 453 instructions), so neither the
   refs, the mode size nor the live length is free once the instruction stream
   is retail's - and a basic-block boundary only moves live_length (see
   n-a-do-while-0-is-a-barrier), never by 13.7x.

   Round 483 (redo lane) closed the two axes the levers file leaves open for a
   quotient-"closed" pair, so a fifth round has nothing to re-try: (1) the block
   barrier of a-one-iteration-do-while-splits-the-block-and-flips-a-qiparam-pair
   does not reach a 13.7x gap - an empty `do { } while (0);` before the
   subMenuChoice test is optimized away with no line changing (99.66), the
   epilogue's three statements wrapped in one is byte-identical (99.66), and
   wrapping the render/if group before the switch, the only placement that keeps
   a label, costs 40 differing lines (99.38); (2) the allocno-COUNT knob of
   a-redundant-local-merged-away-re-ranks-the-whole-hand-out does not move it
   either - naming retail's `andi $s0` truncation as a `u8 drawSlot` used by both
   calls is coalesced and byte-identical (99.66). A fourth permuter run is
   base=145 best=145 over 1541 iterations in 241 s, the same score as the three
   earlier ones.

   Round 553 (redo lane) re-measured (99.66 / 1812 / 453, whole first diff read:
   every differing line is the s1/s2 swap or a switch label) and read the dumps
   again on this body, which CORRECTS the margin above: `allocno_size` is not in
   the sort (lever an-allocno-sorts-on-refs-times-log-refs-over-live-with-no-size-term,
   measured on this compiler), so the key is floor_log2(refs)*refs/live and the
   gap is 3.4x, not 13.7x: slot 5*40/290 = 0.690, lastSlot 3*15/224 = 0.201,
   stringSet 3*12/300 = 0.120, GearStringIdTable 2*7/606 = 0.023. The -dg
   dispositions `75 in 17  72 in 18  74 in 19  96 in 20  73 in 21  71 in 22
   209 in 23  91 in 30` are strictly monotone in that key, and $s0 goes to a
   block-local 82 from local-alloc, so the whole hand-out is explained by it and
   the mirror is a single inversion (retail swaps adjacent positions 8 and 9).
   Retail therefore needs lastSlot's live range under 65 insns (it is 224 and
   crosses 19 calls) or slot's refs at 15 or fewer (they are 40, and 31 - one
   floor_log2 step down - still reads 0.428 > 0.201); both are pinned by these
   453 instructions, so the pair stays closed, now with the right arithmetic.
   No fifth permuter run: the body is byte-identical to the one round 483 ran it
   on (base=145 best=145 four times over).

   ROUND 602 (redo lane) proved the priority formula from the dump's own output and
   then ran the fifth permuter anyway. -dg lists this function's 16 candidates as
   `208 244 273 113 207 262 148 75 72 74 96 73 71 209 91 90`, which is
   floor_log2(refs) times refs over live_length, descending, exactly: 208 12/9,
   244 12/9, 273 6/4, 113 12/13, 207 12/18, 262 6/6, 148 6/9, 75 = 5x40/290 = 0.690,
   72 = 3x15/224 = 0.201, 74 = 3x12/300 = 0.120, 96 = 3x13/604 = 0.0646, 73 = 0.0329,
   71 = 0.0322, 209 = 0.0233, 91 = 0.0231, 90 = 0.0164. The size term is absent, and
   the dump proves it directly: 96 is SI with 13 refs over 604 insns and lands BELOW
   74, QI with 12 over 300, where a x4 on the SI mode would put 96 at 0.258 - above
   both 72 and 74. So the margin really is 0.690 against 0.201, and exchanging the
   pair needs lastSlot at 32 references (it has 15) or a live_length under 65 insns
   (it is 224 and it is the loop), or slot at 15 references (it has 40) or a live
   length over 995 (the function is 453 instructions, about 700 RTL insns). All four
   are pinned by retail's own instruction stream, so the pair is closed on arithmetic
   rather than on a missing spelling. Fifth permuter run, same body as rounds
   483/546: PERMUTER_NONE base=145 best=145, 1067 iterations in 181 s. Re-measured
   un-parked first: 99.66 percent, 1812 bytes, 453 insns.

   ROUND 637 (redo lane) re-measured un-parked (99.66 percent, 1812 bytes, 453 insns,
   whole first diff read) and checked the mirror claim mechanically: swapping s1
   against s2 across the diff's two sides leaves every line equal apart from the
   switch labels and the jtbl/.rodata reloc, so this body really is retail's
   instruction stream. Then closed the one lever the earlier rounds left untested
   here, round 612's non-GTE switch-case barrier: a one-iteration `do { } while (0);`
   around the ten-statement cluster that ends case 4 (shouldRenderStrings18E0[4] = 1
   down to the MenuCreateShoulderButtonUi(0, 1) call) is byte-identical at 99.66,
   because that group is straight-line and has no branch to keep the label - the
   same reason the epilogue wrap above was dead. Sixth permuter run on the same body
   (3 min, -j 2): PERMUTER_NONE base=145 best=145, 1154 iterations in 181 s. Treat
   the pair as closed for good: the 453 emitted instructions pin both refs and both
   live lengths, the hand-out here is monotone in floor_log2(refs)*refs/live over
   sixteen allocnos with the dispositions as one ordered pass down $s1..$s7, and
   retail's single adjacent inversion has no source handle left to turn.
*/
// ROUND 659 (redo lane) re-measured this exact body un-parked: 99.66 percent, 1812 bytes,
//    retail's 453 instructions, whole first diff read - every differing line is the s1/s2
//    mirror, a switch label or jtbl_801C518C vs .rodata, nothing else. Re-checked the two
//    thresholds against the -dg key of a-global-allocno-priority-is (slot 5*40/290 = 0.690,
//    lastSlot 3*15/224 = 0.201, a single adjacent inversion in an otherwise monotone 16-way
//    hand-out): lastSlot would need 32 refs (15) or a live range under 65 insns (224, and it
//    is the loop-carried value), slot 15 refs (40) or 995 insns of live range (the function is
//    453), and round 526's no-size key means widening lastSlot buys nothing. Nothing new
//    measured; seventh lane on this park. DO NOT RE-BRIEF.
// ROUND 679 (redo lane, eighth on this park) re-measured this exact body un-parked: 99.66
// percent, 1812 bytes, 453 insns = retail's count exactly (objdump of both objects: mine 453,
// expected 460 lines of which 7 are branch-target labels). The whole residual is the s1/s2
// mirror plus retail's .L names and jtbl_801C518C vs .rodata.
// Re-dumped -da -dg on this body: "16 regs to allocate: 208 244 273 113 207 262 148 75 72 74
// 96 73 71 209 91 90" with dispositions 75 in 17, 72 in 18, 74 in 19, 96 in 20, 73 in 21,
// 71 in 22, 209 in 23, 91 in 30, and 82 in 16 from local-alloc - 75 (slot) is handed out before
// 72 (lastSlot) and retail needs those two exchanged. gcc 2.6.0's -dg prints no per-allocno
// refs/live counts (only the ordered list and the conflict sets), so the 0.690/0.201 quotients
// above are arithmetic on the stream, as the note says.
// Flag screen re-run on this body: unit flags 99.66, 2.6.0 -O3 -G0 86.36, 2.6.0 -O1 -G8 80.48,
// so -O2 -G8 is the best and no -O/-G variant of 2.6.0 reaches 100 (2.7.2 91.96 and cdk 91.3
// were measured in round 418).
// No permuter run: this body is byte-identical to the one rounds 483/546/602/637 ran six times
// (base=145 best=145 every time, 797-1541 iterations). Treat as closed. DO NOT RE-BRIEF.
// ROUND 701 (redo lane, ninth on this park) re-measured un-parked: 99.66 percent, 1812 bytes,
// 453 insns. Re-proved the mirror claim mechanically rather than trusting a note: dump both objects with
// mips-linux-gnu-objdump, swap s1 and s2 in the compiled side, and the remaining 86 differing lines are
// 100 percent branch-target labels (retail .L801Exxxx vs func+0xNNN, same targets), the jtbl_801C518C vs
// .rodata reloc, and the prologue/epilogue save order - which is the same s1/s2 mirror showing up in the
// sw slots. So this C emits retail's exact 453-instruction stream and the one adjacent allocno pair is the
// only residual. Quotients unchanged and re-checked: slot 5*40/290 = 0.690, lastSlot 3*15/224 = 0.201, a
// 3.4x gap; lastSlot would need 32 refs (has 15) or a live range under 65 insns (it is 224, the
// loop-carried value's sum of live-block lengths), slot 15 refs (has 40) or live over 995 (the function is
// 453 insns), and retail's own stream pins both. Ran the six redo levers against it: block barrier
// (measured byte-identical in round 637, and the groups here are straight-line), loop.c invariant hoist
// (no symbol address is hoisted into a preheader here), constant definition site (no constant is the
// residual), shared-pseudo split (a truncated copy of slot before the inner switch is one extra
// instruction = 1816 bytes, and coalesced it is a no-op - the andi a0,s2,0xff sites are the callee's u8
// parameter, not a local), array-vs-scalar (the pair holds a loop index and a slot number, not an
// address), check_bin (the two bodies differ in register NUMBER, so no linker fold can make them equal).
// Types are right too: retail's andi v0,s1,0xff at the compare pins lastSlot QI and slot the wider type,
// exactly as the body declares them - a u8 slot would delete that andi. No permuter run: this is the same
// body rounds 483/546/602/637 permuted six times (base=145 best=145 every time).
// ROUND 721 (redo lane, tenth on this park): un-parked, whole first diff read - 99.66 percent,
// 1812 bytes = retail size, 453 insns; residual still ONLY the s1/s2 mirror plus .L/jtbl labels.
// lever.py "regalloc callee-saved swapped tie" adds nothing new (its two new members are equal-ref
// pairs and a tail-write-back case, neither of which is this pair: slot keeps 40 refs and lastSlot is
// loop-carried, so no 3.4x quotient move exists). Eighth permuter run on this body: PERMUTER_NONE
// base=145 best=145, 1165 iterations in 181 s - identical to rounds 431/483/546/602/637. CLOSED;
// do not re-brief without a different compiler.
// ROUND 772 (redo lane, eleventh on this park): un-parked and re-measured - 99.66 percent, 1812
// bytes = retail 1812 and 453 instructions, whole first diff read: every differing line is the
// s1/s2 mirror (retail lastSlot in $s1 where this body has it in $s2), retail s .L branch-target
// names, and jtbl_801C518C vs .rodata. Arithmetic re-derived from the -dg dumps quoted above (gcc
// 2.6.0 sorts on floor_log2(refs)*refs/live with no size term, proved by allocno 96 SI 13/604
// landing below 74 QI 12/300): slot 5*40/290 = 0.690 takes $s1 and lastSlot 3*15/224 = 0.201 takes
// $s2, and retail needs the two exchanged. The reachable set is empty in both directions: slot would
// need refs of 15 or fewer (it has 40, and 31 - one floor_log2 step - still reads 0.428) or a live
// range over 995 insns (the function is 453); lastSlot would need 40 refs (it has 15) or a live range
// under 65 insns (it is 224 and loop-carried). lever.py regalloc/callee-saved/swapped/tie re-read
// this round: its open members are an equal-ref window enumeration and authored-ref/symbol-address
// levers, none of which is a 3.4x gap. Ninth permuter run on this body (3 min, -j 2): PERMUTER_NONE
// base=145 best=145, 1249 iterations, identical to the eight before it (rounds 431-721 all
// base=145 best=145). Closed; re-brief only with a different compiler.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc10", func_801E23CC);
#else
u8 func_801E23CC(void) {
    u8 active;
    u8 lastSlot;
    u8 firstDraw;
    u8 stringSet;
    s32 slot;

    active = 1;
    slot = MenuStepPartySlot(slot, 0, 1);
    lastSlot = 0xF3;
    firstDraw = 1;
    g_Menu->subMenuChoice = 0;
    g_Menu->subMenuPrevChoice = 0xFF;
    slot = MenuInitializeGearScreenBuffers();
    while (active != 0) {
        MenuRenderFrame();
        if (slot != lastSlot) {
            lastSlot = slot;
            MenuUpdateDressingRoomTotals(lastSlot);
            MenuDrawGearScreen(lastSlot, 1);
            stringSet = (g_GameState.gearRide[slot] != 0) ? 6 : 0;
            MenuLoadUnk18E0Strings(stringSet);
            MenuSetRowQuadVertices(6, (u8*)g_Menu + 0x18E0, D_801EA56E, g_MenuGearStringIdTable, (u8*)g_Menu->pManager + 0x54, 4, 7, 6);
            MenuSetRowQuadVertices(6, (u8*)g_Menu + 0x18E0, D_801EA56E, g_MenuGearStringIdTable, (u8*)g_Menu->pManager + 0x54, 5, 7, 6);
            g_Menu->unk18E0[4].hasVertices = 1;
            g_Menu->unk18E0[5].hasVertices = 1;
            if (firstDraw != 0) {
                MenuStartOpenAnimation();
                firstDraw = 0;
                MenuTweenCharacterWindows(0, 0);
                func_801E86C8(0);
            }
        }
        if (g_Menu->subMenuChoice != g_Menu->subMenuPrevChoice) {
            MenuSetRowQuadVertices(4, (u8*)g_Menu + 0x18E0, D_801EA56E, g_MenuGearStringIdTable + stringSet, (u8*)g_Menu->pManager + 0x54, g_Menu->subMenuChoice, 7, 0);
            MenuSetSubMenuChoicePrims(0);
            g_Menu->subMenuPrevChoice = g_Menu->subMenuChoice;
        }
        switch (g_Menu->input) {
        case 4:
            MenuResetSelectionCursorFlags();
            MenuClearBytes(4, (u8*)g_Menu->pManager + 0x54);
            g_Menu->pManager->shouldRenderUnk358Prims = 0;
            g_Menu->pManager->shouldRenderUnk35C = 0;
            g_Menu->pManager->shouldRenderPanel[1] = 0;
            g_Menu->pManager->shouldRenderStrings18E0[4] = 0;
            g_Menu->pManager->shouldRenderStrings18E0[5] = 0;
            switch (g_Menu->subMenuChoice) {
            case 0:
                if (g_Menu->pManager->currentCharacterIDs[slot] != 7) {
                    g_Menu->pManager->shouldRenderSubmenuStrings = 0;
                    func_801E05D0(slot, 0, 1);
                    MenuFreeCharacterSpriteRecords();
                    MenuDrawStatTable(slot, 0, 0, 1);
                    func_801D8EA4(slot, 0, 0, 1);
                    g_Menu->pManager->shouldRenderSubmenuStrings = 1;
                } else {
                    MenuPlaySoundEffect(4);
                }
                lastSlot = 0xFF;
                break;
            case 1:
                if (g_Menu->pManager->currentCharacterIDs[slot] != 7) {
                    func_801DDF24(slot, 0, 1);
                    MenuFreeUnk430Panel(1);
                } else {
                    MenuPlaySoundEffect(4);
                }
                lastSlot = 0xFF;
                break;
            case 2:
                if (g_Menu->pManager->currentCharacterIDs[slot] != 7) {
                    func_801DDF24(slot, 0, 2);
                    MenuFreeUnk430Panel(2);
                } else {
                    MenuPlaySoundEffect(4);
                }
                lastSlot = 0xFF;
                break;
            case 3:
                if (g_FieldPlayerWalkmeshMaterial == 0) {
                    if (g_GameState.gearRide[slot] != 0) {
                        g_GameState.gearRide[slot] = 0;
                        stringSet = 0;
                    } else if (g_GameState.characters[g_Menu->pManager->currentCharacterIDs[slot]].gearId != 0xFF) {
                        stringSet = 6;
                        g_GameState.gearRide[slot] = 1;
                    }
                    MenuSetGearWindowQuads(slot, 1, g_GameState.gearRide[slot]);
                } else {
                    MenuPlaySoundEffect(4);
                }
                lastSlot = 0xFF;
                break;
            }
            g_Menu->pManager->shouldRenderStrings18E0[4] = 1;
            g_Menu->pManager->shouldRenderStrings18E0[5] = 1;
            MenuLoadStringsFromIds(6, (u8*)g_Menu + 0x18E0, g_MenuUnk18E0StringIdSets + stringSet, (u8*)g_Menu->pManager + 0x54);
            g_Menu->pManager->shouldRenderUnk358Prims = 1;
            g_Menu->pManager->shouldRenderUnk35C = 1;
            g_Menu->pManager->shouldRenderPanel[1] = 1;
            MenuMovePointerCursor(g_Menu->subMenuChoice + 7, 1);
            g_Menu->pManager->shouldRenderPointerCursor = 1;
            g_Menu->subMenuPrevChoice = 0xFF;
            MenuCreateShoulderButtonUi(0, 1);
            break;
        case 5:
            active = 0;
            break;
        case 1:
            if (g_Menu->subMenuChoice != 0) {
                g_Menu->subMenuChoice--;
            } else {
                g_Menu->subMenuChoice = g_Menu->subMenuNumChoices + 0xFF;
            }
            break;
        case 3:
            if (++g_Menu->subMenuChoice >= g_Menu->subMenuNumChoices) {
                g_Menu->subMenuChoice = 0;
            }
            break;
        case 9:
            slot = MenuStepPartySlot(slot, 0, 1);
            g_Menu->subMenuPrevChoice = 0xFF;
            break;
        case 10:
            slot = MenuStepPartySlot(slot, 1, 1);
            g_Menu->subMenuPrevChoice = 0xFF;
            break;
        }
    }
    MenuClearBytes(6, (u8*)g_Menu->pManager + 0x54);
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    return 1;
}
#endif











void MenuInitializeCharacterScreenBuffers(void) {
    MenuLoadSubMenuChoiceStrings(1);
    g_Menu->pGearWindowPrims = HeapAlloc(0x2AF0, 0);
    bzero(g_Menu->pGearWindowPrims, 0x2AF0);
    g_Menu->unk35C = HeapAlloc(0x32F4, 0);
    bzero(g_Menu->unk35C, 0x32F4);
    g_Menu->pEquipmentPanel = HeapAlloc(0x2AC, 0);
    bzero(g_Menu->pEquipmentPanel, 0x2AC);
    MenuLoadResourceSet(3);
    MenuCreateShoulderButtonUi(0, 0);
}
void MenuFreeCharacterScreenBuffers(void) {
    HeapFree(g_Menu->pGearWindowPrims);
    HeapFree(g_Menu->unk35C);
    HeapFree(g_Menu->pEquipmentPanel);
    MenuLoadResourceSet(3 | MENU_PANEL_FREE_OFFSET);
}
u8 MenuRunCharacterDressingRoomLoop(void) {
    u8 active;
    u8 lastSlot;
    u8 firstDraw;
    u8 drawSlot;
    s32 slot;
    s32 i;

    active = 1;
    lastSlot = 0xF3;
    firstDraw = 1;
    slot = g_Menu->characterSlot;
    g_Menu->subMenuChoice = 2;
    g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
    MenuInitializeCharacterScreenBuffers();
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
            slot = i;
            break;
        }
    }
    while (active != 0) {
        MenuRenderFrame();
        if (slot != lastSlot) {
            MenuApplyEquippedItemBonuses(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[slot]);
            drawSlot = slot;
            MenuComputeCharacterStats(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[slot]);
            lastSlot = drawSlot;
            MenuDrawGearScreen(lastSlot, 0);
            if (firstDraw != 0) {
                MenuStartOpenAnimation();
                firstDraw = 0;
                MenuTweenCharacterWindows(0, 0);
                func_801E86C8(0);
            }
        }
        if (g_Menu->subMenuChoice != g_Menu->subMenuPrevChoice) {
            MenuSetSubMenuChoiceStringVertices();
            MenuSetSubMenuChoicePrims(0);
            g_Menu->subMenuPrevChoice = g_Menu->subMenuChoice;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            MenuResetSelectionCursorFlags();
            MenuClearSubMenuChoiceFlags();
            g_Menu->pManager->shouldRenderUnk358Prims = 0;
            g_Menu->pManager->shouldRenderUnk35C = 0;
            g_Menu->pManager->shouldRenderPanel[1] = 0;
            switch (g_Menu->subMenuChoice) {
            case 0:
                lastSlot = slot;
                g_Menu->pManager->shouldRenderSubmenuStrings = 0;
                func_801E05D0(lastSlot, 0, 0);
                MenuFreeCharacterSpriteRecords();
                MenuDrawStatTable(lastSlot, 0, 0, 0);
                func_801D8EA4(lastSlot, 0, 0, 0);
                g_Menu->pManager->shouldRenderSubmenuStrings = 1;
                lastSlot = 0xFF;
                break;
            case 1:
                func_801DDF24(slot, 0, 0);
                MenuFreeUnk430Panel(0);
                lastSlot = 0xFF;
                break;
            case 2:
                MenuRunUnk438PanelLoop(slot);
                break;
            }
            MenuLoadSubMenuChoiceStrings(1);
            g_Menu->pManager->shouldRenderUnk358Prims = 1;
            g_Menu->pManager->shouldRenderUnk35C = 1;
            g_Menu->pManager->shouldRenderPanel[1] = 1;
            MenuMovePointerCursor(g_Menu->subMenuChoice + 7, 1);
            g_Menu->pManager->shouldRenderPointerCursor = 1;
            g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
            MenuCreateShoulderButtonUi(0, 0);
            break;
        case MENU_INPUT_BACK:
            active = 0;
            break;
        case MENU_INPUT_DOWN:
            if (g_Menu->subMenuChoice != 0) {
                g_Menu->subMenuChoice--;
            } else {
                g_Menu->subMenuChoice = g_Menu->subMenuNumChoices + 0xFF;
            }
            break;
        case MENU_INPUT_UP:
            if (++g_Menu->subMenuChoice >= g_Menu->subMenuNumChoices) {
                g_Menu->subMenuChoice = 0;
            }
            break;
        case MENU_INPUT_NEXT:
            slot = MenuStepPartySlot(slot, 0, 0);
            break;
        case MENU_INPUT_PREV:
            slot = MenuStepPartySlot(slot, 1, 0);
            break;
        }
    }
    MenuLoadSubMenuChoiceStrings(0);
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    return 1;
}

void MenuFreeSubMenuPanels(u8 arg0) {
    switch (g_Menu->mainMenuChoice + arg0) {
    case 0:
    case 7:
    case 9:
        break;
    case 1:
    case 8:
        MenuShutdown();
        break;
    case 2:
        g_Menu->pManager->shouldRenderUnk358Prims = 0;
        g_Menu->pManager->shouldRenderUnk35C = 0;
        g_Menu->pManager->shouldRenderPanel[1] = 0;
        MenuFreeGearScreenBuffers();
        break;
    case 3:
        MenuFreeUnk430Panel(0);
        break;
    case 4:
        MenuFreeUnk42CPanel();
        break;
    case 5:
        MenuFreeCharacterSpriteRecords();
        MenuFreeUnk35CPanel();
        break;
    case 6:
        g_Menu->pManager->shouldRenderUnk358Prims = 0;
        g_Menu->pManager->shouldRenderUnk35C = 0;
        g_Menu->pManager->shouldRenderPanel[1] = 0;
        MenuClearSubMenuChoiceFlags();
        MenuFreeCharacterScreenBuffers();
        break;
    }
}
/* PARKED 99.75% (1020 bytes = retail's exact size; four differing lines, the
   residual is ONE instruction: retail's `andi v1,s1,0xff; beqz v1` where this
   body has `nop; beqz s1`). Applies one inventory item's stat effects to
   g_GameState.characters[charIndex]; returns nonzero when the item could not do
   anything (both bars already full), which is why its caller (misc9) consumes the
   item only on 0.

   Retail is 1020 bytes, not 1024: the next symbol (MenuApplyDressingRoomSlotHpBonus)
   is at 0x801E35BC.

   Settled, each measured (round 377 unless noted):
   - the item record is MenuShopItem (include/system/menu.h): amount at 0x8,
     effectFlags at 0xA, statFlags at 0xC.
   - `pItem = pDressingRoom->pItemsData; pItem = pItem + itemIndex;` as TWO
     statements: that is what puts `andi a2,a2,0xff; sll a2,a2,4` at the top of the
     function and gives retail's `lw s0,28(a0)` plus the base-first `addu s0,s0,a2`
     (the one-statement forms are 94-95%).
   - the 0xA&2 block reads statFlags through a function-top `s16 statFlags;` local
     that both the flag test and the compare use, while the add and subtract arms
     re-read pItem->statFlags (retail's move/andi pair in the beqz delay slot).
   - its compare is `pChar->statBonus < (statFlags & 0xFF)`: with `(u8)statFlags`
     gcc emits `sltu` where retail has `slt`.
   - the 0xA&1 block is a `switch (pItem->amount)` with case 1 / case 2.
   - the return type is `u16`. With s32 the tail is 1028 bytes (two extra moves).
   - mpGain = 10 before the 0x8000 if and mpScale = mpGain between the two ifs
     (permuter find, 94.18 -> 98.73): the `li a1,0xa` has to be emitted before the
     0x8000 test to fill its beqz delay slot.
   - the closing block returns per arm (`hpFull ? mpFull : 0`, `hpFull`,
     `(effectFlags & 0x4000) ? mpFull : 0`), not through one `result` variable
     (98.82-99.51 at the same size).

   THE TYPE OF hpFull DECIDES RETAIL'S TAIL LAYOUT. Retail's tail needs the
   deep arm (`0xA&0x8000 && 0xA&0x4000 && hpFull == 0`) to materialise its 0 in the
   beqz DELAY SLOT and mpFull in the j's. With `u8 hpFull` (a QI-mode compare)
   cc1 2.6.0 cross-jumps that 0 onto the last arm's fall-through 0 and inverts the
   branch instead (99.69, `beqz v0,<zero> / move v0,s2 / j / nop`). `unsigned int
   hpFull` - the permuter's find - stops the cross-jump and gives retail's exact
   tail (`nop` in the slot, `beqz s1,EXIT / move v0,zero / j EXIT / move v0,s2`),
   but loses retail's QI `andi v1,s1,0xff` because hpFull is no longer narrowed:
   99.75, 1020 bytes, 4 differing lines. The two levers are mutually exclusive in
   this compiler:
   - `(hpFull & 0xFF) == 0` gets the andi back and re-cross-jumps (99.69);
   - `(u8)hpFull` in the test, or a `u8 hpDone = hpFull;` copy, gives 98.67 /
     1012 (253 insns, the copy replaces the andi and the tail shrinks);
   - `(hpFull & 0xFF) == 0` plus a following `if (hpFull)` return: 99.16 / 1028;
   - last arm as `if (...) return mpFull; return 0;` or an `else if` chain:
     98.18 / 1004 (251 insns, the mpFull copies merge too).
   So whichever spelling narrows hpFull to QI gets the merge, and the merge is what
   moves the 0 out of the delay slot. Two 4-minute permuter runs from the u8 body
   had found only a do-while wrapper; a 3-minute run from the 99.69 body found this
   type change (base 216 -> 205) and a re-run from the u8 body nothing better.
   ROUND 405 (this lane), all measured at retail's 1020 bytes / 255 insns:
   - every spelling that puts retail's `andi` in that slot also loses the tail
     arrangement (99.69): `(hpFull & 0xFF) == 0`, `(hpFull & 0xFF) ? mpFull : 0`,
     `(u8)hpFull`, and a QI-to-SI copy (`u8 hpFull; unsigned int hpFullW;
     hpFullW = hpFull;`). The named cause is jump.c: the masked 0x4000 operand is a
     fresh temp, and the deep arm's `return 0` block is then redirected onto the
     last arm's trailing `move v0,zero` (the branch inverts, mpFull takes the delay
     slot). With an SI compare on hpFull itself jump.c leaves the block alone, so
     the tail is retail's and only the ANDI is missing. Retail's compile did neither
     inversion: its deep branch targets the epilogue with 0 in the delay slot (reorg
     threaded the block), and it kept the ANDI.
   - permuter 3 min from the 99.69 (masked) body: base 216 -> best 124, its candidate
     routes the deep arm through a local (`deepResult = ...; return deepResult;`)
     which measures 99.51 / 1024 bytes, one instruction MORE than retail - rejected,
     not a closer body.
   So the residual is a jump.c redirect decision, not a source shape: any spelling
   with the mask inverts, any spelling with retail's tail has no mask. Parked at
   99.75 (the SI body) because that is the highest measured and the simplest source.
   ROUND 418: screened as a compiler question and closed as far as a preset can reach.
   - try_flags one function: gcc-2.7.2 -O2 -G8 91.96, gcc-2.7.2-cdk -O2 -G8 91.3,
     gcc-2.6.0 -O3 -G8 99.75, gcc-2.6.0 -O2 -G0 99.75 - so 2.6.0 with this unit's
     flags is the compiler and no flag variant of it moves the number.
   - the block redirect is NOT flag_thread_jumps: cc1 2.6.0 -fno-thread-jumps
     produces a .s identical to the -O2 one (diff of the two pre-maspsx files shows
     only the option comment), so no preset can turn it off.
   - a third 3-minute permuter run from this SI body: RESULT PERMUTER_NONE,
     base=205 best=205, 797 iterations.
   ROUND 546 (audit pick, own preset, 2.6.0): re-measured at 1020 bytes / 255 insns,
   four differing lines = ONE instruction (retail's `andi v1,s1,0xff` in the beqz
   delay slot, this body's `nop`). Two more spellings, both 99.6-99.7 with 8 differing
   lines: `u8 hpFull` plus `return (hpFull == 0) ? 0 : mpFull;` = 99.69, and the whole
   tail as one nested-ternary return = 99.71 (there the merge puts mpFull in the
   beqz slot and the 0 in the j's slot, i.e. retail's two slots swapped). A fourth
   3-minute permuter run from the u8 body: NONE, base 216 best 216, 1071 iterations.
   Confirms lever i-qi-narrowing-causes-the-cross-jump from a third direction.
   Do not reopen without a different compiler version.
*/
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc10", func_801E31C0);
#else
u16 func_801E31C0(MenuDressingRoom* pDressingRoom, u8 charIndex, u8 itemIndex) {
    MenuShopItem* pItem;
    s16 statFlags;
    GameCharacter* pChar;
    // Two locals for the same 10: the li has to be emitted before the first if to
    // fill retail's beqz delay slot, and the 0x4000 arm reads mpScale. One local
    // measures 94.18, this pair 98.73.
    s32 mpGain;
    unsigned int hpFull;
    u8 mpFull;
    s32 result;
    s32 hpScale;
    s32 mpScale;

    hpFull = 0;
    mpFull = 0;
    pChar = &g_GameState.characters[charIndex];
    pItem = pDressingRoom->pItemsData;
    pItem = pItem + itemIndex;
    mpGain = 10;
    if (pItem->effectFlags & 0x8000) {
        if (pChar->hp == pChar->maxHp) {
            hpFull = 1;
        } else {
            hpScale = 50;
            pChar->hp = pChar->hp + pItem->amount * hpScale;
        }
    }
    mpScale = mpGain;
    if (pItem->effectFlags & 0x4000) {
        if (pChar->mp == pChar->maxMp) {
            mpFull = 1;
        } else {
            pChar->mp = pChar->mp + mpScale * pItem->amount;
        }
    }
    if (pChar->hp > pChar->maxHp) {
        pChar->hp = pChar->maxHp;
    }
    if (pChar->mp > pChar->maxMp) {
        pChar->mp = pChar->maxMp;
    }
    if (pItem->effectFlags & 4) {
        if (pItem->statFlags & 0x8000) {
            pChar->attack = pChar->attack + pItem->amount;
        }
        if (pItem->statFlags & 0x4000) {
            pChar->defense = pChar->defense + pItem->amount;
        }
        if (pItem->statFlags & 0x2000) {
            pChar->ether = pChar->ether + pItem->amount;
        }
        if (pItem->statFlags & 0x1000) {
            pChar->etherDefense = pChar->etherDefense + pItem->amount;
        }
        if (pItem->statFlags & 0x800) {
            pChar->maxHp = pChar->maxHp + pItem->amount;
        }
        if (pItem->statFlags & 0x400) {
            pChar->maxMp = pChar->maxMp + pItem->amount;
        }
        if (pChar->attack > 200) {
            pChar->attack = 200;
        }
        if (pChar->defense > 200) {
            pChar->defense = 200;
        }
        if (pChar->ether > 200) {
            pChar->ether = 200;
        }
        if (pChar->etherDefense > 200) {
            pChar->etherDefense = 200;
        }
        if (pChar->maxHp > 999) {
            pChar->maxHp = 999;
        }
        if (pChar->maxMp > 99) {
            pChar->maxMp = 99;
        }
    }
    if (pItem->effectFlags & 2) {
        statFlags = pItem->statFlags;
        if (statFlags & 0x8000) {
            pChar->statBonus = pChar->statBonus + (u8)pItem->statFlags;
            if (pChar->statBonus > 200) {
                pChar->statBonus = 200;
            }
        } else if (pChar->statBonus < (statFlags & 0xFF)) {
            pChar->statBonus = 0;
        } else {
            pChar->statBonus = pChar->statBonus - (u8)pItem->statFlags;
        }
    }
    if (pItem->effectFlags & 1) {
        switch (pItem->amount) {
        case 1:
            MenuFillInventoryTables();
            break;
        case 2:
            MenuResetConditionMasks();
            break;
        }
    }
    if (pItem->effectFlags & 0x8000) {
        if (pItem->effectFlags & 0x4000) {
            if (hpFull) {
                return mpFull;
            } else {
                return 0;
            }
        }
        return hpFull;
    }
    return (pItem->effectFlags & 0x4000) ? mpFull : 0;
}
#endif
void MenuApplyDressingRoomSlotHpBonus(MenuDressingRoom* pDressingRoom, u8 charIndex, u8 targetIndex, u8 slotIndex, u8 isGear) {
    GameCharacter* pChar;
    GameCharacter* pTarget;
    MenuEquipmentSlot* pSlots;
    GameGear* pGear;
    u32 value;

    pChar = &g_GameState.characters[charIndex];
    pTarget = &g_GameState.characters[targetIndex];
    pGear = &g_GameState.gears[g_GameState.characters[charIndex].gearId];
    if (isGear == 0) {
        pSlots = pDressingRoom->pCharacterSlots[charIndex];
        pSlots = &pSlots[slotIndex];
        value = pChar->ether * pSlots->unk11;
        pTarget->hp = pTarget->hp + value;
        if (pTarget->hp > pTarget->maxHp) {
            pTarget->hp = pTarget->maxHp;
        }
    } else {
        pGear->hp += pGear->maxHp / 10;
        if (pGear->maxHp < pGear->hp) {
            pGear->hp = pGear->maxHp;
        }
    }
}
void MenuApplyEquippedItemBonuses(MenuDressingRoom* pDressingRoom, u8 charIndex) {
    GameCharacter* pChar;
    MenuShopAccessory* pAccessory;
    MenuShopWeapon* pWeapon;
    u8 value;
    u8 i;

    pChar = &g_GameState.characters[charIndex];
    pChar->defenseFromAccessories = 0;
    pChar->accessoryEffectFlags5 = 0;
    pChar->attackFromEquipment = 0;
    pChar->defenseFromEquipment = 0;
    pChar->agilityFromEquipment = 0;
    pChar->etherFromEquipment = 0;
    pChar->etherDefenseFromEquipment = 0;
    pChar->hitPercentageFromEquipment = 0;
    pChar->evadePercentageFromEquipment = 0;
    pChar->accessoryEffectFlags8 = 0;
    pChar->mpPercentFromAccessories = 0;
    pChar->accessoryEffectFlags1 = 0;
    pChar->accessoryEffectFlags2 = 0;
    pChar->accessoryEffectFlags3 = 0;
    pChar->accessoryEffectFlags4 = 0;
    pChar->accessoryEffectFlags7 = 0;
    pChar->accessoryEffectFlags10 = 0;

    for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
        /* Retail adds the index into the base in place (addu a2,a2,v0), which
           only a separate copy of the base reproduces. */
        pAccessory = pDressingRoom->pAccessoriesData;
        pAccessory += pChar->accessorySlots[i];
        pChar->defenseFromAccessories += pAccessory->defense;
        switch (pAccessory->effectType) {
        case 1:
            pChar->accessoryEffectFlags1 |= pAccessory->effectFlags;
            break;
        case 2:
            pChar->accessoryEffectFlags2 |= pAccessory->effectFlags;
            break;
        case 3:
            pChar->accessoryEffectFlags3 |= pAccessory->effectFlags;
            break;
        case 4:
            pChar->accessoryEffectFlags4 |= pAccessory->effectFlags;
            break;
        case 7:
            pChar->accessoryEffectFlags7 |= pAccessory->effectFlags;
            break;
        case 5:
            pChar->accessoryEffectFlags5 |= pAccessory->effectFlags;
            break;
        case 8:
        case 9:
            pChar->accessoryEffectFlags8 += pAccessory->effectFlags;
            break;
        case 10:
            pChar->accessoryEffectFlags10 += pAccessory->effectFlags;
            break;
        }
        /* Retail keeps the byte at 0xC in one register across the eight bit
           tests, and adds it as the left operand, so spell it that way. The
           halfword view below is load-bearing: retail tests the flags through
           the lh/lhu at 0xC (the 0x8000 test even through an s16 load), and
           plain `pAccessory->statFlags & 0x80` bit tests are 97.09%. */
        value = pAccessory->effectAmount;
        if (*(s16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_ATTACK) {
            pChar->attackFromEquipment = value + pChar->attackFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_DEFENSE) {
            pChar->defenseFromEquipment = value + pChar->defenseFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_AGILITY) {
            pChar->agilityFromEquipment = value + pChar->agilityFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_ETHER) {
            pChar->etherFromEquipment = value + pChar->etherFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_ETHER_DEFENSE) {
            pChar->etherDefenseFromEquipment = value + pChar->etherDefenseFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_HIT_PERCENT) {
            pChar->hitPercentageFromEquipment = value + pChar->hitPercentageFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_EVADE_PERCENT) {
            pChar->evadePercentageFromEquipment = value + pChar->evadePercentageFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_DEFENSE_FLAT) {
            pChar->defenseFromAccessories = value + pChar->defenseFromAccessories;
        }
    }

    pWeapon = pDressingRoom->pWeaponsData;
    pWeapon += pChar->weaponId[0];
    pChar->slots[0].attack = pWeapon->attack;
    pChar->slots[0].flags = pWeapon->slotFlags;
    pChar->slots[0].chance = pWeapon->unkA;
    pChar->slots[0].conditionKind = pWeapon->unkB;
    if (pChar->characterId == 4) {
        pWeapon = pDressingRoom->pWeaponsData;
        pWeapon += pChar->extraWeaponIds[0];
        pChar->slots[0].attack = pWeapon->attack;
        pChar->slots[0].flags = pWeapon->slotFlags;
        pChar->slots[0].chance = pWeapon->unkA;
        pChar->slots[0].conditionKind = pWeapon->unkB;
        pWeapon = pDressingRoom->pWeaponsData;
        pWeapon += pChar->extraWeaponIds[3];
        pChar->slots[3].attack = pWeapon->attack;
        pChar->slots[3].flags = pWeapon->slotFlags;
        pChar->slots[3].chance = pWeapon->unkA;
        pChar->slots[3].conditionKind = pWeapon->unkB;
    }
    if (pChar->slots[0].conditionKind == 0x64) {
        pChar->accessoryEffectFlags7 |= pChar->slots[0].flags;
    }
}

void MenuComputeCharacterStats(MenuDressingRoom* pDressingRoom, u8 charIndex) {
    GameCharacter* pChar;

    pChar = &g_GameState.characters[charIndex];
    if (pChar->characterId == 4) {
        pDressingRoom->statValues[0] = (pChar->slots[0].attack + pChar->slots[3].attack) * 6 / 10;
    } else {
        pDressingRoom->statValues[0] = pChar->attack + pChar->attackFromEquipment + pChar->slots[0].attack;
    }
    pDressingRoom->statValues[1] = pChar->hitPercentage + pChar->hitPercentageFromEquipment;
    pDressingRoom->statValues[2] = pChar->defense + pChar->defenseFromEquipment + pChar->defenseFromAccessories;
    pDressingRoom->statValues[3] = pChar->evadePercentage + pChar->evadePercentageFromEquipment;
    pDressingRoom->statValues[4] = pChar->ether + pChar->etherFromEquipment;
    pDressingRoom->statValues[5] = pChar->etherDefense + pChar->etherDefenseFromEquipment;
    pDressingRoom->statValues[6] = pChar->agility + pChar->agilityFromEquipment;
    if (pDressingRoom->statValues[0] > MENU_STAT_MAX) {
        pDressingRoom->statValues[0] = MENU_STAT_MAX;
    }
    if (pDressingRoom->statValues[1] > MENU_STAT_PERCENT_MAX) {
        pDressingRoom->statValues[1] = MENU_STAT_PERCENT_MAX;
    }
    if (pDressingRoom->statValues[2] > MENU_STAT_MAX) {
        pDressingRoom->statValues[2] = MENU_STAT_MAX;
    }
    if (pDressingRoom->statValues[3] > MENU_STAT_PERCENT_MAX) {
        pDressingRoom->statValues[3] = MENU_STAT_PERCENT_MAX;
    }
    if (pDressingRoom->statValues[4] > MENU_STAT_MAX) {
        pDressingRoom->statValues[4] = MENU_STAT_MAX;
    }
    if (pDressingRoom->statValues[5] > MENU_STAT_MAX) {
        pDressingRoom->statValues[5] = MENU_STAT_MAX;
    }
    if (pDressingRoom->statValues[6] > MENU_STAT_AGILITY_MAX) {
        pDressingRoom->statValues[6] = MENU_STAT_AGILITY_CAPPED;
    }
}

void MenuFillDressingRoomGearStats(MenuDressingRoom* pDressingRoom, u8 gearIndex) {
    GameCharacter* pChar;
    GameGear* pGear;
    s32 value;
    u32 pilotId;

    if (g_GameState.unk22B6 & 0x1000) {
        D_801E9811 = 10;
    }
    if (gearIndex == 7) {
        g_GameState.gears[7].hp = g_GameState.characters[7].hp * 50;
        g_GameState.gears[7].maxHp = g_GameState.characters[7].maxHp * 50;
        g_GameState.gears[7].engineOutput = g_GameState.characters[7].attack + g_GameState.characters[7].attackFromEquipment;
        g_GameState.gears[7].baseDefense = (g_GameState.characters[7].defense + g_GameState.characters[7].defenseFromEquipment) * 12;
        g_GameState.gears[7].baseEtherDefense = (g_GameState.characters[7].etherDefense + g_GameState.characters[7].etherDefenseFromEquipment) * 6;
        g_GameState.gears[7].agility = g_GameState.characters[7].agility + g_GameState.characters[7].agilityFromEquipment;
    }
    pGear = &g_GameState.gears[gearIndex];
    pilotId = g_GearPilotIds[gearIndex];
    pDressingRoom->hp = pGear->hp;
    pDressingRoom->maxHp = pGear->maxHp;
    pDressingRoom->totalDefense = pGear->baseDefense + pGear->defenseFromEquipment;
    pChar = &g_GameState.characters[pilotId];
    pDressingRoom->totalEtherDefense = pChar->etherDefense + pChar->etherDefenseFromEquipment + pGear->etherDefenseFromEquipment + pGear->baseEtherDefense;
    pDressingRoom->totalWeight = pGear->weight + pGear->weightFromEquipment;
    pDressingRoom->unkAA = pGear->unk6A;
    pDressingRoom->fuel = pGear->fuel;
    pDressingRoom->maxFuel = pGear->maxFuel;
    value = pGear->engineOutput * (pGear->attackPower + pGear->unk55[1]);
    if (gearIndex == 5 || gearIndex == 13) {
        pDressingRoom->totalAttack = (pGear->weaponData[0].attack + pGear->weaponData[2].attack) * 6 / 10 + value;
    } else {
        pDressingRoom->totalAttack = pGear->weaponData[0].attack + value;
    }
    pDressingRoom->totalResponsiveness = pGear->responsivenessFromFrame + pGear->responsiveness;
    pDressingRoom->totalAgility = pGear->agility - pGear->weightPenalty;
    pDressingRoom->totalEtherAmplification = pGear->etherAmplification + pGear->etherAmplificationFromEquipment;
    pDressingRoom->unkB5 = pGear->unk9D;
    pDressingRoom->unkB6 = pGear->unk9C;
}
void MenuCopyGearEquipmentSlots(MenuDressingRoom* pDressingRoom, u8 gearId) {
    u8 i;

    MenuApplyGearAccessories(pDressingRoom, gearId);
    MenuApplyGearWeapons(pDressingRoom, gearId);
    switch (gearId) {
    case 0:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[1].accessorySlots[i] = g_GameState.gears[0].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 1);
        break;
    case 1:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[15].accessorySlots[i] = g_GameState.gears[1].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 15);
        break;
    case 2:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[10].accessorySlots[i] = g_GameState.gears[2].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 10);
        break;
    case 3:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[11].accessorySlots[i] = g_GameState.gears[3].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 11);
        break;
    case 4:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[12].accessorySlots[i] = g_GameState.gears[4].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 12);
        g_GameState.gears[12].weaponId[0] = g_GameState.gears[4].weaponId[0];
        MenuApplyGearWeapons(pDressingRoom, 12);
        break;
    case 5:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[13].accessorySlots[i] = g_GameState.gears[5].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 13);
        g_GameState.gears[13].weaponId[0] = g_GameState.gears[5].weaponId[0];
        g_GameState.gears[13].weaponId[3] = g_GameState.gears[5].weaponId[3];
        g_GameState.gears[13].extraWeaponIds[0] = g_GameState.gears[5].extraWeaponIds[0];
        g_GameState.gears[13].extraWeaponIds[3] = g_GameState.gears[5].extraWeaponIds[3];
        MenuApplyGearWeapons(pDressingRoom, 13);
        break;
    case 6:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[14].accessorySlots[i] = g_GameState.gears[6].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 14);
        break;
    }
}
void MenuRecalculateGearStats(MenuDressingRoom* pDressingRoom, u8 gearIndex) {
    MenuApplyGearFrame(pDressingRoom, gearIndex);
    MenuApplyGearEngine(pDressingRoom, gearIndex);
    MenuApplyGearArmor(pDressingRoom, gearIndex);
}

void MenuApplyGearFrame(MenuDressingRoom* pDressingRoom, u8 gearIndex) {
    GameGear* pGear;
    GearFrame* pFrame;
    u8 frameId;

    pGear = &g_GameState.gears[gearIndex];
    pFrame = pDressingRoom->pGearFrames;
    frameId = pGear->frameId;
    pFrame = &pFrame[frameId];

    pGear->hp = pFrame->hp;
    pGear->maxHp = pFrame->hp;
    pGear->agility = pFrame->agility;
    pGear->etherAmplification = pFrame->etherAmplification;
    pGear->unk9D = pFrame->unk16;
    pGear->responsivenessFromFrame = pFrame->responsiveness;
    if (pGear->maxHp < pGear->hp) {
        pGear->hp = pGear->maxHp;
    }
}


void MenuApplyGearArmor(MenuDressingRoom* pDressingRoom, u8 gearIndex) {
    GameGear* pGear;
    GearArmor* pArmorList;
    GearArmor* pArmor;

    pGear = &g_GameState.gears[gearIndex];
    pArmorList = pDressingRoom->pGearArmor;
    pArmor = &pArmorList[pGear->armorId];

    pGear->baseDefense = pArmor->baseDefense;
    pGear->baseEtherDefense = pArmor->baseEtherDefense;
}

void MenuApplyGearEngine(MenuDressingRoom* pDressingRoom, u8 gearIndex) {
    GameGear* pGear;
    GearEngine* pEngine;
    u16 fuel;
    u8 engineId;

    pGear = &g_GameState.gears[gearIndex];
    engineId = pGear->engineId;
    pEngine = pDressingRoom->pGearEngines;
    fuel = pGear->fuel;
    pEngine = &pEngine[engineId];

    pGear->maxFuel = pEngine->maxFuel;
    pGear->engineOutput = pEngine->powerOutput;
    pGear->unk3D = pEngine->unkD;
    pGear->unk3E = pEngine->unkE;
    pGear->unk3F = pEngine->unkE;

    if (pGear->maxFuel < fuel) {
        pGear->fuel = pGear->maxFuel;
    }
}
