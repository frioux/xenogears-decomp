#include "common.h"

#include "system/menu.h"
#include "psyq/libapi.h"

// The arrays menuUnk2 indexes as card * MENU_CARD_RECORD_COUNT + record hold 16 records
// per card, so a flat record index divides by it to get the card it is on.
// MenuLoadWindow2Text's second text id when there is no second text to load.
// MenuFindFreeChunkIndex's index argument when the caller has none and wants a free one.
#define MENU_CHUNK_INDEX_NONE 0xFF
// The frame budget MenuWaitWindowInputOrCardChange spends waiting for a memory card status byte to change.
#define MENU_CARD_CHANGE_WAIT_FRAMES 180

extern u8 g_MenuCardChunkInUse[][0x10];
extern u8* g_MenuCardChunkData;
extern s32 D_801E9810[];
extern s32 D_801E9818[];
extern s32 D_801E9820[];
extern s32 D_801E9828[];
extern u16 g_BattleWordTable[0x10];
extern u16 g_MenuBattleWordTableShadow[0x10];
extern int g_SpuChannelMask;
extern int MenuSaveSlotReadGameState(u32*, void*);
extern int MenuCreateWindow2Strings(u_char);
extern u_char MenuWaitWindowInputOrCardChange(u_char);
extern int MenuFreeWindow2Strings(void);
extern void func_801CB184(void);
extern int MenuEnumerateCardSaveFiles(u_char);
extern void MenuRenderFrame(void);
extern u_char MenuLoadWindow2Text(u_char, u_char, u_char);
extern void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);
extern s32 g_MenuCardSlotTotals[];
extern void func_801C9EF4(s32 a0, s32 a1);
extern void func_801CA1D4(s32 a0, s32 a1);
extern void func_801CA480(s32 a0, s32 a1);
extern void func_801CA5F0(s32 a0, s32 a1);
extern void MenuUpdateCharacterWindow(s32 arg0, u_char arg1);

// The memory card directory prefix a slot's filename is appended to: g_MenuCardPathPrefix0
// reads "bu00:", g_MenuCardPathPrefix1 "bu10:".
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ s16 unk4;
} MenuCardPrefix; // Size: 0x6

extern MenuCardPrefix g_MenuCardPathPrefix0;
extern MenuCardPrefix g_MenuCardPathPrefix1;

/* Enumerate one memory card's save directory into records[]: the per-card index
   range is cleared to MENU_SLOT_NONE, the card's "buXX:" prefix is listed with
   firstfile/nextfile, and the record names are copied in.
   The one-iteration do/while around the scan is load-bearing: without a label
   between the scan and the cardSlotCounts store gcc gives the u_char parameter
   $s1 and a0 * MENU_CARD_RECORD_COUNT $s2, and retail has that pair the other
   way round (99.27% against 99.78%, retail's 368 bytes / 92 insns either way).
   The only remaining diff is a relocation: retail names D_801C50AC for prefix's
   s16, this reaches g_MenuCardPathPrefix0 + 4, the same address. */
int MenuEnumerateCardSaveFiles(u_char a0) {
    struct DIRENTRY dir;
    MenuCardPrefix prefix;
    u_char count;
    s32 retry;
    s32 i;

    g_MenuCardSlotTotals[a0] = 0;
    retry = 5;
    for (i = 0; i < MENU_CARD_RECORD_COUNT; i++) {
        g_Menu->menuUnk2->slotRecordIndexes[a0 * MENU_CARD_RECORD_COUNT + i] = MENU_SLOT_NONE;
        g_MenuCardChunkInUse[a0][i] = 0;
    }
    if (a0 == 0) {
        memcpy(&prefix, &g_MenuCardPathPrefix0, 6);
    } else {
        memcpy(&prefix, &g_MenuCardPathPrefix1, 6);
    }
    if (--retry != 0) {
        count = 0;
        do {
            if (firstfile((char*)&prefix, &dir) == &dir) {
                do {
                    strcpy(g_Menu->menuUnk2->records[a0 * MENU_CARD_RECORD_COUNT + count].ids, dir.name);
                    count++;
                } while (nextfile(&dir) == &dir);
            }
        } while (0);
        g_Menu->menuUnk2->cardSlotCounts[a0] = count;
    }
    return count;
}






void MenuRunCardSlotOperations(void) {
    switch (g_Menu->menuUnk2->cardPollMode) {
    case 1:
        if (g_Menu->menuUnk2->cardEnumerated[0] == 0) {
            if ((u_char)MenuEnumerateCardSaveFiles(0) != 0) {
                g_Menu->unk334 = 1;
            }
            g_Menu->menuUnk2->cardEnumerated[0] = 1;
        }
        if (g_Menu->menuUnk2->cardEnumerated[1] == 0) {
            if ((u_char)MenuEnumerateCardSaveFiles(1) != 0) {
                g_Menu->unk334 = 1;
            }
            g_Menu->menuUnk2->cardEnumerated[1] = 1;
        }
        break;
    case 2:
        if (g_Menu->menuUnk2->cardEnumerated[0] == 0) {
            MenuEnumerateCardSaveFiles(0);
            g_Menu->menuUnk2->cardEnumerated[0] = 1;
        }
        if (g_Menu->menuUnk2->cardEnumerated[1] == 0) {
            MenuEnumerateCardSaveFiles(1);
            g_Menu->menuUnk2->cardEnumerated[1] = 1;
        }
        break;
    }
}

int MenuReadFileChunk(u8* pPath, u8* pBuffer) {
    int fd;

    fd = open(pPath, 3);
    if (fd == -1) {
        return -1;
    }
    if (read(fd, pBuffer, MENU_IMAGE_CHUNK_SIZE) != MENU_IMAGE_CHUNK_SIZE) {
        close(fd);
        return -1;
    }
    close(fd);
    return 0;
}

extern void MenuWaitCardOperationFrames(u_char index);
extern u32 g_MenuSaveTitleTemplate[];
extern u8 g_MenuCardSaveListStale;
extern u8 g_MenuCardChangeDetectionEnabled;
extern u8 g_MenuWindowTextBackPressed;

/* The prefix is a 6-byte block move out of an 8-byte {u32; s16} aggregate (a
   6-byte 4-aligned type cannot be declared in C), so it is a memcpy of 6; a
   field-wise copy cross-jumps the two arms. Both address sums are written
   index-first over a mem_addr base (the MenuMarkSlotsWithGameSave idiom): only
   that spelling emits retail's offset-first `addu a1,s0,a1`, and a typed
   subscript canonicalises back to base-first (measured: `chunks[idx].pad0`
   99.73%, both subscripts 99.11%). A struct assignment gives 95.16% -- it
   reads the 6-byte prefix as two `lw` and stores `sw` where retail has `sh`. */
void MenuLoadCardChunk(u_char a0, u_char a1) {
    MenuCardPrefix prefix;
    char path[0x40];
    s32 retry = 1;
    s32 i;

    if (a0 == 0) {
        memcpy(&prefix, &g_MenuCardPathPrefix0, 6);
    } else {
        memcpy(&prefix, &g_MenuCardPathPrefix1, 6);
    }
    strcpy(path, (char*)&prefix);
    strcat(path, ((MenuUnk2Record*)((a0 * MENU_CARD_RECORD_COUNT + a1) * sizeof(MenuUnk2Record) + (mem_addr)g_Menu->menuUnk2->records))->ids);
    while (1) {
        if (MenuReadFileChunk((u8*)path, ((MenuUnk2ImageChunk*)((a0 * MENU_CARD_RECORD_COUNT + a1) * sizeof(MenuUnk2ImageChunk) + (mem_addr)g_Menu->menuUnk2->chunks))->pad0) != -1) {
            break;
        }
        if (--retry == 0) {
            break;
        }
        MenuWaitCardOperationFrames(a0);
    }
    for (i = 0; i < g_Menu->menuUnk2->chunks[a0 * MENU_CARD_RECORD_COUNT + a1].pad0[3]; i++) {
        g_Menu->menuUnk2->slotRecordIndexes[a0 * MENU_CARD_RECORD_COUNT + g_Menu->menuUnk2->slotWriteCursor] = a0 * MENU_CARD_RECORD_COUNT + a1;
        g_Menu->menuUnk2->slotWriteCursor++;
    }
}
void MenuMarkSlotsWithGameSave(int a0) {
    MenuUnk2ImageChunk* pChunk;
    int i;
    int j;
    int idx;
    int matched;

    for (i = 0; i < MENU_CARD_RECORD_COUNT; i++) {
        g_Menu->menuUnk2->slotHasGameSave[a0 * MENU_CARD_RECORD_COUNT + i] = 0;
    }
    for (j = 0; j < MENU_CARD_SLOT_COUNT; j++) {
        /* matched=1 in the for-init is what puts retail's li t1,1 after the
           hoisted record base; as a separate statement it lands above it. */
        for (i = 0, matched = 1; i < 0xC; i++) {
            if (g_Menu->menuUnk2->records[g_Menu->menuUnk2->slotRecordIndexes[a0 * MENU_CARD_RECORD_COUNT + j]].ids[i] != g_Menu->menuUnk2->gameSerialCode[i]) {
                matched = 0;
                break;
            }
        }
        if (matched) {
            g_Menu->menuUnk2->slotHasGameSave[a0 * MENU_CARD_RECORD_COUNT + j] = 1;
            idx = g_Menu->menuUnk2->slotRecordIndexes[a0 * MENU_CARD_RECORD_COUNT + j];
            /* index-first into a mem_addr base: retail's addu puts the offset in
               the destination and pMenu in the addend, and &chunks[idx] alone
               gives the opposite order (99.55%). */
            pChunk = (MenuUnk2ImageChunk*)(idx * sizeof(MenuUnk2ImageChunk) + (mem_addr)g_Menu->menuUnk2->chunks);
            g_MenuCardChunkData = pChunk->data;
            g_MenuCardChunkInUse[a0][pChunk->index] = 1;
        }
    }
}


/* Round 286, best body: objdiff 94.04% but only SIX differing instructions (the
   permuter's instruction-diff score 155, against 165 for the 97.56% pointer-local
   body below - objdiff's fuzzy percent weights this one lower even though it is
   closer, so judge this body by the diff row count). Inlining the record
   expression into the `if` (no `pRecord` local) is what removed the a2/a3 register
   swap of the loop body: gcc then re-forms `pRecord + i` in the inner loop's delay
   slot as retail does. The two remaining rows are `li t1,1` (matched) scheduled
   two instructions above retail's (mine before the slotRecordIndexes lbu, retail
   after it) and the `chunks[k]` address built base-first (`addu v1,v1,v0`) where
   retail has offset-first (`addu v0,v0,v1`). The index-first spellings canonicalise
   back.
   The pointer-local variant (a `pRecord = &records[slotRecordIndexes[...]]` line
   before the inner loop) reads objdiff 97.56% but differs in ~20 rows: it keeps the
   record base out of the loop, swaps the record base and pMenu between a2/a3 and
   also flips the `chunks[k]` order. Also tried: matched before/after the pRecord
   assignment, `u_char matched` (96.15%), `u_short` shape, and hoisting the
   slotRecordIndexes byte into a `u8 idx` local (86.54% - retail really does reload
   slotRecordIndexes inside the `if`, so the index must stay inline). */
