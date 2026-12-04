#include "common.h"

#include "main/game.h"
#include "psyq/libapi.h"
#include "system/menu.h"
#include "psyq/libcd.h"

extern u8 g_MenuOverlayIndex; // Index of the menu overlay the menu was entered with
extern u8 g_ShopIndex;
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
extern u8 g_MenuCharactersAllocated; // Set once the three MenuCharacter records have been allocated
extern u8 g_MenuStatBarDeltaColorMode;
extern u8 g_MenuStatBarDeltaSignTexId;
extern CdlCB g_MenuSavedCdSyncCallback;
extern CdlCB g_MenuSavedCdReadyCallback;
extern CdlCB g_MenuSavedCdReadCallback;
extern u8 g_MenuSoundModeStringIds[];
extern u8 g_MenuNameTextureX[];
extern u8 g_MenuSubMenuRowXOffsets[];
extern s32 g_MenuShoulderButtonIconTexIds[]; // String IDs of the menu scroll bar textures
extern u8 g_MenuColumnRowStringIds[];
extern u8 g_MenuPanelRowXOffsets[];
extern s32 g_MenuCharacterLabelXPositions[]; // X positions of the character panel label glyphs, first row of the layout
extern s32 g_MenuGearCharacterLabelXPositions[]; // The same X positions, second row of the layout
extern s32 g_MenuCharacterLabelYPositions[]; // Y positions of the label glyphs of the first row
extern s32 g_MenuGearCharacterLabelYPositions[]; // Y positions of the label glyphs of the second row

void MenuBuildCharacterPrims(MenuCharacter* pCharacter, u_char characterId, u_char localIndex, s32 arg3, s32 arg4, u_char arg5);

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
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);
void MenuSetRowQuadVertices(s32 count, void* pStrings, void* pStringIds, void* pXOffsets, void* pShouldRender,
                            u8 arg5, u8 arg6, u8 arg7);
void MenuAllocatePrimBuffer(void);
void MenuCreateCellPrimBlocks(void);
void MenuStartOpenAnimation(void);
void MenuTweenCharacterWindows(u_char isCreate, u_char isSubmenuOpening);
s32 MenuBeginCardOperation(void);
void MenuResetSelectionCursorFlags(void);
s32 MenuUpdateSubMenuChoice(u_char arg0);
extern u8 g_MenuCardSaveListStale;
extern u8 g_MenuSoftResetEnabled;
void* GetStringEntry(void* pStringData, u32 index);
void MenuSetPolySemiTransGrey(P_TAG* pTag);
void MenuSetStringPrimitives(MenuString* pStringList, s32 index, s32 yOffset, s32 flags);
void* GetItemName(int entryId);
s32 SystemRenderStringEntry(u8* pSrc, void* pDst, s32 len, s32 mode);
void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);

void MenuShutdown(void) {
    s32 i;

    g_Menu->cardSlotState = 0;
    MenuClearGlyphTexture();
    MenuFreeCellPrimBlocks();
    MenuFreePrimBuffer();
    for (i = 0; i < MENU_CARD_COUNT * MENU_CARD_RECORD_COUNT; i++) {
        g_Menu->menuUnk2->records[i].unk58 = 0;
    }
    g_Menu->menuUnk2->previousCardSlotCounts[0] = MENU_SLOT_NONE;
    g_Menu->menuUnk2->previousCardSlotCounts[1] = MENU_SLOT_NONE;
    D_801EA904 = 0;
    g_MenuCardSlotTotals = 0;
    DrawSync(0);
    Vsync(0);
    EnterCriticalSection();
    CdSyncCallback(g_MenuSavedCdSyncCallback);
    CdReadyCallback(g_MenuSavedCdReadyCallback);
    CdReadCallback(g_MenuSavedCdReadCallback);
    ExitCriticalSection();
}

void MenuLoadUnkDE0Strings(void) {
    if (g_MenuOverlayIndex != 2) {
        MenuLoadStringsFromIds(sizeof(g_Menu->unkDE0) / sizeof(g_Menu->unkDE0[0]), g_Menu->unkDE0, D_801EA53C,
                               g_Menu->pManager->shouldRenderStringsDE0);
    } else {
        MenuLoadStringsFromIds(sizeof(g_Menu->unkDE0) / sizeof(g_Menu->unkDE0[0]), g_Menu->unkDE0, D_801EA542,
                               g_Menu->pManager->shouldRenderStringsDE0);
    }
}