/*
void MenuMarkSlotsWithGameSave(int a0) {
    MenuUnk2ImageChunk* pChunk;
    int i;
    int j;
    int idx;
    int matched;

    for (i = 0; i < 0x10; i++) {
        g_Menu->menuUnk2->slotHasGameSave[a0 * 0x10 + i] = 0;
    }
    for (j = 0; j < 0xF; j++) {
        matched = 1;
        for (i = 0; i < 0xC; i++) {
            if (g_Menu->menuUnk2->records[g_Menu->menuUnk2->slotRecordIndexes[a0 * 0x10 + j]].ids[i] != g_Menu->menuUnk2->gameSerialCode[i]) {
                matched = 0;
                break;
            }
        }
        if (matched) {
            g_Menu->menuUnk2->slotHasGameSave[a0 * 0x10 + j] = 1;
            idx = g_Menu->menuUnk2->slotRecordIndexes[a0 * 0x10 + j];
            pChunk = (MenuUnk2ImageChunk*)(idx * sizeof(MenuUnk2ImageChunk) + (mem_addr)g_Menu->menuUnk2->chunks);
            g_MenuCardChunkData = pChunk->data;
            g_MenuCardChunkInUse[a0][pChunk->index] = 1;
        }
    }
}
*/

extern void MenuOpenCardEvents(void);
extern void func_801E78C8(s32 index);
extern void Vsync(s32 count);
extern u8 D_801C50B8[];
extern u8 D_801EA6F8;
extern u8 g_MenuCardCheckInterval;
extern u16 g_MenuCellPrimXs[];
extern u16 g_MenuCellPrimYs[];
extern s32 g_MenuCardSlotOrder[];

// Best attempt: 95.78% (2092 bytes / 523 insns against retail's 2084 / 521). This note
// supersedes the 95.74 one: its "one j and its delay slot" is wrong, see THE +8 below.
// REACHED IN ROUND 467 (95.74 -> 95.78, 118 -> 112 differing lines, same 2092 bytes): the
// Vsync countdown is its OWN local (`frames`), not `i`. Retail's `li s0,0x3B` /
// `addiu s0,s0,-1` / `bnez s0` runs in $s0 while `i` (the record index) is $s1; reusing `i`
// put the countdown in $s1 and made three rows differ.
// THE +8 BYTES: the instruction COUNT is level - retail's six-instruction
// break2/break1/shared-tail block exists on both sides (this body splits it into the break2
// pair and the break1+tail quad, a block-order difference that only relabels branch
// targets). The +2 instructions are two `nop`s in the FIRST of the eight cursor-prim store
// groups: retail's group is lw a1 / lw v0 / lbu a0 / lw v0 / sll / addu (6), this body's is
// lw a1 / nop / lbu v0 / lw a0 / sll / addu / lw v0 / nop (8). That group is the one the
// shared HImode -6 constant disturbs: the body materialises `ori a2,zero,0xfffa` in the
// `beqz` delay slot that retail fills with the return copy `addu v0,s4,zero`, then loads
// menuUnk2 late and needs both nops. So residual (b) and the size are ONE cause.
// REMAINING: (a) g_Menu lands in $a3 for the eight store groups where retail has $a2 (which
// is why the -6 constant gets $a2 at all); (b) that -6 CSE; (c) the entry
// `move s4,zero` / `move s6,s4` swap, plus `move s6,s4` in the joined block's delay slot
// where retail has `andi v0,s3,0xff` (round-454 lever: the join copy in the entry slot is
// not source-reachable - the entry spelling folds to 0 and deletes the store block, 94.27%;
// reading `waited` directly there is 95.40% at retail's exact 2084 bytes); (d) the two
// path-prefix rows are RELOCATION-ONLY: retail names D_801C50AC / D_801C50B4, we reach
// g_MenuCardPathPrefix0/1 + 4, same linked bytes.
// Preset screens on the old body: gcc-2.7.2 96.70, 2.7.2-cdk 89.02, unit preset 2.6.0
// 95.74 (no 100 anywhere, so no switch).
// Learned earlier, still true: the two 0xFF byte pairs (previousCardSlotCounts[1]/[0]
// and previousCardStatus[1]/[0]) each come from ONE `MenuUnk2* pMenu = g_Menu->menuUnk2;`
// load - two `g_Menu->menuUnk2->...` assignments cost 9 instructions because a `sb`
// kills the reload of the g_Menu pointer; the saved card status must be a local ARRAY
// (u8 savedCardStatus[2]) or gcc keeps it in registers instead of retail's sp+0x50/0x51
// bytes; the 8 cursor prim stores need 8 full expressions with the index-first
// `(ctx * sizeof(POLY_FT4) + (mem_addr)pCursors)` address (a pPrim local or a
// base-first subscript loses 1.8%). Tried and rejected: `continue` vs `if (enumerated
// == 0) break` (same beqz), `status = 0` initialised (costs retail's missing `move
// s3,zero`; retail reads `status` uninitialised on the card-wait path, a latent bug in
// the original), and no permuter run - the residual is a register hand-out plus one CSE
// constant, which it cannot move.
// best 99.70% at retail's EXACT 2084 bytes / 521 insns (up from 95.78). Residual is TWO things only: (1) retail's `addu s6,s4,zero` copy sits in the ENTRY block (right after move s4,zero, before the first bnez) and ours lands in the 0x45A8 bnez delay slot, which pushes retail's `andi v0,s3,0xff` out of that slot (offsets ripple ~4 bytes); (2) the typed-reloc spellings retail names D_801C50AC / D_801C50B4 and we reach g_MenuCardPathPrefix0/1 + 4 (identical linked bytes, SECOND EXCEPTION class).
//    MEASURED DEAD on (1): `waited = 0; rebuildWindow = waited;` or `rebuildWindow = 0;` at the top DOES move the copy into the entry block but lets cprop prove rebuildWindow==0, so the whole `if (rebuildWindow != 0) pManager->characterWindowBuilt = 1` block is folded away: 514 insns / 2056 bytes, 94.31%. Retail keeps that block ALIVE with s6 set once from the (zero) s4, so its source related the two locals in a way gcc 2.6.0 cannot constant-fold; not found. The late placement is the closest reachable body (it also differs semantically: ours can pass 1).
//    TWO FIXES THAT WERE WORTH 2 POINTS EACH, keep them: (a) `(s16)g_MenuCellPrimYs[...] - 6` - WITHOUT the cast gcc hoists -6 into a register (li a2,0xfffa) in the shouldUpdatePosition branch's delay slot, which steals a2 so g_Menu moves to a3 and every one of the eight cursor stores reloads through the wrong base (112 -> 50 differing lines at identical size); with it retail's per-site addiu v0,v0,-6 and a2 as the g_Menu base come back. (b) the card-sample loop must be the POSITIVE conjunction `if (cardStatus[card] != 0 && saved0 == cardStatus[0] && saved1 == cardStatus[1]) { load...; if (cardEnumerated[card] != 0) continue; status = card + 1; } else { status = 2; } card = MENU_CARD_COUNT; waited = 0; break;` - the negative form and the two-separate-breaks form both make gcc invert the third test and add a `j` (98.80 and 97.15).
// Re-measured round 493 (XenoMenu260): best 99.70% / 2084 bytes / 521 insns = retail's EXACT size.
// Residual is still exactly two things. (1) Retail's `addu s4,zero,zero` sits in the 0x43F8
// `lw v0,0x32C(v0)` delay slot (before the lhu) with `addu s6,s4,zero` in the 0x4408 bnez slot; this
// body has `nop` there, `addu s4,zero,zero` in that bnez slot, and `addu s6,s4,zero` in the 0x45A8
// slot where retail has `andi v0,s3,0xff` - the same five instructions in another order, sched2/reorg's
// pick, not the C: both bodies' join copy is in the same basic block (lever
// a-copy-of-a-local-in-an-entry-delay-slot-is-a-join-copy already established that the entry-position
// copy IS the join copy, so the source placement of `rebuildWindow = waited;` is right).
// (2) relocation only: D_801C50AC / D_801C50B4 vs g_MenuCardPathPrefix0/1 + 4 (SECOND EXCEPTION).
// Measured dead this round: `waited = 0; rebuildWindow = waited;` as the first two statements, and the
// chained `rebuildWindow = waited = 0;` - both 98.22% / 2048 bytes / 512 insns, retail's entry slot
// reproduced but as `move s6,zero`, so cprop folds the `if (rebuildWindow != 0)` block away (7 insns).
// `waited = 0` written as a statement immediately before the first `if` (retail's position) instead of
// as the declaration initialiser is BYTE-IDENTICAL to the body below (the sink pass moves it anyway).
// permute.sh cannot score this body: the base fails to compile in the permuter (8x 'conversion to
// non-scalar type requested', 'Unable to compile base.c'), so it has no permuter number.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801C93A8);
#else
u_char func_801C93A8(void) {
    char path[0x40];
    u8 savedCardStatus[MENU_CARD_COUNT];
    u_char waited = 0;
    u_char rebuildWindow;
    u_char status;
    MenuUnk2* pMenu;
    s32 card;
    s32 i;
    s32 frames;
    s32 recordIndex;

    D_801EA6F8 = 0;
    g_Menu->menuUnk2->cardPollMode = 2;
    MenuRenderFrame();
    if (*(u16*)g_Menu->menuUnk2->cardStatus == 0) {
        MenuFreeWindow2Strings();
        g_Menu->pManager->window2StringsActive = 0;
        g_Menu->pManager->characterWindowBuilt = 0;
        MenuRenderFrame();
        MenuCreateWindow2Strings(0x23);
        g_Menu->cardSlotState = 1;
        g_Menu->pManager->shouldRenderCursors = 0;
        g_Menu->menuUnk2->previousSelectedSlot = MENU_SLOT_NONE;
        g_Menu->menuUnk2->selectedSlot = 0;
        pMenu = g_Menu->menuUnk2;
        if (*(u16*)pMenu->cardStatus == 0) {
            pMenu->previousCardSlotCounts[1] = MENU_SLOT_NONE;
            pMenu->previousCardSlotCounts[0] = MENU_SLOT_NONE;
            MenuRenderFrame();
            for (frames = 0x3B; frames != 0; frames--) {
                Vsync(0);
            }
            waited = 1;
        }
        if (waited == 0) {
            MenuOpenCardEvents();
            pMenu = g_Menu->menuUnk2;
            pMenu->previousCardStatus[1] = MENU_SLOT_NONE;
            pMenu->previousCardStatus[0] = MENU_SLOT_NONE;
            g_Menu->menuUnk2->cardEnumerated[0] = 0;
            g_Menu->menuUnk2->cardEnumerated[1] = 0;
            g_Menu->cardCheckTimer = 0x3C;
            MenuRenderFrame();
            D_801EA6F8 = 1;
        }
        MenuFreeWindow2Strings();
    }
    rebuildWindow = waited;
    g_MenuCardCheckInterval = 1;
    savedCardStatus[0] = g_Menu->menuUnk2->cardStatus[0];
    savedCardStatus[1] = g_Menu->menuUnk2->cardStatus[1];
    if (waited == 0) {
        g_Menu->soundEffectsEnabled = 0;
        for (card = 0; card < MENU_CARD_COUNT; card++) {
            status = 0;
            if (g_Menu->menuUnk2->cardSlotCounts[card] != g_Menu->menuUnk2->previousCardSlotCounts[card] &&
                g_Menu->menuUnk2->cardSlotCounts[card] != 0) {
                MenuOpenCardEvents();
                for (i = 0; i < MENU_CARD_RECORD_COUNT; i++) {
                    g_Menu->menuUnk2->slotRecordIndexes[card * MENU_CARD_RECORD_COUNT + i] = MENU_SLOT_NONE;
                }
                if (card == 0) {
                    memcpy(path, &g_MenuCardPathPrefix0, 6);
                } else {
                    memcpy(path, &g_MenuCardPathPrefix1, 6);
                }
                strcat(path, (char*)D_801C50B8);
                erase(path);
                g_Menu->menuUnk2->slotWriteCursor = 0;
                g_MenuCardSlotTotals[card] = 0;
                for (i = 0; i < g_Menu->menuUnk2->cardSlotCounts[card]; i++) {
                    if (g_Menu->menuUnk2->cardStatus[card] != 0 &&
                        savedCardStatus[0] == g_Menu->menuUnk2->cardStatus[0] &&
                        savedCardStatus[1] == g_Menu->menuUnk2->cardStatus[1]) {
                        MenuLoadCardChunk(card, i);
                        recordIndex = card * MENU_CARD_RECORD_COUNT + i;
                        func_801E78C8(recordIndex);
                        g_Menu->menuUnk2->records[recordIndex].unk58 = 1;
                        MenuRenderFrame();
                        if (g_Menu->menuUnk2->cardEnumerated[card] != 0) {
                            continue;
                        }
                        status = card + 1;
                    } else {
                        status = 2;
                    }
                    card = MENU_CARD_COUNT;
                    waited = 0;
                    break;
                }
                if (status == 0) {
                    for (; i < MENU_CARD_RECORD_COUNT; i++) {
                        g_Menu->menuUnk2->records[card * MENU_CARD_RECORD_COUNT + i].unk58 = 0;
                    }
                    g_Menu->menuUnk2->previousCardSlotCounts[card] = g_Menu->menuUnk2->cardSlotCounts[card];
                }
            }
            if (status == 0 && g_Menu->menuUnk2->cardSlotCounts[card] == 0) {
                for (i = 0; i < MENU_CARD_RECORD_COUNT; i++) {
                    g_Menu->menuUnk2->records[card * MENU_CARD_RECORD_COUNT + i].unk58 = 0;
                }
                g_Menu->menuUnk2->previousCardSlotCounts[card] = MENU_SLOT_NONE;
            }
        }
        if (status == 0) {
            MenuMarkSlotsWithGameSave(0);
            MenuMarkSlotsWithGameSave(1);
        }
    }
    if (status == 0) {
        if (rebuildWindow != 0) {
            g_Menu->pManager->characterWindowBuilt = 1;
        }
        if (g_Menu->pManager->shouldRenderCursors != 0 && g_Menu->pCursors->shouldUpdatePosition[0] != 0) {
            ((POLY_FT4*)(g_Menu->pCursors->renderContexts[0] * sizeof(POLY_FT4) + (mem_addr)g_Menu->pCursors))->x0 =
                g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot] * 2] + 8;
            ((POLY_FT4*)(g_Menu->pCursors->renderContexts[0] * sizeof(POLY_FT4) + (mem_addr)g_Menu->pCursors))->y0 =
                (s16)g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot] * 2] - 6;
            ((POLY_FT4*)(g_Menu->pCursors->renderContexts[0] * sizeof(POLY_FT4) + (mem_addr)g_Menu->pCursors))->x1 =
                g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot] * 2] + 0x18;
            ((POLY_FT4*)(g_Menu->pCursors->renderContexts[0] * sizeof(POLY_FT4) + (mem_addr)g_Menu->pCursors))->y1 =
                (s16)g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot] * 2] - 6;
            ((POLY_FT4*)(g_Menu->pCursors->renderContexts[0] * sizeof(POLY_FT4) + (mem_addr)g_Menu->pCursors))->x2 =
                g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot] * 2] + 8;
            ((POLY_FT4*)(g_Menu->pCursors->renderContexts[0] * sizeof(POLY_FT4) + (mem_addr)g_Menu->pCursors))->y2 =
                g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot] * 2] + 0xA;
            ((POLY_FT4*)(g_Menu->pCursors->renderContexts[0] * sizeof(POLY_FT4) + (mem_addr)g_Menu->pCursors))->x3 =
                g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot] * 2] + 0x18;
            ((POLY_FT4*)(g_Menu->pCursors->renderContexts[0] * sizeof(POLY_FT4) + (mem_addr)g_Menu->pCursors))->y3 =
                g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot] * 2] + 0xA;
        }
    }
    g_Menu->soundEffectsEnabled = 1;
    g_MenuCardCheckInterval = 0x1E;
    return waited;
}
#endif




s32 MenuIsSlotUsable(s32 a0) {
    MenuUnk2* pMenu = g_Menu->menuUnk2;
    s32 result = 1;
    s32 j;
    s32 idx = pMenu->selectedSlot;

    switch (a0) {
    case 0:
        if (pMenu->cardSlotCounts[0] != 0 || pMenu->cardSlotCounts[1] != 0) {
            j = g_MenuCardSlotOrder[idx];
            if (pMenu->cardStatus[j / MENU_CARD_RECORD_COUNT] != 0) {
                if (pMenu->slotRecordIndexes[j] != MENU_SLOT_NONE) {
                    break;
                }
            }
        }
        result = 0;
        break;
    case 1:
        if (pMenu->cardSlotCounts[0] != 0 || pMenu->cardSlotCounts[1] != 0) {
            j = g_MenuCardSlotOrder[idx];
            if (pMenu->cardStatus[j / MENU_CARD_RECORD_COUNT] != 0) {
                if (pMenu->slotRecordIndexes[j] != MENU_SLOT_NONE) {
                    if (pMenu->slotHasGameSave[j] != 0) {
                        break;
                    }
                }
            }
        }
        result = 0;
        break;
    case 2:
        j = g_MenuCardSlotOrder[idx];
        if (pMenu->cardStatus[j / MENU_CARD_RECORD_COUNT] == 0) {
            result = 0;
        }
        break;
    }
    if (result != 0) {
        g_Menu->cardSlotState = MENU_CARD_SLOT_STATE_READY;
    }
    /* keeping `idx` live here is what makes the allocator put the result flag in a2 */
    if (idx) {
        return result;
    }
    return result;
}

s32 MenuFindFirstValidSlot(s32 a0) {
    s32 result = MENU_SLOT_NONE;
    s32 searching = 1;
    s32 start;
    s32 limit;
    s32 i;
    s32 j;

    start = (g_Menu->menuUnk2->cardStatus[0] == 0) ? MENU_CARD_SLOT_COUNT : 0;
    limit = MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT;
    if (g_Menu->menuUnk2->cardStatus[1] == 0) {
        limit = MENU_CARD_SLOT_COUNT;
    }
    for (i = start; i < limit; i++) {
        if (!searching) {
            break;
        }
        switch (a0) {
        case 0:
            if (g_Menu->menuUnk2->cardSlotCounts[0] != 0 || g_Menu->menuUnk2->cardSlotCounts[1] != 0) {
                j = g_MenuCardSlotOrder[i];
                if (g_Menu->menuUnk2->cardStatus[j / MENU_CARD_RECORD_COUNT] != 0 && g_Menu->menuUnk2->slotRecordIndexes[j] != MENU_SLOT_NONE) {
                    result = i;
                    searching = 0;
                }
            } else {
                searching = 0;
            }
            break;
        case 1:
            if (g_Menu->menuUnk2->cardSlotCounts[0] != 0 || g_Menu->menuUnk2->cardSlotCounts[1] != 0) {
                j = g_MenuCardSlotOrder[i];
                if (g_Menu->menuUnk2->cardStatus[j / MENU_CARD_RECORD_COUNT] != 0 && g_Menu->menuUnk2->slotRecordIndexes[j] != MENU_SLOT_NONE &&
                    g_Menu->menuUnk2->slotHasGameSave[j] != 0) {
                    result = i;
                    searching = 0;
                }
            } else {
                searching = 0;
            }
            break;
        case 2:
            j = g_MenuCardSlotOrder[i];
            if (g_Menu->menuUnk2->cardStatus[j / MENU_CARD_RECORD_COUNT] != 0) {
                result = i;
                searching = 0;
            }
            break;
        }
    }
    g_Menu->cardSlotState = MENU_CARD_SLOT_STATE_READY;
    return result;
}
// PARKED 97.47%, 736 bytes / 184 insns = retail's size. The mirror of func_801CA1D4 with the
// same residual: case 1's {i + 3 value, menuUnk2 pointer} register swap. Ruled out: no or
// separate pointer locals, dropping the redundant i + 1 guards, a pointer local in case 0 or
// case 2.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801C9EF4);
#else
void func_801C9EF4(s32 a0, s32 a1) {
    MenuUnk2* pMenu;
    s32 i;
    s32 j;

    switch (a0) {
    case 0:
        for (i = a1; i + 3 < 0x1E; i += 3) {
            j = D_801E9828[i];
            if (g_Menu->menuUnk2->slotRecordIndexes[j] != 0xFF) {
                g_Menu->menuUnk2->selectedSlot = i + 3;
                break;
            }
        }
        if (i + 3 < 0x1E) {
            break;
        }
        i = g_Menu->menuUnk2->selectedSlot + 3;
        if (i < 0x1E) {
            if (i + 1 < 0x1E) {
                for (; i + 1 < 0x1E; i++) {
                    j = D_801E9820[i];
                    if (g_Menu->menuUnk2->slotRecordIndexes[j] != 0xFF) {
                        g_Menu->menuUnk2->selectedSlot = i + 1;
                        break;
                    }
                }
            }
        }
        break;
    case 1:
        i = a1;
        while (i + 3 < 0x1E) {
            pMenu = g_Menu->menuUnk2;
            j = D_801E9828[i];
            if (pMenu->slotRecordIndexes[j] == 0xFF || pMenu->slotHasGameSave[j] == 0) {
                i += 3;
                continue;
            }
            pMenu->selectedSlot = i + 3;
            break;
        }
        if (i + 3 < 0x1E) {
            break;
        }
        i = g_Menu->menuUnk2->selectedSlot + 3;
        if (i < 0x1E) {
            if (i + 1 < 0x1E) {
                while (i + 1 < 0x1E) {
                    pMenu = g_Menu->menuUnk2;
                    j = D_801E9820[i];
                    if (pMenu->slotRecordIndexes[j] == 0xFF || pMenu->slotHasGameSave[j] == 0) {
                        i++;
                        continue;
                    }
                    pMenu->selectedSlot = i + 1;
                    break;
                }
            }
        }
        break;
    case 2:
        if (g_Menu->menuUnk2->cardStatus[(a1 + 3) / 15] != 0) {
            i = a1 + 3;
            if (i < 0x1E) {
                g_Menu->menuUnk2->selectedSlot = i;
            } else {
                i = g_Menu->menuUnk2->selectedSlot + 3;
                if (i < 0x1E) {
                    if (i + 1 < 0x1E) {
                        g_Menu->menuUnk2->selectedSlot = i + 1;
                    }
                }
            }
        }
        break;
    }
}
#endif