/* 95.67% under this unit's XenoMenu260 (gcc 2.6.0): 1288 vs retail 1296 bytes, 322 vs
   324 insns. Written from the .s this round; there was no earlier park. gcc-2.7.2 scores
   94.37 on this body, so the unit preset is right (2.6.0 wins).
   Body shape is settled and every call, constant and store matches: the whole loop shell
   (MenuTweenCharacterWindows / func_801E86C8 / MenuBeginCardOperation / the subMenuChoice
   block / the four-case switch on g_Menu->input / the tail) is retail's, from the proven
   neighbour MenuRunCharacterDressingRoomLoop in misc10.c and the misc9/misc1 loops.
   GETTING HERE, each measured: `(MenuBeginCardOperation() & 0xFF) != 0` (the mask is what
   retail has; the bare call is one insn short), the `choice = 7; if (overlay != 2) choice
   = 0;` argument instead of a ternary (the ternary folds branchless into
   xori/sltiu/negu/andi, +4 insns), `switch` on g_MenuOverlayIndex rather than if/else
   (322 vs 319 insns; the if/else form tests 2 first like retail but drops retail's range
   test), and g_Menu->subMenuChoice/subMenuPrevChoice/input named from menu.h.
   RESIDUAL 1, the only instruction-count difference: retail holds the constant 2 in $s5
   (`ori s5,zero,0x2` in the loop preheader, used three times inside the loop: the
   g_MenuOverlayIndex switch test, the MenuSetSubMenuChoicePrims argument and the case-4
   test), and that is exactly its 8th callee-saved save/restore pair and its 0x48 frame.
   This body rematerialises `li v0,0x2` at each of the three sites and so has a 0x40 frame.
   RESIDUAL 2, the switch tree: retail's tree for case values {0,2} is
   `beq x,s5 -> case2; slti v0,x,3; beqz -> end; bnez x -> end; [case 0]` (the 2 is the
   ROOT, the 0 sits in a range-checked subtree). This body gets the mirror image with the
   0 as the root and no range test: `beqz x -> case0; li v0,2; beq x,v0 -> case2; j end`.
   Same instruction count (4 vs 4), different tree. Measured and NO help: source case
   order (0-first and 2-first both give the 0 root), an explicit `default: break;`, and an
   explicit empty `case 1: break;` (which makes gcc 328 insns at 95.02). gcc 2.6 sorts the
   case list, so the root is not source-order controlled; the neighbour switch on
   g_Menu->input (cases 1,3,4,5) DOES get retail's slti tree in this body, so the tree
   method is reachable, just not for two cases. If RESIDUAL 2 is solved, RESIDUAL 1
   (the $s5 constant) is likely to follow, since the constant is CSEd across the loop once
   the tree uses a register compare.
   RESIDUAL 3: ~140 register-name-only lines (the whole s0..s7 assignment shifts by one
   because of the missing $s5), including result in $s4 here vs $s1 in retail. Moving the
   `s32 result;` declaration to the top of the local list does not change it (95.67 either
   way), so it is the allocator's priority sort, not declaration order.
   MISC: the `lhu 0x4FE4` in the tail means retail reads menuUnk2->cardStatus[] as one
   halfword; this body's two separate u8 compares emit the same lhu, so the cardStatus
   test is fine as written.
   ROUND 429 RE-MEASURE (redo lane): unparked, recompiled and re-scored 95.67% / 322 vs
   324 insns, so this park is not stale and the body does compile.
   THE ROUND-406 HYPOTHESIS ABOVE IS BACKWARDS: the switch tree is not what unblocks the
   $s5 constant, the constant is what unblocks the tree, and the choice site blocks it.
   Retail's three in-loop uses of 2 are ALL register compares (switch root `beq v1,s5`,
   `beq v0,s5` at the choice site, `beq v0,s5` at the case-4 test); this body can only
   produce two, because the choice site folds to arithmetic. Measured this round, all
   four giving the SAME code and 95.67: the live `choice = 7; if (overlay != 2) choice =
   0;`, `if (overlay == 2) choice = 7; else choice = 0;`, the ternary passed straight to
   the call (`MenuSetSubMenuChoicePrims(overlay == 2 ? 7 : 0)`), and a `u_char choice`
   (that one also adds a surplus `andi a0,a0,0x7`). cc1 2.6.0 always emits
   `xori a0,a0,0x2; sltiu a0,a0,1; negu a0,a0; andi a0,a0,0x7` (= 7 & -(x == 2)), so
   the constant 2 survives into one insn and loop.c sees only two `li 2` in the loop;
   retail had three, which is exactly the break-even for hoisting a constant into a
   callee-saved register (preheader ori + save + restore). That missing hoist is the
   missing save/restore pair (0x48 vs 0x40 frame) and the ~140-line register shift.
   PRESET RE-SCREENED on this body: -O3 82.35, 2.7.2-cdk -G0 78.56, 2.7.2-cdk -G8
   compile-failed, so XenoMenu260 stays. Lever recorded in levers.md.
   CODE SHAPE / meaning, for the naming pass: this is the menu's sub-menu (item row)
   screen loop: it resets the soft-reset flag and the sub-menu choice on entry, builds the
   prim buffer and cell prim blocks once (firstRun), starts the card read with
   MenuBeginCardOperation, then per frame rebuilds the row quad vertices when the choice
   changed, dispatches g_Menu->input (1 up, 3 down, 4 confirm, 5 cancel) and tears the
   panel down on exit. Returns whether the screen completed normally.
*/
// PARK 97.18 percent (1296 bytes = retail's exact size, 324 = 324 insns), round 553, XenoMenu260 (gcc 2.6.0). The whole loop shell, every call, constant, store and the 0x48 frame are retail's; two residuals left.
// (1) SOLVED THIS ROUND, keep it: the choice site. Retail emits a real branch there (beq v0,s5, then ori a0,7 in its delay slot, addu a0,zero on the fall-through); every value-shaped spelling - goal local 'choice = 7; if (g_MenuOverlayIndex != 2) choice = 0;', the if-else, the ternary passed to the call, a u_char local, and a one-case switch with default - folds to xori/sltiu/negu/andi 7 and gives 322 insns / 1288 bytes / 95.67. The TWO-CALL form 'if (g_MenuOverlayIndex == 2) MenuSetSubMenuChoicePrims(7); else MenuSetSubMenuChoicePrims(0);' is not if-convertible, and it is what produces retail's 324 insns, the 0x48 frame AND the $s5 hoist of the constant 2 (three in-loop register uses: the switch root, this site, the input case-4 test).
// (2) RESIDUAL, the switch on g_MenuOverlayIndex (cases 0 and 2): retail's tree roots at case 2 (beq v1,s5, then a signed range guard slti v0,v1,3 / beqz, then bnez v1 to exclude 1). This body roots at the LOWEST case (beqz v0 to case 0, then li v0,2 / beq). Both are 6 instructions. Measured dead this round: source case order 2-first (root stays 0, 322 insns, 96.57) and empty 'case 1:' plus 'case 3:' labels (gcc roots at 1, 330 insns, 96.74), so gcc 2.6.0 roots a two-node switch at its lowest value and no case set that roots at 2 was found.
// (3) RESIDUAL, the callee-saved hand-out is a clean four-rotation of retail's: this body gives const-1 to s1, stringSet to s2, firstRun to s3, result to s4; retail has result s1, const-1 s2, stringSet s3, firstRun s4. Every other differing line is a register name downstream of that. The const-1 pseudo has four refs (three cardStatus/isPanel stores plus the input case-1 compare) over a long range and result has five refs over the whole 324-insn body, so their global-alloc quotients are within about three percent - a near tie, worth a permuter pass rather than more hand spelling.
// NEXT: the permuter (structure is settled and the size is retail's), then the hand-out read with -dl if it does not find it. Do NOT go back to the one-call choice spelling: it is worth 8 bytes, 2 insns and 2.5 points.
// ROUND 553b: 97.98 percent (1296 bytes = retail's exact size, 324 = 324 insns), up from 97.18. The permuter's one find, ported and semantics-checked: the choice site is 'if (g_MenuOverlayIndex != 2) MenuSetSubMenuChoicePrims(0); else MenuSetSubMenuChoicePrims(7);' - the NEGATED condition with the arms swapped, which is what puts retail's ori a0,7 in the delay slot of the compare instead of after the addu a0,zero. base=1046 best=786 over 1353 iterations. Everything else in the note below still stands: residual (2) the switch tree roots at the lowest case where retail roots at 2, residual (3) the callee-saved hand-out is a four-rotation of retail's (this body const-1 s1, stringSet s2, firstRun s3, result s4; retail result s1, const-1 s2, stringSet s3, firstRun s4). NEXT: a second permuter run from this body, then the -dl hand-out read.
// PARK 97.98 percent (1296 bytes = retail's exact size, 324 = 324 insns), round 601 redo lane, XenoMenu260 (gcc 2.6.0): unparked, recompiled and re-measured from the round-553b body, so this park is not stale and the body does compile. Structure is settled; two residuals, both explained in the note above.
// NEW MEASUREMENT, and it closes residual (2) for good: it is NOT a preset question. A standalone two-leaf switch (case 0 and case 2 on g_MenuOverlayIndex, same bodies as here) compiled with the unit's own cc1 through tools/scripts/cc1_probe.sh roots at the LOWER case in ALL THREE compilers (gcc-2.6.0-psx, gcc-2.7.2-psx and gcc-2.7.2-cdk-psx all emit 'lbu $3 / beq $3,$0,$L3' first), while retail roots at 2 with the range guard 'slti v0,v1,3' (guard = x <= node.high goes to the left subtree, the same shape this unit's OTHER switch, the four-leaf {1,3,4,5} on g_Menu->input, uses when it roots at its second node 3). The balancer's middle is index (n-1)/2, which for n=2 is index 0: a two-leaf list can never root at its higher leaf. So whatever the source switch was, it was NOT the two-case switch this body spells, and no spelling of these two cases can reach retail's tree (source case order, explicit default, empty case 1 and case 3 were all measured in round 553).
// That tree difference is also the cause of residual (3): retail's extra guard block changes the block frequencies, hence the allocno priorities, hence the whole s1..s4 hand-out (this body gives const-1 s1, stringSet s2, firstRun s3, result s4; retail result s1, const-1 s2, stringSet s3, firstRun s4 - a clean rotation, and the const-1/stringSet/firstRun relative order is identical in both, only result moved).
// SECOND PERMUTER RUN this round (1430 iterations, -j2, 4 min): base=786 best=681, and the best candidate was 'if (g_Menu || g_Menu->pManager) result = 0; else result = 0;' at the case-5 site - identical arms, reads g_Menu twice, semantically a no-op that only perturbs the block frequencies. Rejected as nonsense, not ported; it confirms the hand-out is frequency-fragile rather than source-controlled.
// NEXT (if anyone picks this up): the case set of that switch is the open question, not the spelling. Everything else in the body - the choice site's two-call negated form, every call, constant, store and the 0x48 frame - is retail's.
// PARK 99.65 percent (1296 bytes = retail's exact size, 324 = 324 insns), round 601 redo lane, XenoMenu260 (gcc 2.6.0): up from 97.98, and the SWITCH TREE IS SOLVED (residual 2 above is closed with the body as it stands). 53 -> 38 differing lines, every one of them a callee-saved register NAME.
// THE FIX, and it is the lever i-a-two-leaf-switch-always-roots-at-its-lower-value-in-all-three-compilers that lever.py surfaces from round 411: the stringSet switch has a THIRD case label whose arm is empty (here 'case 3: break;' - any value above 2 gives the same bytes, the value itself emits no instruction because its body is the switch's default). Three case nodes make the balancer's middle index (n-1)/2 = 1, i.e. the node for 2, so retail's tree falls out exactly: 'beq v1,s5 -> case2' with 'slti v0,v1,3' in the slot, the guard 'beqz v0 -> end' (x <= node.high selects the left subtree), then the left leaf 'bnez v1 -> end' with 'addu a0,zero,zero' in its slot, and the empty third node emitting nothing - nop slot included. Probe: tools/scripts/cc1_probe.sh menu/main/misc8_r2 snippet.c with a standalone copy of this switch emits that identical 4-test chain once the empty case is added, and roots at the LOWER leaf with or without an explicit default *without* it.
// RESIDUAL, the only one left: the callee-saved hand-out is a rotation of retail's - this body gives const-1 s1, stringSet s2, firstRun s3, result s4; retail result s1, const-1 s2, stringSet s3, firstRun s4. The relative order of const-1/stringSet/firstRun is identical in both; only result moved, from last to first. With the CFG now retail's, both compiles emit the same 'ori s0,1 / ori s4,1 / ori s1,1' sequence of constant assignments in the prologue and differ only in which register each value gets, so this is the global-alloc priority order, not a statement placement.
// Measured dead this round on the 99.65 body: a 'do { } while (0);' style barrier - spelled as a nested if/else with identical arms around the tail 'result = 0;' - changes nothing (still 38 lines, 99.65).
// The permuter (third run, 3 min from this body, base=110 best=25) found only 'if (g_Menu->pManager || g_Menu) { result = 0; } else { result = 0; }' at that same tail site: identical arms, no store removed, so it is admittedly correct code and only perturbs the CFG the allocator sees; it was NOT ported because it is not source a programmer wrote and it needs a check_bin to prove the bytes, and the lane hit its clock. THAT is the thing to try next (or the equivalent readable barrier), then a -dl/-dg hand-out read if it does not close.
// ROUND 640 REDO LANE: unparked, recompiled and re-measured 99.65 percent / 1296 bytes = retail's exact size / 324 = 324 insns, so this park is not stale. Did the -dl/-dg read the note above asked for (copy build/src/menu/main/misc8_r2.c.i, then tools/gcc-2.6.0-psx/cc1 with the unit's cc_flags -O2 -G8 -da -dl -dg in the container; .lreg has the refs/live pairs and .greg the dispositions): active = 13 refs / 155 insns in $s0, the loop's const 1 = 9 / 282 in $s1, stringSet = 7 / 155 in $s2, firstRun = 5 / 133 in $s3, result = 7 / 191 in $s4, const 2 = 7 / 284 in $s5, arg0/arg1 in $s6/$s7. Retail is the same list rotated by one with result FIRST in the tail (active $s0, result $s1, const 1 $s2, stringSet $s3, firstRun $s4, const 2 $s5), so the single out-of-place allocno is result and it must overtake stringSet, whose no-size quotient is 3*7/155 = 0.1355 against result's 3*7/191 = 0.110; the reachable thresholds are result at 9 refs (3*9/191 = 0.141; it has 7) or a live range under 155 insns (retail's own stream pins 191). The one ref retail has that this body lacks is the 0x338 store: retail emits 'sb $s1,0x338' out of result's register (result is still known to be 1 there) where this body emits 'sb $s0,0x338' out of active's, and no source spelling chooses between two REG_EQUAL const-1 pseudos of different modes (active is QI, which is what the byte store prefers). So the rotation is closed on the arithmetic, not on a spelling: park.
// FOURTH PERMUTER RUN on this body (3 min, 1022 iterations, -j2): base=110 best=100, and the only candidate was 'firstRun = (result = 1);' - the same two constant stores chained, 2 fewer differing lines, NOT a match, and not source a programmer would type, so it was not ported.
/*
s32 func_801D9F98(s32 arg0, s32 arg1) {
    s32 result;
    u8 active;
    u8 firstRun;
    s32 stringSet;
    s32 choice;

    active = 1;
    firstRun = 1;
    result = 1;
    stringSet = 0;
    g_MenuSoftResetEnabled = 0;
    g_Menu->subMenuChoice = 2;
    if (g_MenuOverlayIndex == 0 && g_ShopIndex == 0) {
        g_Menu->subMenuChoice = 1;
    }
    g_Menu->subMenuPrevChoice = 0xFF;
    MenuLoadUnkDE0Strings();
    MenuRenderFrame();
    while (active != 0) {
        g_Menu->pManager->characterWindowBuilt = 0;
        g_Menu->cardSlotState = 1;
        if (firstRun != 0) {
            MenuAllocatePrimBuffer();
            MenuCreateCellPrimBlocks();
            g_Menu->menuUnk2->cardStatus[0] = 1;
            g_Menu->menuUnk2->cardStatus[1] = 1;
            MenuStartOpenAnimation();
            switch (g_MenuOverlayIndex) {
            case 0:
                MenuTweenCharacterWindows(0, 0);
                if (g_ShopIndex == 0) {
                    stringSet = 9;
                }
                break;
            case 2:
                stringSet = 7;
                break;
            case 3:
                break;
            }
            func_801E86C8(stringSet);
            g_Menu->pManager->playTimeDigitsActive = 0;
            firstRun = 0;
            g_Menu->pManager->shouldRenderWindow[1] = 0;
            if ((MenuBeginCardOperation() & 0xFF) != 0) {
                if (g_MenuOverlayIndex != 0) {
                    result = 0;
                }
                break;
            }
            g_Menu->pManager->isPanelActive[5] = 1;
        }
        if (g_MenuCardSaveListStale != 0) {
            MenuCreateWindow2Strings(0x20);
        }
        if (func_801C93A8() != 0) {
            active = 0;
        }
        if (g_MenuCardSaveListStale != 0) {
            MenuFreeWindow2Strings();
            g_MenuCardSaveListStale = 0;
        }
        if (active == 0) {
            break;
        }
        if (g_Menu->subMenuChoice != g_Menu->subMenuPrevChoice) {
            MenuSetRowQuadVertices(6, g_Menu->unkDE0, D_801EA542, g_MenuPanelRowXOffsets,
                                   g_Menu->pManager->shouldRenderStringsDE0, g_Menu->subMenuChoice, 7, 0);
            if (g_MenuOverlayIndex != 2) {
                MenuSetSubMenuChoicePrims(0);
            } else {
                MenuSetSubMenuChoicePrims(7);
            }
            g_Menu->subMenuPrevChoice = g_Menu->subMenuChoice;
        }
        switch (g_Menu->input) {
        case 4:
            MenuResetSelectionCursorFlags();
            MenuClearBytes(6, g_Menu->pManager->shouldRenderStringsDE0);
            active = MenuUpdateSubMenuChoice(arg1);
            g_Menu->subMenuPrevChoice = 0xFF;
            MenuLoadUnkDE0Strings();
            if (g_MenuOverlayIndex == 2) {
                break;
            }
            // fall-through
        case 5:
            active = 0;
            if ((arg0 & 0xFF) != 0) {
                result = 0;
            }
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
        }
    }
    if (g_Menu->menuUnk2->cardStatus[0] == 0 && g_Menu->menuUnk2->cardStatus[1] == 0 && g_MenuOverlayIndex != 0) {
        result = 0;
    }
    g_Menu->pManager->isPanelActive[5] = 0;
    g_Menu->pManager->characterWindowBuilt = 0;
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    MenuClearBytes(6, g_Menu->pManager->shouldRenderStringsDE0);
    MenuCloseCardEvents();
    return result;
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc8_r2", func_801D9F98);








void MenuInitializeUnk42CPanel(void) {
    MenuUnk9* pMenu;

    MenuSetupPointerCursors(2);
    MenuLoadStringsFromIds(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuItemRowStringIds,
                           g_Menu->pManager->shouldRenderStrings10E0);
    pMenu = HeapAlloc(sizeof(MenuUnk9), 0);
    g_Menu->pItemRows = pMenu;
    bzero(pMenu, sizeof(MenuUnk9));
    MenuLoadResourceSet(0);
}

void MenuFreeUnk42CPanel(void) {
    MenuFreeScrollHandle();
    MenuFreeWindow(3);
    MenuFreeWindow(4);
    g_Menu->pManager->shouldRenderUnk42C = 0;
    MenuLoadResourceSet(MENU_PANEL_FREE_OFFSET);
    HeapFree(g_Menu->pItemRows->pVramBuffer);
    HeapFree(g_Menu->pItemRows);
    HeapFree(g_Menu->pDressingRoom->pItemsData);
}

/* 94.65% under this unit's XenoMenu260 (gcc 2.6.0): 996 vs retail 1004 bytes, 249 vs
   251 insns, round 428. THE HEADLINE USED TO READ 97.17 - that number is gcc 2.7.2
   (Default) and this unit was moved to 2.6.0 on purpose in round 421, trading this park
   for MenuSetAllPrimsShadingMode (100.00 only on 2.6.0). 94.65 is the number to work from here; see
   SPLIT below if the trade is ever revisited.
   Body shape is settled: nested if (outer test POSITIVE, inner test `!= 0`) so
   the two fail paths sit out of line where retail has them.
   SOLVED in round 406, each measured, and all still in the live body:
   - `(u16)(u16)(x + 0x28) & 0xFFF8` gives retail's SINGLE `andi a1,a1,0xfff8`. A bare
     `(u16)(x + 0x28) & 0xFFF8` inside a loop whose trip count bounds x lets cc1 prove
     the sum is 16-bit, so it emits `li t0,-8` + `and` AND a second `andi` for
     the u16 parameter truncation (4 surplus insns, 95.44). The cast on the SUM
     defeats the fold; a u16 local holding the sum works too, a u16 local
     holding x does not (the subreg is seen through).
   - `(i / 2) * 0x10 | 0xE` (not `+ 0xE`) gives retail's `ori s0,s0,0xe`, and
     the `andi s0,s0,0xffff` truncation stays 0xffff.
   - separate `displayFlags` and `itemShade` locals instead of mutating one flag
     variable: retail keeps the byte in $v1 and writes the masked value to $s0
     (`andi s0,v1,0x80`); one mutable variable gives `andi s0,s0,0x80`.
   RESIDUAL, all measured on this body:
   a) one surplus `nop`: after `lw v1,0x42C(v1)` retail fills the load-delay
      slot with the /10 magic `lui a0,0xcccc` and keeps it in $a0 with the
      dividend in $v0, coalescing `mfhi v0`; this body materialises the magic
      later in $v0 and lands the HI in $t0. permute.sh 1447 iterations,
      base=715 best=715, so not a register shuffle.
   b) eight `addu` operand flips, consistently MIRRORED: retail is base-first at
      the four `rows[k].field` store sites and index-first at the four
      `&rows[k]` argument sites; this body is the exact opposite in both groups,
      so no single spelling flips them together. A pointer local for
      g_Menu->pItemRows is the known trap (it hoists the pool load, lever
      b-inplace round 396); the double-negated offset moves only the store group.
   c) `andi a1,a1,0xfff8` comes one instruction early: retail emits it after the
      y `sll`/`ori` pair, here before.
   UNDER 2.6.0 THE RESIDUAL IS REGISTER ALLOCATION, NOT SPELLING. Retail keeps arg0 in
   $s6 and recomputes the row index twice per iteration (`sll v0,s6,1; addu v1,v0,s2` at
   0x15620, then `sll s1,s6,1; addu s1,s1,s2` at 0x156C8); 2.6.0 keeps arg0 in $s0 and
   strength-reduces the index into $s4 (`sll s4,s0,1` in the preheader, `addiu s4,s4,1`
   in the latch delay slot), which is exactly where the two missing instructions are.
   That one choice also reorders the prologue saves (retail: s6 first, then s8..s0
   descending; 2.6.0: s0 first, then s8..s2 with s1 last in the HeapAlloc delay slot)
   and cascades into every temp register, so it is not a spelling the source can reach.
   MEASURED THIS ROUND: gcc-2.7.2-cdk-psx 92.76 (worse), 2.6.0 -O1 59.62, -O3 94.65
   (identical to -O2, so no -O level helps), and `x = (i & 1) * 0x88` - copying the
   `andi v1,s2,0x1` retail uses for rect.x - is WORSE at 93.75% / 245 insns, because it
   derives x and y from one index and loses four instructions.
   RESIDUAL beyond the allocation:
   a) eight addu operand swaps, consistently MIRRORED: retail is base-first at the four
      `rows[k].field` store sites and index-first at the four `&rows[k]` argument sites;
      this body is the reverse in both groups. Lever a-empty-do-while-block-nudges
      records the same cc1 2.6.0 behaviour for `base + i * STRIDE` with a base loaded at
      the use site and lists six spellings that all stay offset-first, so this is cc1's
      address legitimisation, not the source. A pointer local for g_Menu->pItemRows is
      the known trap (it hoists the pool load). The one spelling NOT yet measured for the
      four store sites is lever c-pointer-from-memory-paren-sum-is-base-first, i.e.
      `((MenuString*)((u8*)g_Menu->pItemRows + i * sizeof(MenuString)))->width`; start
      there. It cannot make this function match on its own, see below.
   b) `andi a1,a1,0xfff8` comes one instruction early: retail emits it after the y
      `sll`/`ori` pair, here before.
   Under 2.7.2 (round 406) the same body was 97.17% with only (a) plus one surplus nop,
   and permute.sh ran 1447 iterations to base=715 best=715, so neither residual is a
   register shuffle.
   SPLIT: under Default (2.7.2) this body scores 97.17 and the register set matches
   retail's, i.e. this function really is 2.7.2 code sitting in a 2.6.0 unit. Splitting
   its range out of config/menu.yaml like menu/main/misc11_r2_260 would buy 2.5 points
   but not a match, so it is not worth a unit split on its own.
*/
// PARK 94.84% (996 vs retail 1004 bytes, 249 vs 251 insns), re-measured live this round under
// XenoMenu260 (gcc 2.6.0); the body below is unchanged and is still the best measured.
// THE ONE RESIDUAL IS THE INDEX GIV, and it is not a spelling. Retail recomputes the item index twice
// per iteration - sll v0,s6,0x1 / addu v1,v0,s2 at 0x15620, and sll s1,s6,0x1 / addu s1,s1,s2 at
// 0x156C8 (kept in s1 across LoadImage/DrawSync) - while gcc 2.6.0 strength-reduces 'arg0 * 2 + i'
// into a biv (sll s4,s0,0x1 in the preheader, addiu s4,s4,0x1 in the latch). That biv is exactly the
// 2 insns / 8 bytes this body is short, and it rotates the whole callee-saved hand-out with it (arg0
// in s0 vs retail s6, pWorkspace s6 vs s5, 0x800 in s5 vs s4) plus retail's prologue save order.
// Everything else is already retail's in the live diff: the /10 magic with its lui in the lw delay
// slot, both mfhi chains, all four &rows[i] argument addus, the andi a1,0xfff8 position and the x/y
// evaluation order.
// THE FLAG LEG IS CLOSED, measured this round with the unit's own cc1 outside the build: 2.6.0 with
// -fno-strength-reduce does give retail's in-loop 'addu v1,s6,s4' instead of the biv, but the SAME
// pass supplies retail's s3/s4 row bivs (itemNameStrings[i] / itemQuantityStrings[i], 'addiu s3,s3,0x80'
// in the latch), so the flag removes those too ('sll a0,s4,0x7' re-formed per iteration) and leaves a
// different residual at the same 251 insns. One pass, one flag, and retail's stream needs it ON for the
// 0x80 subscripts and OFF for the byte index, so no compiler setting reproduces both halves: do not
// report PRESET_NO_STRENGTH_REDUCE for this function.
// THE PRESET LEG IS CLOSED TOO, and the round-583/607 reading that this is "2.7.2 code in a 2.6.0 unit"
// is wrong. Under gcc-2.7.2 the same body is 97.37% and its three residuals are things 2.6.0 already
// gets RIGHT: 2.7.2 leaves a nop where retail puts the /10 magic's lui in the lw delay slot (that nop is
// the +4 bytes), puts andi a1,a1,0xfff8 one instruction early, and mirrors four addu operands
// (addu a0,a0,s3 against retail's addu a0,s3,a0 - the identical C is index-first under 2.6.0, so that is
// a 2.7.2 artifact, not a source order). A unit switch is impossible anyway: try_flags --all under 2.7.2
// drops MenuBuildItemPrims to 99.35 and MenuSetAllPrimsShadingMode to 98.77.
// MEASURED DEAD: u8 loop counter kills the giv but pays an andi at every use (82.52 / 1000 / 250); an
// 's32 rowBase = arg0 * 2;' before the loop or hoisted row pointers (the first just re-creates the
// preheader sll the giv init already emits, the second drops the in-loop sll retail has); inlining the
// quad x/y arguments and a 's32 y' local (allocator order unchanged); gcc-2.7.2-cdk 92.96, -O1 59.62,
// -O3 94.65, -G0 identical, -G4 does not compile the unit; permuter runs on the 2.6.0 body (round 406,
// 1447 iterations, base unchanged) and on the 2.7.2 body (same round, 715 unchanged) found nothing.
// Lever c-a-derived-giv-biv-that-decline-does-not-buy-the-match names this exact shape a park.
// NEXT: nothing source-side is known. The only untried direction is a different case split of the loop
// (an explicit byte-offset accumulator with 'i' as a plain counter would have to keep retail's in-loop
// sll AND the 0x80 row bivs at once, which is the same pass conflict as the flag leg).
/*
void func_801DA5BC(s32 arg0) {
    u8 digitCodes[4];
    u8 text[8];
    RECT rect;
    void* pWorkspace;
    u8 tens;
    u8 itemShade;
    u8 displayFlags;
    s32 x;
    s32 i;

    pWorkspace = HeapAlloc(0x3F6, 0);
    digitCodes[1] = 0;
    digitCodes[3] = 0;
    for (i = 0; i < 0x10; i++) {
        if (g_GameState.itemIDs[arg0 * 2 + i] != 0) {
            if (g_GameState.itemQuantities[arg0 * 2 + i] != 0) {
                    if (g_GameState.itemQuantities[arg0 * 2 + i] >= 0x64) {
                        g_GameState.itemQuantities[arg0 * 2 + i] = 0x63;
                    }
                    g_Menu->pItemRows->itemNameStrings[i].width =
                        SystemRenderStringEntry(GetItemName(g_GameState.itemIDs[arg0 * 2 + i]), pWorkspace, 0x24, 0);
                    tens = g_GameState.itemQuantities[arg0 * 2 + i] / 10;
                    digitCodes[0] = tens != 0 ? tens + 0x10 : 0xC3;
                    digitCodes[2] = g_GameState.itemQuantities[arg0 * 2 + i] % 10 + 0x10;
                    SystemDecodeGlyphCodesN((u16*)digitCodes, text, 2);
                    g_Menu->pItemRows->itemQuantityStrings[i].width =
                        SystemRenderStringEntry(text, pWorkspace, 0x24, 1);
                    rect.x = 0x180 + (i & 1) * 0x18;
                    rect.y = 0x80 + (i / 2) * FONT_LETTER_HEIGHT;
                    rect.w = 0x28;
                    rect.h = FONT_LETTER_HEIGHT;
                    LoadImage(&rect, (u_long*)pWorkspace);
                    DrawSync(0);
                    displayFlags = g_Menu->pDressingRoom->pItemsData[g_GameState.itemIDs[arg0 * 2 + i]].displayFlags;
                    if ((displayFlags & 0x20) && (g_ShopIndex == 0)) {
                        itemShade = 0;
                    } else {
                        itemShade = displayFlags & 0x80;
                    }
                    MenuSetStringPrimitives(&g_Menu->pItemRows->itemNameStrings[i], i, 0x80, itemShade | 1);
                    MenuSetStringPrimitives(&g_Menu->pItemRows->itemQuantityStrings[i], i, 0x80, itemShade | 2);
                    x = (i % 2) * 0x88;
                    MenuSetQuadVertices(g_Menu->pItemRows->itemNameStrings[i].vertices, (u16)(x + 0x28) & 0xFFF8,
                                        (i / 2) * 0x10 | 0xE, g_Menu->pItemRows->itemNameStrings[i].width,
                                        FONT_LETTER_HEIGHT);
                    MenuSetQuadVertices(g_Menu->pItemRows->itemQuantityStrings[i].vertices, (u16)(x + 0x90) & 0xFFF8,
                                        (i / 2) * 0x10 | 0xE, g_Menu->pItemRows->itemQuantityStrings[i].width,
                                        FONT_LETTER_HEIGHT);
                    g_Menu->pItemRows->itemNameStrings[i].renderContext = *(u8*)&g_Menu->renderContext;
                    g_Menu->pItemRows->itemQuantityStrings[i].renderContext = *(u8*)&g_Menu->renderContext;
                g_Menu->pItemRows->shouldRenderRows[i] = 1;
            } else {
                g_GameState.itemIDs[arg0 * 2 + i] = 0;
                g_Menu->pItemRows->shouldRenderRows[i] = 0;
            }
        } else {
            g_GameState.itemQuantities[arg0 * 2 + i] = 0;
            g_Menu->pItemRows->shouldRenderRows[i] = 0;
        }
    }
    HeapFree(pWorkspace);
    g_Menu->pManager->shouldRenderUnk42C = 1;
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc8_r2", func_801DA5BC);








void MenuBuildItemPrims(s32 arg0, s32 arg1) {
    MenuShopItem* pItem;
    RECT rect;
    void* pImage;
    u8* pItemId;
    u8* pItemIds;
    u16 flags;
    u8 rowAlt;
    s32 quantityXOffset;
    s32 rowFlags;
    u8 row;

    pItemIds = g_GameState.itemIDs;
    pItemId = &pItemIds[arg1 * 2 + arg0];
    if (*pItemId != 0) {
        pImage = HeapAlloc(MENU_ITEM_DESC_IMAGE_BUFFER_SIZE, 0);
        bzero(pImage, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
        g_Menu->pItemRows->primGroupStrings[2].width =
            SystemRenderStringEntry(GetStringEntry(g_Menu->pItemRows->pVramBuffer, *pItemId), pImage, 0x39, 0);
        rect.x = 0x140;
        rect.y = 0x4E;
        rect.w = 0x3C;
        rect.h = FONT_LETTER_HEIGHT;
        LoadImage(&rect, pImage);
        DrawSync(0);
        MenuSetStringPrimitives(&g_Menu->pItemRows->primGroupStrings[2], 0, 0, 0);
        MenuSetFt4QuadVertices(&g_Menu->pItemRows->primGroupStrings[2].polys[g_Menu->renderContext], 0x1C, 0xA1, 0, 0x4E,
                               g_Menu->pItemRows->primGroupStrings[2].width, FONT_LETTER_HEIGHT);
        MenuSetQuadVertices(g_Menu->pItemRows->primGroupStrings[2].vertices, 0x1C, 0xA1,
                            g_Menu->pItemRows->primGroupStrings[2].width, FONT_LETTER_HEIGHT);
        HeapFree(pImage);
        quantityXOffset = (g_Menu->pItemRows->itemQuantityStrings[arg0].width == 0x10) * 4;
        memmove(&g_Menu->pItemRows->primGroupStrings[0], &g_Menu->pItemRows->itemNameStrings[arg0], sizeof(MenuString));
        memmove(&g_Menu->pItemRows->primGroupStrings[1], &g_Menu->pItemRows->itemQuantityStrings[arg0],
                sizeof(MenuString));
        MenuSetQuadVertices(g_Menu->pItemRows->primGroupStrings[0].vertices, 0x10, 0x93,
                            g_Menu->pItemRows->itemNameStrings[arg0].width, FONT_LETTER_HEIGHT);
        MenuSetQuadVertices(g_Menu->pItemRows->primGroupStrings[1].vertices, quantityXOffset | 0x78, 0x93,
                            g_Menu->pItemRows->itemQuantityStrings[arg0].width, FONT_LETTER_HEIGHT);
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[0].polys[g_Menu->renderContext])->r0 = 0x80;
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[0].polys[g_Menu->renderContext])->g0 = 0x80;
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[0].polys[g_Menu->renderContext])->b0 = 0x80;
        SetSemiTrans(&g_Menu->pItemRows->primGroupStrings[0].polys[g_Menu->renderContext], 0);
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[1].polys[g_Menu->renderContext])->r0 = 0x80;
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[1].polys[g_Menu->renderContext])->g0 = 0x80;
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[1].polys[g_Menu->renderContext])->b0 = 0x80;
        SetSemiTrans(&g_Menu->pItemRows->primGroupStrings[1].polys[g_Menu->renderContext], 0);
        MenuClearBytes(MENU_ITEM_ROW_STRING_COUNT, g_Menu->pManager->shouldRenderStrings10E0);
        pItem = &g_Menu->pDressingRoom->pItemsData[*pItemId];
        if (pItem->displayFlags & 0xC0) {
            flags = pItem->flags;
            if (flags & 0x4000) {
                row = 2;
            } else {
                rowFlags = flags & 0x1000;
                row = rowFlags == 0;
            }
            MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds,
                                   g_MenuPanelRowXOffsets, g_Menu->pManager->shouldRenderStrings10E0, row, 0, 1);
            rowAlt = (pItem->flags & 3) + 3;
            MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds,
                                   g_MenuPanelRowXOffsets, g_Menu->pManager->shouldRenderStrings10E0, rowAlt, 0, 1);
            ((P_TAG*)&g_Menu->itemRowStrings[row].polys[g_Menu->renderContext])->r0 = 0x80;
            ((P_TAG*)&g_Menu->itemRowStrings[row].polys[g_Menu->renderContext])->g0 = 0x80;
            ((P_TAG*)&g_Menu->itemRowStrings[row].polys[g_Menu->renderContext])->b0 = 0x80;
            SetSemiTrans(&g_Menu->itemRowStrings[row].polys[g_Menu->renderContext], 0);
            ((P_TAG*)&g_Menu->itemRowStrings[rowAlt].polys[g_Menu->renderContext])->r0 = 0x80;
            ((P_TAG*)&g_Menu->itemRowStrings[rowAlt].polys[g_Menu->renderContext])->g0 = 0x80;
            ((P_TAG*)&g_Menu->itemRowStrings[rowAlt].polys[g_Menu->renderContext])->b0 = 0x80;
            SetSemiTrans(&g_Menu->itemRowStrings[rowAlt].polys[g_Menu->renderContext], 0);
        }
        g_Menu->pItemRows->primGroupStrings[0].renderContext = g_Menu->renderContext;
        g_Menu->pItemRows->primGroupStrings[1].renderContext = g_Menu->renderContext;
        g_Menu->pItemRows->primGroupStrings[2].renderContext = g_Menu->renderContext;
        g_Menu->pItemRows->shouldRenderPrimGroup = 1;
    } else {
        MenuClearBytes(MENU_ITEM_ROW_STRING_COUNT, g_Menu->pManager->shouldRenderStrings10E0);
        g_Menu->pItemRows->shouldRenderPrimGroup = 0;
    }
}

void MenuInitializeArrowCursor(u_char index) {
    g_Menu->arrowCursors[index] = HeapAlloc(sizeof(MenuArrowCursor), 0);
    bzero(g_Menu->arrowCursors[index], sizeof(MenuArrowCursor));
    g_Menu->arrowCursors[index]->curAnimFrame = MENU_ARROW_CURSOR_LAST_ANIM_FRAME;
    g_Menu->arrowCursors[index]->animFrameDuration = 0;
}

void MenuBuildArrowCursorPrim(s32 arg0, s32 arg1, u_char arg2, u_char arg3) {
    MenuArrowCursor* pCursor;
    u8* pPoly;
    s32 ofsX;
    s32 ofsY;
    SVECTOR* pVertices;
    u16 x;
    u16 y;
    u16 lx0;
    u16 ly0;
    u16 lx1;
    u16 ly1;
    s32 shouldDraw = 1;

    pCursor = g_Menu->arrowCursors[arg3];
    if (++pCursor->animFrameDuration >= MENU_ARROW_CURSOR_ANIM_FRAME_TICKS) {
        pCursor->curAnimFrame--;
        if (pCursor->curAnimFrame < 0) {
            pCursor->curAnimFrame = MENU_ARROW_CURSOR_LAST_ANIM_FRAME;
        }
        pCursor->animFrameDuration = 0;
    }
    switch (arg2) {
    case 0:
        ofsX = (arg0 % 2) * 0x88 + 0x1C;
        ofsY = (arg0 / 2) * 0x10 + 0x11;
        break;
    case 1:
        if (arg0 >= arg1 * 2 && arg0 < arg1 * 2 + 0x10) {
            ofsX = (arg0 % 2) * 0x88 + 0x18;
            ofsY = ((arg0 - arg1 * 2) / 2) * 0x10 + 0x11;
        } else {
            shouldDraw = 0;
        }
        break;
    case 2:
        ofsX = (arg0 % 2) * 0x88 + 0x18;
        ofsY = (arg0 / 2) * 0x10 + 0x14;
        break;
    case 3:
        ofsX = 0xA0;
        ofsY = arg0 * 13 + 0x14;
        shouldDraw = 2;
        break;
    }
    if (shouldDraw != 0) {
        func_8002675C(g_Menu->resources, pCursor->curAnimFrame + MENU_TEX_ARROW_CURSOR, (POLY_FT4*)pCursor,
                      g_Menu->renderContext, 0, 0, 0x1000);
        pVertices = pCursor->vertices;
        pPoly = (u8*)pCursor + g_Menu->renderContext * sizeof(POLY_FT4);
        lx0 = *(u16*)(pPoly + 8);
        ly0 = *(u16*)(pPoly + 0xA);
        lx1 = *(u16*)(pPoly + 0x10);
        ly1 = *(u16*)(pPoly + 0x22);
        x = lx0 + ofsX;
        y = ly0 + ofsY;
        MenuSetQuadVertices(pVertices, x, y, lx1 - lx0, ly1 - ly0);
        pCursor->renderContext = *(u8*)&g_Menu->renderContext;
        g_Menu->pManager->shouldRenderArrowCursor[arg3] = 1;
    } else {
        g_Menu->pManager->shouldRenderArrowCursor[arg3] = 0;
    }
}
void MenuFreeArrowCursor(u_char index) {
    HeapFree(g_Menu->arrowCursors[index]);
    g_Menu->pManager->shouldRenderArrowCursor[index] = 0;
}

void MenuSetAllPrimsShadingMode(u_char arg0) {
    POLY_FT4* pPoly;
    MenuString* pRow;
    MenuString* pRows;
    s32 rc;
    s32 i;

    func_801E8F60(3, arg0);
    func_801E8F60(4, arg0);
    pPoly = (POLY_FT4*)(g_Menu->pScrollHandle->renderContext * sizeof(POLY_FT4) + (u32)g_Menu->pScrollHandle);
    MenuSetPrimShadingMode(pPoly, arg0);
    for (i = 0; i < 0x10; i++) {
        pRows = g_Menu->pItemRows->itemNameStrings;
        pRow = &pRows[i];
        if (g_Menu->pItemRows->itemNameStrings[i].polys[pRow->renderContext].r0 != 0x20) {
            MenuSetPrimShadingMode(&pRow->polys[pRow->renderContext], arg0);
            rc = g_Menu->pItemRows->itemQuantityStrings[i].renderContext;
            MenuSetPrimShadingMode(&g_Menu->pItemRows->itemQuantityStrings[i].polys[rc], arg0);
        }
    }
    for (i = 0; i < 2; i++) {
        pPoly = (POLY_FT4*)(g_Menu->arrowCursors[i]->renderContext * sizeof(POLY_FT4) + (u32)g_Menu->arrowCursors[i]);
        MenuSetPrimShadingMode(pPoly, arg0);
    }
    pPoly = (POLY_FT4*)(g_Menu->pItemRows->primGroupStrings[0].renderContext * sizeof(POLY_FT4) +
                        (u32)&g_Menu->pItemRows->primGroupStrings[0]);
    MenuSetPrimShadingMode(pPoly, arg0);
    pPoly = (POLY_FT4*)(g_Menu->pItemRows->primGroupStrings[1].renderContext * sizeof(POLY_FT4) +
                        (u32)&g_Menu->pItemRows->primGroupStrings[1]);
    MenuSetPrimShadingMode(pPoly, arg0);
    pPoly = (POLY_FT4*)(g_Menu->pItemRows->primGroupStrings[2].renderContext * sizeof(POLY_FT4) +
                        (u32)&g_Menu->pItemRows->primGroupStrings[2]);
    MenuSetPrimShadingMode(pPoly, arg0);
    for (i = 0; i < 8; i++) {
        pPoly = &g_Menu->itemRowStrings[i].polys[g_Menu->itemRowStrings[i].renderContext];
        MenuSetPrimShadingMode(pPoly, arg0);
    }
}

void MenuBuildPartyCharacterPrims(s32 arg0) {
    MenuCharacter* pCharacter;
    s32* pPositionsX;
    s32* pPositionsY;
    u8 characterId;
    u8 shouldBuild;
    s32 i;

    if (g_MenuCharactersAllocated == 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            pCharacter = (g_Menu->currentCharacters[i] = HeapAlloc(sizeof(MenuCharacter), 0));
            bzero(pCharacter, sizeof(MenuCharacter));
        }
        g_MenuCharactersAllocated = 1;
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        bzero(g_Menu->currentCharacters[i], sizeof(MenuCharacter));
    }
    // Retail keeps the gear-position flag in the parameter's own variable: the
    // 0/1 store reuses its register, and a separate local lands in $v0.
    if ((u_char)arg0 != 2) {
        arg0 = 0;
        pPositionsX = g_MenuCharacterLabelXPositions;
        pPositionsY = g_MenuCharacterLabelYPositions;
    } else {
        pPositionsX = g_MenuGearCharacterLabelXPositions;
        pPositionsY = g_MenuGearCharacterLabelYPositions;
        arg0 = 1;
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        pCharacter = g_Menu->currentCharacters[i];
        characterId = g_Menu->pManager->currentCharacterIDs[i];
        shouldBuild = 1;
        if (characterId != CHARACTER_ID_NONE) {
            if ((u_char)arg0) {
                shouldBuild = g_GameState.characters[characterId].gearId != GEAR_ID_NONE;
            }
            if (shouldBuild) {
                MenuBuildCharacterPrims(pCharacter, characterId, i, (s32)pPositionsX, (s32)pPositionsY,
                                        (u_char)arg0);
            }
        } else {
            pCharacter->shouldRender = 0;
        }
    }
    g_Menu->pManager->shouldRenderCharacters = 1;
    // The three prims are reached index-first: the `polysCursor[...]` subscript
    // re-bases the address sum onto the block pointer, which is the commuted addu
    // retail does not have.
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        (i * 2 + g_Menu->pCursors->renderContexts[i])[g_Menu->pCursors->polysCursor].x0 = 0x90;
        (i * 2 + g_Menu->pCursors->renderContexts[i])[g_Menu->pCursors->polysCursor].y0 = i * 0x38 + 0x30;
        (i * 2 + g_Menu->pCursors->renderContexts[i])[g_Menu->pCursors->polysCursor].x1 = 0xA0;
        (i * 2 + g_Menu->pCursors->renderContexts[i])[g_Menu->pCursors->polysCursor].y1 = i * 0x38 + 0x30;
        (i * 2 + g_Menu->pCursors->renderContexts[i])[g_Menu->pCursors->polysCursor].x2 = 0x90;
        (i * 2 + g_Menu->pCursors->renderContexts[i])[g_Menu->pCursors->polysCursor].y2 = i * 0x38 + 0x40;
        (i * 2 + g_Menu->pCursors->renderContexts[i])[g_Menu->pCursors->polysCursor].x3 = 0xA0;
        (i * 2 + g_Menu->pCursors->renderContexts[i])[g_Menu->pCursors->polysCursor].y3 = i * 0x38 + 0x40;
    }
}