// PARKED 96.84%, 684 bytes / 171 insns = retail's size. Residual: in case 1 the {i - 3 value,
// menuUnk2 pointer} registers are swapped (retail value a0, pointer a2 then a1; ours value a2,
// pointer a0), and case 0 phase 2's hit block is placed after case 2 instead of before it.
// Ruled out: separate or no pointer locals, for / while / if-else loop shapes, an explicit k =
// i - 3, a pointer local in case 0 or case 2 (those cross-jump and lose 2 insns); permuter 5
// min found nothing legitimate.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CA1D4);
#else
void func_801CA1D4(s32 a0, s32 a1) {
    MenuUnk2* pMenu;
    s32 i;
    s32 j;

    switch (a0) {
    case 0:
        for (i = a1; i - 3 >= 0; i -= 3) {
            j = D_801E9810[i];
            if (g_Menu->menuUnk2->slotRecordIndexes[j] != MENU_SLOT_NONE) {
                g_Menu->menuUnk2->selectedSlot = i - 3;
                break;
            }
        }
        if (i - 3 >= 0) {
            break;
        }
        i = g_Menu->menuUnk2->selectedSlot - 3;
        if (i >= 0) {
            for (; i - 1 >= 0; i--) {
                j = D_801E9818[i];
                if (g_Menu->menuUnk2->slotRecordIndexes[j] != MENU_SLOT_NONE) {
                    g_Menu->menuUnk2->selectedSlot = i - 1;
                    break;
                }
            }
        }
        break;
    case 1:
        i = a1;
        while (i - 3 >= 0) {
            pMenu = g_Menu->menuUnk2;
            j = D_801E9810[i];
            if (pMenu->slotRecordIndexes[j] == MENU_SLOT_NONE || pMenu->slotHasGameSave[j] == 0) {
                i -= 3;
                continue;
            }
            pMenu->selectedSlot = i - 3;
            break;
        }
        if (i - 3 >= 0) {
            break;
        }
        pMenu = g_Menu->menuUnk2;
        i = pMenu->selectedSlot - 3;
        if (i >= 0) {
            while (i - 1 >= 0) {
                pMenu = g_Menu->menuUnk2;
                j = D_801E9818[i];
                if (pMenu->slotRecordIndexes[j] == MENU_SLOT_NONE || pMenu->slotHasGameSave[j] == 0) {
                    i--;
                    continue;
                }
                pMenu->selectedSlot = i - 1;
                break;
            }
        }
        break;
    case 2:
        if (g_Menu->menuUnk2->cardStatus[(a1 - 3) / MENU_CARD_SLOT_COUNT] != 0) {
            i = a1 - 3;
            if (i >= 0) {
                g_Menu->menuUnk2->selectedSlot = i;
            } else {
                i = g_Menu->menuUnk2->selectedSlot - 3;
                if (i >= 0) {
                    if (i - 1 >= 0) {
                        g_Menu->menuUnk2->selectedSlot = i - 1;
                    }
                }
            }
        }
        break;
    }
}
#endif

// Moves the card-slot cursor down one slot. Cases 0 and 2 index the table and g_Menu->menuUnk2
// inline: a local there rotates the case 1 registers.
void func_801CA480(s32 a0, s32 a1) {
    MenuUnk2* pMenu;
    s32 i;
    s32 j;

    switch (a0) {
    case 0:
        for (i = a1; i + 1 < 0x1E; i++) {
            if (g_Menu->menuUnk2->slotRecordIndexes[D_801E9820[i]] != MENU_SLOT_NONE) {
                g_Menu->menuUnk2->selectedSlot = i + 1;
                break;
            }
        }
        break;
    case 1:
        i = a1;
        while (i + 1 < 0x1E) {
            pMenu = g_Menu->menuUnk2;
            j = D_801E9820[i];
            if (pMenu->slotRecordIndexes[j] == MENU_SLOT_NONE || pMenu->slotHasGameSave[j] == 0) {
                i++;
                continue;
            }
            pMenu->selectedSlot = i + 1;
            break;
        }
        break;
    case 2:
        if (g_Menu->menuUnk2->cardStatus[(a1 + 1) / MENU_CARD_SLOT_COUNT] != 0) {
            i = a1 + 1;
            if (i < 0x1E) {
                g_Menu->menuUnk2->selectedSlot = i;
            }
        }
        break;
    }
}





















// Moves the card-slot cursor up one slot. Case 0 indexes through the table inline:
// a `j` local there rotates the case 1 registers.
void func_801CA5F0(s32 a0, s32 a1) {
    MenuUnk2* pMenu;
    MenuUnk2* pMenuFirst;
    s32 j;
    s32 i;

    switch (a0) {
    case 0:
        for (i = a1; i - 1 >= 0; i--) {
            pMenuFirst = g_Menu->menuUnk2;
            if (pMenuFirst->slotRecordIndexes[D_801E9818[i]] != MENU_SLOT_NONE) {
                pMenuFirst->selectedSlot = i - 1;
                break;
            }
        }
        break;
    case 1:
        i = a1;
        while (i - 1 >= 0) {
            pMenu = g_Menu->menuUnk2;
            j = D_801E9818[i];
            if (pMenu->slotRecordIndexes[j] == MENU_SLOT_NONE || pMenu->slotHasGameSave[j] == 0) {
                i--;
                continue;
            }
            pMenu->selectedSlot = i - 1;
            break;
        }
        break;
    case 2:
        if (g_Menu->menuUnk2->cardStatus[(a1 - 1) / MENU_CARD_SLOT_COUNT] != 0) {
            i = a1 - 1;
            if (i >= 0) {
                g_Menu->menuUnk2->selectedSlot = i;
            }
        }
        break;
    }
}

















s32 MenuHandleCardSlotInput(s32 a0) {
    s32 result;

    result = 0;
    switch (g_Menu->input) {
    case MENU_INPUT_CONFIRM:
        result = 1;
        break;
    case MENU_INPUT_BACK:
        result = 2;
        break;
    case MENU_INPUT_RIGHT:
        func_801C9EF4(a0, g_Menu->menuUnk2->selectedSlot);
        break;
    case MENU_INPUT_LEFT:
        func_801CA1D4(a0, g_Menu->menuUnk2->selectedSlot);
        break;
    case MENU_INPUT_DOWN:
        func_801CA480(a0, g_Menu->menuUnk2->selectedSlot);
        break;
    case MENU_INPUT_UP:
        func_801CA5F0(a0, g_Menu->menuUnk2->selectedSlot);
        break;
    }
    if (g_Menu->menuUnk2->selectedSlot != g_Menu->menuUnk2->previousSelectedSlot) {
        MenuUpdateCharacterWindow(g_Menu->menuUnk2->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot]],
            g_Menu->menuUnk2->slotHasGameSave[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot]]);
        g_Menu->menuUnk2->previousSelectedSlot = g_Menu->menuUnk2->selectedSlot;
    }
    return result;
}

void MenuBuildSaveTitleSlotNumber(u_char a0) {
    s32 n;
    s32 tens;

    n = a0 + 1;
    memcpy(g_Menu->menuUnk2->saveTitle, g_MenuSaveTitleTemplate, 0x1B);
    g_Menu->menuUnk2->saveTitle[0x1A] = 0x82;
    tens = n / 10;
    g_Menu->menuUnk2->saveTitle[0x1B] = tens + 0x4F;
    g_Menu->menuUnk2->saveTitle[0x1C] = 0x82;
    g_Menu->menuUnk2->saveTitle[0x1D] = n % 10 + 0x4F;
    g_Menu->menuUnk2->saveTitle[0x1E] = 0x81;
    g_Menu->menuUnk2->saveTitle[0x1F] = 0x40;
    g_Menu->menuUnk2->saveTitle[0x20] = 0;
    g_Menu->menuUnk2->saveTitle[0x21] = 0;
    strcat(g_Menu->menuUnk2->saveTitle, g_Menu->menuUnk2->saveTitleSuffix);
}
// Waits up to MENU_CARD_CHANGE_WAIT_FRAMES frames for the two card status bytes to
// change, rendering a frame each pass, and returns the confirm/back result.
u_char MenuWaitWindowInputOrCardChange(u_char a0) {
    u_char cardStatus[2];
    u_char result;
    u_char looping;
    u8 frames;

    cardStatus[0] = g_Menu->menuUnk2->cardStatus[0];
    cardStatus[1] = g_Menu->menuUnk2->cardStatus[1];
    looping = 1;
    if (g_MenuCardChangeDetectionEnabled != 0) {
        g_Menu->menuUnk2->cardPollMode = 2;
    }
    g_MenuWindowTextBackPressed = 0;
    result = 0;
    frames = MENU_CARD_CHANGE_WAIT_FRAMES;
    while (1) {
        if (a0 == 0) {
            g_Menu->pCursors->shouldRender[2] = 0;
            g_Menu->pCursors->shouldRender[3] = 0;
            if (g_Menu->input != MENU_INPUT_IDLE) {
                break;
            }
            frames -= 1;
            if (frames == 0) {
                break;
            }
        }
        MenuRenderFrame();
        if (a0 != 0 && g_MenuCardChangeDetectionEnabled != 0) {
            if (cardStatus[0] != g_Menu->menuUnk2->cardStatus[0]) {
                g_Menu->menuUnk2->cardEnumerated[0] = 0;
                g_Menu->input = MENU_INPUT_BACK;
                g_MenuCardSaveListStale = 1;
            }
            if (cardStatus[1] != g_Menu->menuUnk2->cardStatus[1]) {
                g_Menu->menuUnk2->cardEnumerated[1] = 0;
                g_Menu->input = MENU_INPUT_BACK;
                g_MenuCardSaveListStale = 1;
            }
        }
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            looping = 0;
            break;
        case MENU_INPUT_BACK:
            result = 0;
            // Load-bearing order: with looping assigned last, gcc merges this arm's
            // tail into MENU_INPUT_CONFIRM's and the function comes out 4 bytes short.
            looping = 0;
            g_MenuWindowTextBackPressed = 1;
            break;
        case MENU_INPUT_LEFT:
            g_Menu->pCursors->shouldRender[2] = 1;
            g_Menu->pCursors->shouldRender[3] = 0;
            result = 1;
            break;
        case MENU_INPUT_RIGHT:
            g_Menu->pCursors->shouldRender[2] = 0;
            g_Menu->pCursors->shouldRender[3] = 1;
            result = 0;
            break;
        }
        if (!looping) {
            break;
        }
    }
    g_Menu->pCursors->shouldRender[2] = 0;
    g_Menu->pCursors->shouldRender[3] = 0;
    g_Menu->menuUnk2->cardPollMode = 0;
    return result;
}
u_char MenuLoadWindow2Text(u_char a0, u_char a1, u_char a2) {
    u_char result;

    MenuCreateWindow2Strings(a0);
    g_Menu->pCursors->shouldRender[3] = 1;
    result = MenuWaitWindowInputOrCardChange(a2);
    MenuFreeWindow2Strings();
    if (a1 != MENU_WINDOW_TEXT_NONE && result != 0) {
        MenuCreateWindow2Strings(a1);
        g_Menu->pCursors->shouldRender[3] = 1;
        result = MenuWaitWindowInputOrCardChange(a2);
        MenuFreeWindow2Strings();
    }
    return result;
}

void MenuResetSlotSelection(void) {
    g_Menu->menuUnk2->previousSelectedSlot = MENU_SLOT_NONE;
    g_Menu->menuUnk2->selectedSlot = 0;
    if (g_Menu->menuUnk2->cardStatus[0] == 0 && g_Menu->menuUnk2->cardStatus[1] != 0) {
        g_Menu->menuUnk2->selectedSlot = MENU_CARD_SLOT_COUNT;
    }
}

// The cell grid panel block g_Menu->pCellGrid points at: the row quad and the two
// strings MenuScrollCellGridRow draws, then the scroll that drives the quad's width.
// (misc4_260.c declares the same block locally; it is the same allocation.)
typedef struct {
    /* 0x000 */ POLY_F4 quads[2];          // The row quad, one per render context
    /* 0x030 */ POLY_FT4 glyphs12[12][2];  // A twelve glyph string, one prim per render context
    /* 0x3F0 */ POLY_FT4 glyphs2[2][2];    // A two glyph string
    /* 0x490 */ u8 unk490[0x320];
    /* 0x7B0 */ s32 scrollX;        // Grows by scrollStep per scroll frame, wraps past 0x100
    /* 0x7B4 */ s32 scrollStep;
    /* 0x7B8 */ u_char renderContext; // Picks this frame's prim out of every pair above
    /* 0x7B9 */ u8 unk7B9[3];
} MenuCellGridPanel; // Size: 0x7BC

extern s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, u16 x, u16 y, u16 scale);
extern void SoundPlaySoundEffectOnFreePair(s32 arg0);

// pCellGrid is a void*, so every access reloads and re-casts it: retail reloads it
// for each of the three colour bytes, so a pointer local must not be used here.
// Case 0 frees the panel, 1 builds it, 2 stops its scroll.
void MenuSetCellGridPanelState(u_char mode) {
    switch (mode) {
    case MENU_DATA_FREE:
        if (g_Menu->pManager->cellGridScrollState != 0) {
            g_Menu->pManager->cellGridScrollState = 0;
            MenuRenderFrame();
            HeapFree(g_Menu->pCellGrid);
        }
        break;
    case MENU_DATA_INITIALIZE:
        g_Menu->pCellGrid = HeapAlloc(sizeof(MenuCellGridPanel), 0);
        bzero(g_Menu->pCellGrid, sizeof(MenuCellGridPanel));
        // int-first address so the sum reaches $a0 as `addu a0,a0,v0`; every typed
        // spelling (`->quads[i]`, `quads + i`, a u8* base) gives the swapped operands
        // (measured: `&->quads[renderContext]` 99.96%, `->quads[renderContext].r0` 99.73%).
        SetPolyF4((POLY_F4*)(g_Menu->renderContext * sizeof(POLY_F4) + (s32)g_Menu->pCellGrid));
        (g_Menu->renderContext + ((MenuCellGridPanel*)g_Menu->pCellGrid)->quads)->r0 = 0xA0;
        (g_Menu->renderContext + ((MenuCellGridPanel*)g_Menu->pCellGrid)->quads)->g0 = 0xA0;
        (g_Menu->renderContext + ((MenuCellGridPanel*)g_Menu->pCellGrid)->quads)->b0 = 0;
        func_8002675C(g_Menu->resources, 0x160, ((MenuCellGridPanel*)g_Menu->pCellGrid)->glyphs12[0],
                      g_Menu->renderContext, 0xA0, 0x64, 0x1000);
        func_8002675C(g_Menu->resources, 0x161, ((MenuCellGridPanel*)g_Menu->pCellGrid)->glyphs2[0],
                      g_Menu->renderContext, 0xA0, 0x64, 0x1000);
        ((MenuCellGridPanel*)g_Menu->pCellGrid)->renderContext = *(u_char*)&g_Menu->renderContext;
        g_Menu->pManager->cellGridScrollState = 1;
        ((MenuCellGridPanel*)g_Menu->pCellGrid)->scrollStep = 8;
        SoundPlaySoundEffectOnFreePair((g_Menu->pSoundFile->sedId << 16) | 0xE0);
        SoundPlaySoundEffectOnFreePair((g_Menu->pSoundFile->sedId << 16) | 0xE1);
        SoundPlaySoundEffectOnFreePair((g_Menu->pSoundFile->sedId << 16) | 0x8F);
        break;
    case 2: // panel built, stop its scroll
        if (g_Menu->pManager->cellGridScrollState == 0) {
            break;
        }
        ((MenuCellGridPanel*)g_Menu->pCellGrid)->scrollX = 0x100;
        (((MenuCellGridPanel*)g_Menu->pCellGrid)->renderContext + ((MenuCellGridPanel*)g_Menu->pCellGrid)->quads)->r0 = 0;
        (((MenuCellGridPanel*)g_Menu->pCellGrid)->renderContext + ((MenuCellGridPanel*)g_Menu->pCellGrid)->quads)->g0 = 0xA0;
        (((MenuCellGridPanel*)g_Menu->pCellGrid)->renderContext + ((MenuCellGridPanel*)g_Menu->pCellGrid)->quads)->b0 = 0;
        g_Menu->pManager->cellGridScrollState = 2;
        break;
    }
}

// PARKED 98.76%, 264 bytes / 66 insns = retail's size. Residual: inBuf and outBuf sit in each
// other's frame slots (retail inBuf sp+0x10) and pEntry / offset swap $s0 / $s1. The body
// declares outBuf first because with retail's order gcc also saves &outBuf (272 bytes). Ruled
// out: merged / padded buffer arrays or structs, pointer-local, for / do / while / goto row
// loops, walking pEntry from a base pointer plus index (the lever that matched func_801CBA4C).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CB184);
#else
void func_801CB184(void) {
    u8 outBuf[0x14];
    u8 inBuf[0x14];
    u8* pIn;
    u8* pInOdd;
    StringEntry* pEntry;
    s32 offset;
    s32 j;

    pIn = inBuf;
    pInOdd = inBuf + 1;
    pEntry = g_GameState.strings;
    offset = 0;
    if (offset < 0x26C) {
    row:
        for (j = 0; j < 0x14; j += 2) {
            pIn[j] = ((u8*)pEntry)[j];
            pInOdd[j] = ((u8*)&g_GameState)[offset + j + 1];
            if (((u8*)pEntry)[j] == 0 && ((u8*)&g_GameState)[offset + j + 1] == 0) {
                break;
            }
        }
        SystemDecodeGlyphCodesN((u16*)inBuf, outBuf, j / 2);
        for (j = 0; j < 0x14; j++) {
            ((u8*)pEntry)[j] = outBuf[j];
        }
        pEntry++;
        offset += 0x14;
        if (offset < 0x26C) {
            goto row;
        }
    }
}
#endif


















void MenuApplySaveSlot(u32* pSrc) {
    int i;

    MenuSaveSlotReadGameState(pSrc, g_Menu->pDressingRoom);
    g_SpuChannelMask = *pSrc;
    for (i = 0; i < 0x10; i++) {
        g_BattleWordTable[i] = g_MenuBattleWordTableShadow[i];
    }
    func_801CB184();
}

// PARKED 99.31%, 1448 bytes / 362 insns = retail's size. Residual: retry and the hoisted -1
// (noFd) swap $s0 / $s1 (retail retry $s1, -1 $s0), and 'offset = 0' lands before the fd test
// instead of just before HeapAlloc's jal. Ruled out: no noFd local, separate counters per
// retry loop, while(1) loop shapes, statement order around the open loop, permuter 4 min.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CB304);
#else
u_char func_801CB304(void) {
    char path[0x40];
    s32 ready;
    u_char result;
    s32 repeat;
    s32 slot;
    s32 fd;
    s32 noFd;
    s32 fileFd;
    u_char retry;
    u_char card;
    u8* pBuffer;
    u8* pData;
    s32 offset;
    u_char sum;
    s32 count;

    result = 1;
    ready = 1;
    repeat = 1;
    MenuResetSlotSelection();
    while (repeat) {
        if (func_801C93A8() & 0xFF) {
            break;
        }
        if (ready) {
            if (g_Menu->pManager->window2StringsActive) {
                MenuFreeWindow2Strings();
            }
            ready = 0;
            g_Menu->pCursors->shouldRender[0] = 1;
        }
        if (!MenuIsSlotUsable(1)) {
            slot = MenuFindFirstValidSlot(1);
            g_Menu->menuUnk2->selectedSlot = slot;
            if (slot == MENU_SLOT_NONE) {
                g_Menu->pManager->shouldRenderCursors = 0;
                g_Menu->pManager->characterWindowBuilt = 0;
                g_Menu->cardSlotState = 1;
                g_Menu->pManager->characterWindowBuilt = 0;
                MenuLoadWindow2Text(0x62, MENU_WINDOW_TEXT_NONE, 0);
                result = 0;
                break;
            }
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        switch (MenuHandleCardSlotInput(1)) {
        case 1:
            g_Menu->pCursors->shouldUpdatePosition[0] = 0;
            g_Menu->menuUnk2->cardPollMode = 0;
            card = 0;
            if (g_Menu->menuUnk2->selectedSlot < MENU_CARD_SLOT_COUNT) {
                memcpy(path, &g_MenuCardPathPrefix0, 6);
            } else {
                memcpy(path, &g_MenuCardPathPrefix1, 6);
                card = 1;
            }
            strcat(path, g_Menu->menuUnk2->records[g_Menu->menuUnk2->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot]]].ids);
            if (MenuLoadWindow2Text(0x65, MENU_WINDOW_TEXT_NONE, 1) != 0) {
                goto cardRead;
            }
            g_Menu->menuUnk2->previousSelectedSlot = MENU_SLOT_NONE;
            goto updateCursor;
        cardReadFailed:
            close(fileFd);
            goto freeBuffer;
        cardChecksumOk:
            MenuLoadResourceSet(1);
            MenuApplySaveSlot((u32*)pData);
            MenuLoadResourceSet(0x11);
            goto freeBuffer;
        cardRead:
            MenuCreateWindow2Strings(0x3B);
            retry = 5;
            g_Menu->soundEffectsEnabled = 0;
            fd = -1;
            noFd = -1;
            do {
                fd = open(path, 1);
                if (fd == noFd) {
                    fd = 0;
                    MenuWaitCardOperationFrames(card);
                }
                fileFd = fd;
            } while (fd == 0 && --retry != 0);
            offset = 0;
            if (fd != 0) {
                g_Menu->pManager->shouldRenderCursors = 0;
                pBuffer = HeapAlloc(0x2100, 1);
                pData = pBuffer;
                g_Menu->pManager->characterWindowBuilt = 0;
                MenuSetCellGridPanelState(1);
                do {
                    MenuRenderFrame();
                    retry = 5;
                    do {
                        if (read(fd, pData, 0x100) != 0x100) {
                            fd = 0;
                            MenuWaitCardOperationFrames(card);
                        }
                    } while (fd == 0 && --retry != 0);
                    if (fd == 0) {
                        goto cardReadFailed;
                    }
                    offset += 0x100;
                    pData += 0x100;
                } while (offset < (g_Menu->menuUnk2->saveBlockCount << 13));
                close(fd);
                pData = pBuffer + 0x100;
                sum = 0;
                count = 0x1EFE;
                do {
                    sum += *pData++;
                } while (--count >= 0);
                if (sum == *pData) {
                    pData = pBuffer + 0x100;
                    goto cardChecksumOk;
                }
                fd = 0;
            freeBuffer:
                HeapFree(pBuffer);
            }
            MenuSetCellGridPanelState(2);
            MenuFreeWindow2Strings();
            if (fd != 0) {
                repeat = 0;
                g_Menu->soundEffectsEnabled = 1;
                MenuPlaySoundEffect(0x34);
                g_Menu->soundEffectsEnabled = 0;
                MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
            } else {
                MenuLoadWindow2Text(0x3E, MENU_WINDOW_TEXT_NONE, 0);
                g_Menu->menuUnk2->cardPollMode = 2;
            }
            MenuSetCellGridPanelState(0);
            g_Menu->menuUnk2->cardEnumerated[0] = 0;
            g_Menu->menuUnk2->cardEnumerated[1] = 0;
            g_Menu->menuUnk2->previousCardSlotCounts[0] = MENU_SLOT_NONE;
            g_Menu->menuUnk2->previousCardSlotCounts[1] = MENU_SLOT_NONE;
        updateCursor:
            g_Menu->pCursors->shouldUpdatePosition[0] = 1;
            break;
        case 2:
            repeat = 0;
            result = 0;
            g_Menu->soundEffectsEnabled = 1;
            break;
        }
    }
    g_Menu->menuUnk2->cardPollMode = 1;
    g_Menu->unk334 = 1;
    return result;
}
#endif













u_char MenuWaitForCardStatusChange(u_char a0) {
    MenuUnk2* pMenu;
    u8 prev[2];
    u_char changed;
    u_char result;

    prev[0] = g_Menu->menuUnk2->cardStatus[0];
    prev[1] = g_Menu->menuUnk2->cardStatus[1];
    MenuCreateWindow2Strings(a0 * 3 + 0x29);
    g_Menu->input = MENU_INPUT_IDLE;
    g_Menu->menuUnk2->cardPollMode = 2;
    result = 0;
    changed = 0;
    while (g_Menu->input == MENU_INPUT_IDLE) {
        MenuRenderFrame();
        pMenu = g_Menu->menuUnk2;
        if (prev[0] != pMenu->cardStatus[0] || prev[1] != pMenu->cardStatus[1]) {
            changed = 1;
            break;
        }
    }
    MenuFreeWindow2Strings();
    if (changed == 0) {
        result = MenuLoadWindow2Text(0x2F, MENU_WINDOW_TEXT_NONE, 1);
    }
    return result;
}
u_char MenuFindFreeChunkIndex(u_char a0, u_char a1) {
    u_char found;
    int i;

    found = 0;
    if (a1 == MENU_CHUNK_INDEX_NONE) {
        for (i = 0; i < MENU_CARD_SLOT_COUNT; i++) {
            if (g_MenuCardChunkInUse[a0][i] == 0) {
                found = i;
                break;
            }
        }
        return found;
    }
    return a1;
}

extern int ArchiveGetDiscNumber(void);
extern int SystemEncodeGlyphCodes(u8* pInput, u16* pOutput);
extern u8 g_MenuSaveSlotForceDiscOne;

/* Header of a save slot (the first 0x24 bytes of the record
   MenuSaveSlotWriteGameState fills in): a per-party-slot character summary. */
typedef struct {
    /* 0x00 */ u32 spuChannelMask;
    /* 0x04 */ u16 hp[3];
    /* 0x0A */ u16 maxHp[3];
    /* 0x10 */ u8 mp[3];
    /* 0x13 */ u8 maxMp[3];
    /* 0x16 */ u8 level[3];
    /* 0x19 */ u8 unk19[3];
    /* 0x1C */ u8 characterIds[3];
    /* 0x1F */ u8 unk1F;
    /* 0x20 */ u8 unk20[3];
    /* 0x23 */ u8 index; // The chunk index this save is stored at on the card, as in MenuUnk2ImageChunk.index
} MenuSaveSlotHeader; // Size: 0x24

extern void MenuSaveSlotWriteGameState(MenuSaveSlotHeader* pSlot);

/* Best attempt: 98.01% (836 bytes = retail's exact size, 209 = 209 instructions;
   everything matches except that retail has the text walker in $s0 and the loop
   index in $s1 and this build mirrors them, which also puts the g_GameState
   address formation one statement earlier in the preheader).
   Re-measured this round: still 96.29% / 836 bytes / 209 insns, and the whole diff
   is the $s0/$s1 mirror plus the 4-instruction preheader order difference that
   follows from it: retail forms the walker's address (lui/addiu g_GameState) in
   the FIFTH preheader slot, this build in the FIRST, so the walker's live_length
   here is 36 where retail's position gives 32 - and 32 is inside the <= 34 window
   that would flip the pair. Measured this round, that window is NOT reachable from
   source order: moving `pText = (u8*)g_GameState.strings;` from after the three
   header stores to before them measures the same 96.29 with a byte-identical
   emission, because sched2 hoists the address (no dependencies) to the head of the
   block in both spellings. So the order is a consequence of the allocation, not a
   lever on it - do not spend a lane re-ordering the preheader.
   The mirror is DECIDED ARITHMETICALLY, not by spelling: gcc-2.6.0's global.c
   allocno_compare processes the callee-saved candidates in descending
   floor_log2(refs) * refs * 10000 / (live_length * size), and this body's two
   are 76 = the shared index (28 refs over 117 insns -> 2393) and 75 = the
   walker (11 refs over 36 insns -> 2291) per -da m.i.greg / m.i.lreg. For the
   walker to take $s0 first it needs live_length <= 34 (two instructions less)
   or 12 refs at live_length <= 37 (tools/rounds/levers.md
   a-a-near-miss-allocno-quotient records the same numbers). Its live range starts at the preheader
   lui/addiu, which loop.c hoists to the head of the block, so source order
   cannot move it: initialising the walker last in the preheader measures the
   same 96.29, and a separate per-loop index (which frees the walker into $s0
   upstream, at 95.93 with 68 differing lines) is the wrong structure -- retail
   reuses $s1 for the character loop and the text loop, so the index is ONE
   variable live across the SystemEncodeGlyphCodes call. Also measured dead:
   an indexed access (&g_GameState.strings[i] inside the loop) at 93.67% /
   852 bytes / 213 insns, and declaring the walker before the index (no change).
   Two earlier residuals are GONE by using the shape below, so do not redo them:
   - mp/maxMp are BYTE loads in retail (0x2BC/0x2BE) while GameCharacter
     declares them u_short; the only spelling that folds to retail's per-site
     lui at / addu at / lbu is a member access on the declared type, i.e.
     unk54[-4] / unk54[-2] (0x54-4 = 0x50). Retyping the header is not an
     option: field/party/stats matches on the u_short form.
   - the copy loop counter must be its OWN variable (n below): sharing one `i`
     with the later loops makes it live across the calls, so it takes a saved
     register where retail uses $a1.
   Structure notes: MenuSaveSlotHeader* (a0), one dead parameter (a1) and a byte
   (a2) dropped into header 0x23; ends by writing the disc number to
   g_GameState+0x19D4 and calling MenuSaveSlotWriteGameState + func_801CB184.
   The text loop is over g_GameState.strings (31 entries of 0x14 = StringEntry),
   zero-filling a 0x14-byte out buffer (byte arrays, so the zero fill is sb),
   calling SystemEncodeGlyphCodes and copying the buffer back; the "id == 0xFF"
   arm is out of line at the end of the body (beq to it). Fixed-width copy of
   0x10 halfwords from g_BattleWordTable to g_MenuBattleWordTableShadow at the top. */
// Fills the save-slot header from the party and writes the game state out. The name
// strings are reached through a base pointer indexed per iteration: that makes the
// walker a loop-reduced giv, initialised where retail has it.
void func_801CBA4C(MenuSaveSlotHeader* pSlot, s32 unused, u8 index) {
    u8 inBuf[0x14];
    u8 outBuf[0x14];
    u8* pText;
    StringEntry* pStrings;
    s32 i;
    s32 j;
    s32 n;
    s32 discNumber;

    for (n = 0; n < 0x10; n++) {
        g_MenuBattleWordTableShadow[n] = g_BattleWordTable[n];
    }
    for (i = 0; i < 3; i++) {
        if (g_Menu->pManager->currentCharacterIDs[i] != 0xFF) {
            pSlot->characterIds[i] = g_Menu->pManager->currentCharacterIDs[i];
            pSlot->hp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].hp;
            pSlot->maxHp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].maxHp;
            pSlot->mp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].unk54[-4];
            pSlot->maxMp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].unk54[-2];
            pSlot->level[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].level;
            pSlot->unk19[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].unk63;
        } else {
            pSlot->characterIds[i] = 0xFF;
        }
    }
    pSlot->spuChannelMask = g_SpuChannelMask;
    pSlot->unk1F = 0;
    pSlot->index = index;
    pStrings = g_GameState.strings;
    for (i = 0; i < 0x1F; i++) {
        pText = (u8*)&pStrings[i];
        for (j = 0; j < 0x14; j++) {
            inBuf[j] = pText[j];
            outBuf[j] = 0;
        }
        SystemEncodeGlyphCodes(inBuf, (u16*)outBuf);
        for (j = 0; j < 0x14; j++) {
            pText[j] = outBuf[j];
        }
    }
    if (g_MenuSaveSlotForceDiscOne == 0) {
        discNumber = ArchiveGetDiscNumber() - 1;
    } else {
        discNumber = 1;
    }
    g_GameState.fieldScriptMemory[0x52] = discNumber;
    MenuSaveSlotWriteGameState(pSlot);
    func_801CB184();
}











// The card submenu's save routine: writes the game under a temp name, then renames
// it over the slot's file. The reopen and rename retry loops must not erase inside
// the loop: a second use of &path there gets it hoisted into a register.
u_char func_801CBD90(u_char a0) {
    char newPath[0x40];
    char path[0x40];
    MenuCardPrefix prefix;
    char chunkDigit[0x10];
    u_char arg0;
    s32 repeat;
    s32 fileFd;
    u_char ready;
    u_char result;
    u_char chunkIndex;
    u_char freeChunk;
    u_char card;
    u_char ok;
    u_char retry;
    u_char textId;
    s32 slot;
    s32 recordIndex;
    s32 fd;
    u8* pBuffer;
    u8* pData;
    u8* pSum;
    s32 offset;
    u_char sum;
    s32 count;

    arg0 = a0;
    chunkIndex = MENU_CHUNK_INDEX_NONE;
    ready = 1;
    repeat = 1;
    result = 0;
    MenuResetSlotSelection();
    while (repeat) {
        if (func_801C93A8() & 0xFF) {
            result = 1;
            break;
        }
        if (ready) {
            if (g_Menu->pManager->window2StringsActive) {
                MenuFreeWindow2Strings();
            }
            ready = 0;
            g_Menu->pCursors->shouldRender[0] = 1;
        }
        if (!MenuIsSlotUsable(2)) {
            slot = MenuFindFirstValidSlot(2);
            g_Menu->menuUnk2->selectedSlot = slot;
            if (slot == MENU_SLOT_NONE) {
                MenuLoadWindow2Text(0xAC, MENU_WINDOW_TEXT_NONE, 0);
                break;
            }
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        switch (MenuHandleCardSlotInput(2)) {
        case 1:
            g_Menu->pCursors->shouldUpdatePosition[0] = 0;
            g_Menu->menuUnk2->cardPollMode = 0;
            ok = 1;
            if (g_Menu->menuUnk2->selectedSlot < MENU_CARD_SLOT_COUNT) {
                memcpy(&prefix, &g_MenuCardPathPrefix0, 6);
                card = 0;
            } else {
                memcpy(&prefix, &g_MenuCardPathPrefix1, 6);
                card = 1;
            }
            if (g_Menu->menuUnk2->cardErrorCodes[card] == -2) {
                if (MenuWaitForCardStatusChange(card) == 0) {
                    g_Menu->pCursors->shouldUpdatePosition[0] = 1;
                    break;
                }
                MenuCreateWindow2Strings(0x26);
                if (format((char*)&prefix) != 0) {
                    MenuFreeWindow2Strings();
                    MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                } else {
                    ok = 0;
                    MenuFreeWindow2Strings();
                    repeat = 0;
                }
            }
            if (ok) {
                recordIndex = g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot];
                if (g_Menu->menuUnk2->slotRecordIndexes[recordIndex] != MENU_SLOT_NONE) {
                    if (g_Menu->menuUnk2->slotHasGameSave[recordIndex] != 0) {
                        if (MenuLoadWindow2Text(0x38, MENU_WINDOW_TEXT_NONE, 1)) {
                            strcpy(path, (char*)&prefix);
                            strcat(path, (char*)g_Menu->menuUnk2->records[g_Menu->menuUnk2->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot]]].ids);
                            erase(path);
                            chunkIndex = (g_Menu->menuUnk2->chunks + g_Menu->menuUnk2->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot]])->index;
                        } else {
                            ok = 0;
                            g_Menu->menuUnk2->previousSelectedSlot = MENU_SLOT_NONE;
                        }
                    } else {
                        MenuLoadWindow2Text(0xC4, MENU_WINDOW_TEXT_NONE, 0);
                        g_Menu->pCursors->shouldUpdatePosition[0] = 1;
                        break;
                    }
                } else if (MenuLoadWindow2Text(0x5F, MENU_WINDOW_TEXT_NONE, 1) == 0) {
                    ok = 0;
                    g_Menu->menuUnk2->previousSelectedSlot = MENU_SLOT_NONE;
                }
            }
            if (ok == 0) {
                goto updateCursor;
            }
            g_Menu->pManager->shouldRenderCursors = 0;
            g_Menu->pManager->characterWindowBuilt = 0;
            g_Menu->menuUnk2->previousSelectedSlot = MENU_SLOT_NONE;
            g_Menu->menuUnk2->previousCardSlotCounts[0] = MENU_SLOT_NONE;
            g_Menu->menuUnk2->previousCardSlotCounts[1] = MENU_SLOT_NONE;
            freeChunk = MenuFindFreeChunkIndex(card, chunkIndex);
            chunkDigit[0] = freeChunk + 0x30;
            chunkDigit[1] = 0;
            strcpy(newPath, (char*)&prefix);
            strcpy(path, (char*)&prefix);
            retry = 3;
            strcat(newPath, (char*)g_Menu->menuUnk2->gameSerialCode);
            strcat(newPath, chunkDigit);
            strcat(path, (char*)D_801C50B8);
            MenuCreateWindow2Strings(0x32);
            g_Menu->soundEffectsEnabled = 0;
            erase(path);
            while (1) {
                fd = open(path, (g_Menu->menuUnk2->saveBlockCount << 16) | 0x200);
                if (fd == -1) {
                    fd = 0;
                    MenuWaitCardOperationFrames(card);
                } else {
                    fileFd = fd;
                }
                if (fd != 0) {
                    break;
                }
                retry--;
                if (retry == 0) {
                    break;
                }
            }
            close(fileFd);
            if (fd == 0) {
                goto freeWindow;
            }
            retry = 3;
            while (1) {
                fd = open(path, 2);
                if (fd == -1) {
                    fd = 0;
                    MenuWaitCardOperationFrames(card);
                }
                if (fd != 0) {
                    break;
                }
                retry--;
                if (retry == 0) {
                    break;
                }
            }
            if (fd == 0) {
                erase(path);
            }
            MenuRenderFrame();
            if (fd == 0) {
                goto freeWindow;
            }
            MenuBuildSaveTitleSlotNumber(freeChunk);
            retry = 3;
            while (1) {
                if (write(fd, g_Menu->menuUnk2->saveFileMagic, 0x100) == -1) {
                    fd = 0;
                    MenuWaitCardOperationFrames(card);
                }
                if (fd != 0) {
                    break;
                }
                retry--;
                if (retry == 0) {
                    break;
                }
            }
            if (fd == 0) {
                close(fd);
                erase(path);
                goto freeWindow;
            copyFailed:
                close(fileFd);
                strcpy(path, (char*)&prefix);
                strcat(path, (char*)D_801C50B8);
                erase(path);
                goto freeBuffer;
            }
            offset = 0x100;
            pBuffer = HeapAlloc(0x1F00, 1);
            bzero(pBuffer, 0x1F00);
            pData = pBuffer;
            func_801CBA4C((MenuSaveSlotHeader*)pBuffer, card, freeChunk);
            pSum = pBuffer;
            sum = 0;
            count = 0x1EFE;
            do {
                sum += *pSum++;
            } while (--count >= 0);
            *pSum = sum;
            MenuSetCellGridPanelState(1);
            do {
                MenuRenderFrame();
                retry = 3;
                while (1) {
                    if (write(fd, pData, 0x100) != 0x100) {
                        fd = 0;
                        MenuWaitCardOperationFrames(card);
                    }
                    if (fd != 0) {
                        break;
                    }
                    retry--;
                    if (retry == 0) {
                        goto copyFailed;
                    }
                }
                offset += 0x100;
                pData += 0x100;
            } while (offset < (g_Menu->menuUnk2->saveBlockCount << 13));
            close(fd);
            strcpy(path, (char*)&prefix);
            strcat(path, (char*)D_801C50B8);
            retry = 3;
            while (1) {
                if (rename(path, newPath) == 0) {
                    fd = 0;
                    MenuWaitCardOperationFrames(card);
                }
                if (fd != 0) {
                    break;
                }
                retry--;
                if (retry == 0) {
                    break;
                }
            }
            if (fd == 0) {
                erase(path);
            }
        freeBuffer:
            HeapFree(pBuffer);
        freeWindow:
            MenuFreeWindow2Strings();
            MenuSetCellGridPanelState(2);
            if (fd != 0) {
                g_Menu->soundEffectsEnabled = 1;
                MenuPlaySoundEffect(0x34);
                g_Menu->soundEffectsEnabled = 0;
                MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
            } else {
                MenuLoadWindow2Text(0x35, MENU_WINDOW_TEXT_NONE, 0);
            }
            MenuSetCellGridPanelState(0);
            g_Menu->menuUnk2->cardPollMode = 2;
            while (g_Menu->cardCheckTimer != 1) {
                MenuRenderFrame();
            }
            g_Menu->menuUnk2->cardEnumerated[0] = 0;
            g_Menu->menuUnk2->cardEnumerated[1] = 0;
        updateCursor:
            g_Menu->pCursors->shouldUpdatePosition[0] = 1;
            g_Menu->soundEffectsEnabled = 1;
            if (arg0 != 0) {
                break;
            }
        case 2:
            repeat = 0;
            break;
        }
    }
    g_Menu->menuUnk2->cardPollMode = 1;
    g_Menu->unk334 = 1;
    return result;
}

// The card submenu's save-copy routine: copies the selected slot's file to the
// other card a 0x200 block at a time under D_801C50B8's temp name, then renames it.
// The DESTINATION card is otherCard = (selected card == 0); fd doubles as the
// success flag. ownCard is a two-word array because retail stores it with `sw` and
// reads it with `lbu`. The `copyFailed` block sits after the reopen loop because
// that is where retail lays it out.
u_char func_801CC6D8(void) {
    char otherPath[0x40];
    MenuCardPrefix otherPrefix;
    char ownPath[0x40];
    char tempPath[0x40];
    MenuCardPrefix ownPrefix;
    u8 block[0x200];
    u8 headerBlock[0x200];
    s32 ownCard[2];
    s32 otherCard;
    u_char ready;
    u_char result;
    u_char chunkMissing;
    u_char ok;
    u_char retry;
    u_char textId;
    u_char createTextId;
    u_char dupTextId;
    s32 repeat;
    s32 recordIndex;
    s32 slot;
    s32 fd;
    s32 fileFd;
    s32 destFd;
    s32 offset;
    s32 i;
    char *pTempName;
    s32 record;

    chunkMissing = 0;
    ready = 1;
    repeat = 1;
    result = 0;
    MenuResetSlotSelection();
    pTempName = tempPath;
    while (repeat) {
        if (func_801C93A8() & 0xFF) {
            result = 1;
            break;
        }
        if (ready) {
            if (g_Menu->pManager->window2StringsActive) {
                MenuFreeWindow2Strings();
            }
            ready = 0;
            g_Menu->pCursors->shouldRender[0] = 1;
        }
        if (!MenuIsSlotUsable(0)) {
            slot = MenuFindFirstValidSlot(0);
            g_Menu->menuUnk2->selectedSlot = slot;
            if (slot == MENU_SLOT_NONE) {
                g_Menu->pCursors->shouldRender[0] = 0;
                g_Menu->pManager->characterWindowBuilt = 0;
                MenuLoadWindow2Text(0x62, MENU_WINDOW_TEXT_NONE, 0);
                break;
            }
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        switch (MenuHandleCardSlotInput(0)) {
        case 1:
            g_Menu->pCursors->shouldUpdatePosition[0] = 0;
            g_Menu->menuUnk2->cardPollMode = 0;
            otherCard = (g_Menu->menuUnk2->selectedSlot / MENU_CARD_SLOT_COUNT) == 0;
            ok = 1;
            if (otherCard == 0) {
                textId = 0x47;
                createTextId = 0x4A;
                dupTextId = 0x4D;
            } else {
                textId = 0xBB;
                createTextId = 0xBE;
                dupTextId = 0xC1;
            }
            if (MenuLoadWindow2Text(textId, MENU_WINDOW_TEXT_NONE, 1) == 0) {
                ok = 0;
                g_Menu->menuUnk2->previousSelectedSlot = MENU_SLOT_NONE;
            }
            if (ok) {
                if (g_Menu->menuUnk2->cardStatus[otherCard] == 0) {
                    MenuCreateWindow2Strings(createTextId);
                    if (g_Menu->menuUnk2->cardStatus[otherCard] == 0) {
                        for (i = 0xB3; i != 0; i--) {
                            Vsync(0);
                        }
                        ok = 0;
                        repeat = 0;
                    }
                    MenuFreeWindow2Strings();
                }
                if (ok) {
                    if (g_MenuCardSlotTotals[otherCard] >= MENU_CARD_SLOT_COUNT) {
                        g_MenuCardSlotTotals[otherCard] = 0;
                        g_Menu->pManager->shouldRenderCursors = 0;
                        MenuLoadWindow2Text(0xAC, MENU_WINDOW_TEXT_NONE, 0);
                        ok = 0;
                        repeat = 0;
                    }
                }
            }
            if (ok) {
                otherCard = (g_Menu->menuUnk2->selectedSlot / MENU_CARD_SLOT_COUNT) == 0;
                if (otherCard != 0) {
                    memcpy(&ownPrefix, &g_MenuCardPathPrefix0, 6);
                    memcpy(&otherPrefix, &g_MenuCardPathPrefix1, 6);
                    ownCard[0] = 0;
                } else {
                    memcpy(&ownPrefix, &g_MenuCardPathPrefix1, 6);
                    memcpy(&otherPrefix, &g_MenuCardPathPrefix0, 6);
                    ownCard[0] = 1;
                }
                if (g_Menu->menuUnk2->cardErrorCodes[otherCard] == -2) {
                    if (MenuWaitForCardStatusChange(otherCard) != 0) {
                        MenuCreateWindow2Strings(0x26);
                        if (format((char*)&otherPrefix) != 0) {
                            MenuFreeWindow2Strings();
                            MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                        } else {
                            MenuFreeWindow2Strings();
                            ok = 0;
                        }
                    } else {
                        g_Menu->pCursors->shouldUpdatePosition[0] = 1;
                        break;
                    }
                }
                if (ok) {
                    for (i = 0; i < g_Menu->menuUnk2->cardSlotCounts[otherCard]; i++) {
                            if (strcmp(g_Menu->menuUnk2->records[g_Menu->menuUnk2->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot]]].ids,
                                    g_Menu->menuUnk2->records[otherCard * MENU_CARD_RECORD_COUNT + i].ids) == 0) {
                                i = MENU_SLOT_NONE;
                                break;
                            }
                    }
                    if (i == MENU_SLOT_NONE) {
                        MenuLoadWindow2Text(dupTextId, MENU_WINDOW_TEXT_NONE, 0);
                        ok = 0;
                    }
                }
                if (ok) {
                    MenuCreateWindow2Strings(0x41);
                    g_Menu->soundEffectsEnabled = 0;
                    g_Menu->pManager->shouldRenderCursors = 0;
                    g_Menu->pManager->characterWindowBuilt = 0;
                    g_Menu->menuUnk2->previousSelectedSlot = MENU_SLOT_NONE;
                    g_Menu->menuUnk2->previousCardSlotCounts[0] = MENU_SLOT_NONE;
                    g_Menu->menuUnk2->previousCardSlotCounts[1] = MENU_SLOT_NONE;
                    strcpy(ownPath, (char*)&ownPrefix);
                    strcpy(otherPath, (char*)&otherPrefix);
                    strcpy(pTempName, (char*)&otherPrefix);
                    recordIndex = g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot];
                    recordIndex = g_Menu->menuUnk2->slotRecordIndexes[recordIndex];
                    strcat(ownPath, g_Menu->menuUnk2->records[recordIndex].ids);
                    retry = 3;
                    recordIndex = g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot];
                    recordIndex = g_Menu->menuUnk2->slotRecordIndexes[recordIndex];
                    strcat(otherPath, g_Menu->menuUnk2->records[recordIndex].ids);
                    strcat(pTempName, D_801C50B8);
                    while (1) {
                        fd = open(ownPath, 1);
                        if (fd == -1) {
                            fd = 0;
                            MenuWaitCardOperationFrames(ownCard[0]);
                        }
                        if (fd != 0) {
                            break;
                        }
                        retry--;
                        if (retry == 0) {
                            break;
                        }
                    }
                    if (fd != 0) {
                        fileFd = fd;
                        retry = 3;
                        while (1) {
                            if (read(fd, headerBlock, 0x200) == -1) {
                                fd = 0;
                                MenuWaitCardOperationFrames(ownCard[0]);
                            }
                            if (fd != 0) {
                                break;
                            }
                            retry--;
                            if (retry == 0) {
                                close(fileFd);
                                goto copyDone;
                            }
                        }
                        erase(tempPath);
                        retry = 1;
                        while (1) {
                            destFd = open(tempPath, (headerBlock[3] << 16) | 0x200);
                            if (destFd == -1) {
                                fd = 0;
                                chunkMissing = 1;
                            }
                            if (fd != 0) {
                                break;
                            }
                            retry--;
                            if (retry == 0) {
                                close(fileFd);
                                break;
                            }
                        }
                        close(destFd);
                        if (fd != 0) {
                            retry = 3;
                            while (1) {
                                destFd = open(tempPath, 2);
                                if (destFd == -1) {
                                    fd = 0;
                                    MenuWaitCardOperationFrames(otherCard);
                                }
                                if (fd != 0) {
                                    break;
                                }
                                retry--;
                                if (retry == 0) {
                                    break;
                                }
                            }
                            if (fd == 0) {
                                close(fileFd);
                                erase(tempPath);
                                goto copyDone;
                            copyFailed:
                                close(fileFd);
                                close(destFd);
                                strcpy(pTempName, (char*)&otherPrefix);
                                strcat(pTempName, D_801C50B8);
                                erase(pTempName);
                                goto copyDone;
                            }
                            retry = 3;
                            while (1) {
                                if (write(destFd, headerBlock, 0x200) == -1) {
                                    fd = 0;
                                    MenuWaitCardOperationFrames(otherCard);
                                }
                                if (fd != 0) {
                                    break;
                                }
                                retry--;
                                if (retry == 0) {
                                    close(fileFd);
                                    close(destFd);
                                    destFd = 0;
                                    erase(tempPath);
                                    break;
                                }
                            }
                            offset = 0x200;
                            i = 0;
                            MenuSetCellGridPanelState(1);
                            while (1) {
                                MenuRenderFrame();
                                if (!i) {
                                    retry = 3;
                                    while (1) {
                                        if (read(fd, block, 0x200) != 0x200) {
                                            fd = 0;
                                            MenuWaitCardOperationFrames(ownCard[0]);
                                        }
                                        if (fd != 0) {
                                            break;
                                        }
                                        retry--;
                                        if (retry == 0) {
                                            break;
                                        }
                                    }
                                    if (fd == 0) {
                                        goto copyFailed;
                                    }
                                    i = 1;
                                } else {
                                    retry = 3;
                                    while (1) {
                                        if (write(destFd, block, 0x200) != 0x200) {
                                            fd = 0;
                                            MenuWaitCardOperationFrames(otherCard);
                                        }
                                        if (fd != 0) {
                                            break;
                                        }
                                        retry--;
                                        if (retry == 0) {
                                            break;
                                        }
                                    }
                                    if (fd == 0) {
                                        goto copyFailed;
                                    }
                                    i = 0;
                                    offset += 0x200;
                                    if (offset >= (headerBlock[3] << 13)) {
                                        break;
                                    }
                                }
                            }
                            close(destFd);
                            close(fd);
                            strcpy(pTempName, (char*)&otherPrefix);
                            strcat(pTempName, D_801C50B8);
                            rename(pTempName, otherPath);
                        }
                    }
                }
            }
        copyDone:
            if (ok) {
                MenuSetCellGridPanelState(2);
                MenuFreeWindow2Strings();
                if (fd != 0) {
                    g_Menu->soundEffectsEnabled = 1;
                    MenuPlaySoundEffect(0x34);
                    g_Menu->soundEffectsEnabled = 0;
                    MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                } else {
                    textId = 0xAC;
                    if (!chunkMissing) {
                        textId = 0x44;
                    }
                    MenuLoadWindow2Text(textId, MENU_WINDOW_TEXT_NONE, 0);
                }
                MenuSetCellGridPanelState(0);
                g_Menu->menuUnk2->cardPollMode = 2;
                while (g_Menu->cardCheckTimer != 1) {
                    MenuRenderFrame();
                }
                for (record = 0; record < MENU_CARD_RECORD_COUNT * MENU_CARD_COUNT; record++) {
                    g_Menu->menuUnk2->slotRecordIndexes[record] = MENU_SLOT_NONE;
                    g_Menu->menuUnk2->slotHasGameSave[record] = 0;
                    g_Menu->menuUnk2->records[record].unk58 = 0;
                }
                g_Menu->menuUnk2->cardEnumerated[0] = 0;
                g_Menu->menuUnk2->cardEnumerated[1] = 0;
                g_MenuCardSaveListStale = 1;
            }
                    g_Menu->pCursors->shouldUpdatePosition[0] = 1;
            g_Menu->soundEffectsEnabled = 1;
        case 2:
            repeat = 0;
            break;
        }
    }
    g_Menu->menuUnk2->cardPollMode = 1;
    g_Menu->unk334 = 1;
    return result;
}


