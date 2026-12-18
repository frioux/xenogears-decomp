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
/*
// PARK_LIVE: 99.70% 2084 bytes / 521 insns, retail 2084/521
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
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801C93A8);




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
// Best attempt: 96.74% (736 bytes = retail's EXACT size, 184 = 184 insns; 34 differing
// lines). 86.49 -> 96.74 this round with ONE change of shape, the same lever that took the
// sibling func_801CA480 from 86.47 to 95.71.
//
// THE LEVER: the two-test loops must be written as an INVERTED fail path with an explicit
// increment-and-continue, so that the store block lands physically INSIDE the loop's
// instruction range. gcc 2.6 has no alias analysis, so a store between a loop's top and
// its back edge makes the loop-invariant "lw 0x32C(g_Menu)" non-hoistable; that is exactly
// what retail shows in every two-test loop here (case 1 phase 1: hit block 0x5084 between
// the continue block 0x5078 and the test 0x508C). Case 1's phase 1 and phase 2 both became
// "while (cond) { pMenu = g_Menu->menuUnk2; j = D_801E98xx[i]; if (== 0xFF || hasGameSave
// == 0) { i += n; continue; } pMenu->selectedSlot = i + n; break; }" with the index the RAW
// parameter and "+n" the tested/stored value; both loops came out instruction-identical
// (case 1 phase 1 whole, including retail's loop-inversion copy "move a2,v1" and its
// separate a2 induction). Case 0 and case 2 keep the non-inverted forms and were already
// exact - do not touch them: their loops have a single test, retail hoists pMenu there too,
// and their hit blocks sit outside the loop range in both compiles.
// The earlier note on this function blamed "gcc 2.6 loop.c move_movables declining the hoist
// on its savings/register-pressure threshold" and the four siblings were parked on it. That
// reading was wrong: the hoist is alias-driven and the source shape controls it.
//
// NAMED RESIDUAL, 34 lines, no missing instruction: one register triple rotated in the LAST
// loop (case 1 phase 2). Retail keeps {value a0, pMenu a1, table biv a2}; this build emits
// {value a2, pMenu a0, table biv a1}, so the loop body is retail's line for line with a1/a2
// swapped and the induction +1 going to a2 instead of a0. Same rotation as func_801CA480
// (there: pMenu a1 vs a2), i.e. this build ranks the pointer biv above pMenu in local-alloc
// where retail ranks it below. Second difference: case 0's phase-2 hit block is emitted at
// +0x2a8 where retail has it at +0x258 (placement only - the shared store block; the branch
// targets are the only lines that differ in that hunk).
//
// ROUND 539: re-measured 96.74 / 736 bytes / 184 insns (the note holds). Both cheap
// spellings of the last-loop rotation are measured dead: a SECOND block-scoped pointer
// for phase 2's `g_Menu->menuUnk2` read (`MenuUnk2* pStepMenu;` used only in that loop,
// so the phase-1 pseudo and the phase-2 pseudo are separate allocnos - which is what
// retail's two different registers, pMenu a0 in phase 1 and a1 in phase 2, suggest) is
// 96.55% / 736 / 184 with 36 differing lines, i.e. the same rotation. The per-case
// variable split that DID flip the sibling func_801CA480's case-0/case-2 registers
// (see its note) does not transfer here, so read this triple as a quotient-closed
// caller-saved contest: retail hands a0/a1/a2 out in the order {store value, pMenu,
// table biv} and this build in the order {pMenu, table biv, store value}.
// Best attempt: 97.47% (736 bytes / 184 insns = retail's exact size and count; 28 differing lines,
// all of them in case 1 phase 2) - up from 96.74.
// Two fixes this round, both in case 2, which is now instruction-identical:
//   * the card array read is the TYPED field 'g_Menu->menuUnk2->cardStatus[...]', not
//     '((u8*)&...->cardStatus[0])[...]': the cast spelling makes gcc emit
//     'addu v0,v0,a2' (index first) where retail has 'addu v0,a2,v0' (base first).
//   * the +3 is inside the index expression, 'cardStatus[(a1 + 3) / 15]', with 'i = a1 + 3;'
//     as the first statement of the if body. That makes the magic-constant 'lui v0,0x8888'
//     the first insn of the case-2 block, so reorg pulls IT into the case-2 dispatch delay
//     slot (retail) instead of 'addiu a1,a1,3'.
// NAMED RESIDUAL 1 (26 of the 28 lines): case 1 phase 2's caller-saved triple is rotated.
// Retail: {store value i+1 -> a0, pMenu -> a1, table biv -> a2}; this build {pMenu -> a0,
// biv -> a1, value -> a2}. The loops are retail's line for line with a0/a1/a2 rotated, so
// it is an allocation order tie, not a shape one. Phase 1 of the same case gets a0/a1/a2
// exactly, and so does case 0, so it is the second (two-load) test that decides the pair.
// Tried previously and dead: pMenu local vs inline (77.27/83.27), a second block-scoped
// pointer for phase 2 only (96.55), per-case variable split (transfers to func_801CA480
// but not here), gcc-2.7.2-cdk (74.56), retail's own i-3 parameterization (92.84/84.65).
// Tried this round and dead: local declaration order (s32 i; s32 j; MenuUnk2* pMenu; = same
// 28 lines).
// NAMED RESIDUAL 2 (2 lines): case 0's phase-2 hit block ('j .L801CA1CC; sw v0,0x4F7C(a0)')
// is emitted after case 2 here (bne target +0x2a8, retail +0x258) instead of between the
// case-1 and case-2 blocks. Block placement only; both blocks are byte-identical.
// ROUND 606 re-measured 97.47% / 736 bytes / 184 insns = retail's EXACT size and count (XenoMenu260). Residual unchanged from the note above: case 1 phase 2's caller-saved rotation (retail value=a0, pMenu=a1, biv=a2; this build pMenu=a0, biv=a1, value=a2) plus case 0's exit-block placement. Cause read off the .s this round: retail's phase 2 allocates value FIRST (addiu a0,v1,4 at 0x50E4), then pMenu (lw a1,0x32C(a3) in-loop, reusing the dead i register) then the biv (a2), while a3 holds g_Menu across the loop; this build's pMenu/value pseudos are live across BOTH case-1 phases, so global alloc hands them one register each and phase 2 inherits phase 1's a0/a2 map. Measured dead this round: phase 2's 'j = D_801E9820[i]' before the pMenu load (97.41, worse). Previously dead: phase-2-only pointer (96.55), per-case split, declaration order, cdk (74.56).
// ROUND 641 re-measured 97.47% / 736 bytes / 184 insns = retail's EXACT size and count (XenoMenu260).
// Residual unchanged: case 1 phase 2's caller-saved rotation (retail {value a0, pMenu a1, biv a2},
// this build {pMenu a0, biv a1, value a2}) plus case 0's exit-block placement.
// NEW EVIDENCE (this round, -da -dl -dg on the unit's own cc1): the rotation is NOT a priority
// inversion. -dg dispositions read '71 in 4  72 in 5  73 in 4  74 in 5  75 in 2' and the
// post-allocation RTL of the phase-2 preheader is insn 534 'a3 = a0' (g_Menu dies there),
// insn 544 'a2 = v1 + 4' (the store value), insn 552 'a1 = v0 + v1' (the table biv) - retail's
// exact instruction order - so a0 IS free when the value is born and gcc still hands it a2:
// the qty already carries a2 out of another block and local-alloc's cross-block retention
// (a qty keeps its hard reg when still free) pins it. That is the same mechanism the
// phase-2-only-pointer spelling (96.55) attacked from the other side.
// Measured dead, do not retry: phase-2-only block-scoped pointer (96.55), the j load before the
// pMenu load (97.41), declaration order (byte-identical), per-case variable split, gcc-2.7.2-cdk
// (74.56), retail's own i-3 parameterization (92.84), 4-minute permuter (PERMUTER_NONE base=200
// best=200, 1713 iterations; the 97.37 body it found reads an uninitialised local, i.e. UB).
// ROUND 642 re-measured 97.47% / 736 bytes / 184 insns (XenoMenu260) - residual unchanged. The
// rotation survived both spellings that change WHICH loop owns the pMenu pseudo, so it is not
// pseudo sharing: phase 1 inline (pMenu local used only in phase 2, the mirror of what is parked)
// reads 97.29 / 736 / 184 with 30 differing lines, and phase 2 inline (pMenu local used only in
// phase 1, i.e. exactly retail's in-loop reload) reads 97.29 / 736 / 184 with 30 lines. In all
// three the phase-2 block assigns pMenu a0, biv a1, value a2 - the reverse of retail's
// {value a0, pMenu a1, biv a2} - so the order gcc considers the three qty's, not their identity,
// is what differs. Making the counter explicit ('k = i + 1; while (k < 0x1E) { ... k++; }' with the
// store 'pMenu->selectedSlot = k') is 96.30 / 736 / 184 with 32 lines and the same rotation.
// ROUND 664 re-measured 97.47% / 736 bytes / 184 insns = retail's EXACT size and count (XenoMenu260); residual unchanged (case 1 phase 2 caller-saved rotation {retail value a0, pMenu a1, biv a2} vs this build {pMenu a0, biv a1, value a2}, plus case 0 exit-block placement). Measured dead this round: the derived-giv spelling for(n = i+1; n < 0x1E; n++) with D_801E9820[n-1] and the store on n = 93.15% / 724 / 181 (loses three instructions: the n-1 index is not strength-reduced the way retail's sll a1,2 is); a one-iteration do-while barrier around the continue arm's i++ (levers.md a-do-while-around-the-arm-that-continues) is byte-identical at 97.47 / 736 / 184. The empty-barrier lever therefore does not re-rank this block, consistent with the -dg reading recorded above that the post-allocation RTL order is already retail's and only the three hard-reg names differ.
// ROUND 693 re-measured 97.47% / 736 bytes / 184 insns = retail's exact size and count (XenoMenu260);
// residual unchanged (case 1 phase 2 caller-saved rotation {retail value a0, pMenu a1, biv a2} vs this
// build {pMenu a0, biv a1, value a2}, plus case 0 exit-block placement). Measured dead this round:
// round 660's do-while barrier around an if ARM - one do-while wrapping case 1 phase 2's nested
// 'if (i < 0x1E) { if (i + 1 < 0x1E) { while ... } }' group - is BYTE-IDENTICAL at 97.47 / 736 / 184,
// so the barrier does not re-rank these three caller-saved allocnos.
// ROUND 733 re-measured 97.47% / 736 bytes / 184 insns = retail's EXACT size and count (XenoMenu260); residuals unchanged: (a) case 1 phase 2's caller-saved rotation - retail {value a0, pMenu a1, biv a2}, this build {value a2, pMenu a0, biv a1}; (b) case 0 phase 2's store block placed after case 2's head (same 2-insn placement residual as the sibling func_801CA1D4). NEW READING this round, from retail's own phase-2 preheader (0x50A8-0x50F4): it is monotone LOCAL-ALLOC 'lowest free register in program order' - 'addu a3,a0,zero' frees a0 for the value giv ('addiu a0,v1,4' at 0x50E4), the biv then takes a2 because a1 still holds i until the 'sll' at 0x50F0, and pMenu takes the just-dead a1 in the loop body. This build's value takes a2, which needs BOTH a0 and a1 live at the giv's birth, i.e. the same giv is a global allocno that keeps a2 from an earlier block rather than being placed here - the cross-block retention the sibling's -dg dump (round 641) names. So retail's hand-out is reachable only if the giv is born with a0 already dead, and no spelling moves the 'move a3,a0' copy (loop.c emits it at the preheader, after the giv) above the giv. MEASURED THIS ROUND, dead: the positive 'if (slotRecordIndexes[j] != 0xFF && slotHasGameSave[j] != 0) { store; break; } / i++;' form of the phase-2 loop = 91.74% / 728 bytes / 182 insns, 97 differing lines - it loses the two instructions of the inverted fail path (the store's own 'j end; sw v0,...' block disappears and the store is folded into the loop), so the fail-path shape is load-bearing and must stay. Previously dead: phase-2-only pointer (96.55), j load before the pMenu load (97.41), declaration order, per-case split, cdk (74.56), derived for-loop count (93.15), do-while barriers in both arms (byte-identical), 4-minute permuter (PERMUTER_NONE base=200 best=200; the 97.37 find reads an uninitialised local - UB).
/*
// PARK_LIVE: 97.47% 736 bytes / 184 insns, retail 736/184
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
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801C9EF4);














// Best attempt: 96.84% / 684 bytes / 171 insns = retail's EXACT size and count (50 differing
// lines) under XenoMenu260 (gcc-2.6.0 -O2). Structure is settled: each case is a step-3 search over
// the one s32 table D_801E9810/9818/9820/9828 (indices +0/+2/+4/+6) whose hit stores i - 3 (i - 1
// in phase 2), followed -- only when that search found nothing -- by a step-1 search, each phase
// guarded by BOTH `i >= 0` and `i - 1 >= 0` because retail emits both compares at all three sites.
// Case 2 is a flag test on cardStatus[i / MENU_CARD_SLOT_COUNT] plus the same clamp. func_801C9EF4
// is the ascending mirror (D_801E9828/9820, +3 then +1, `slti 0x1E`).
// Retail's own shapes are all in place; the two residuals are one allocator contest:
// (a) case 1's pMenu/value pair is MIRRORED - retail {value a0, pMenu a2, biv a3} in phase 1 and
//     {value a0, pMenu a1, biv a2} in phase 2, this build {value a2, pMenu a0, biv a3} and
//     {value a0, pMenu a2, biv a1}. Same class as the sibling func_801CA480's 26-line residual
//     (levers.md a-three-way-rotation / an-exact-refs-and-live-tie): the derived 'i - 3' giv and
//     the in-loop-loaded pMenu trade a0, and neither statement order nor a second pseudo moves it.
// (b) case 0 phase 2's hit block ('j end; sw v0,0x4F7C(a0)', 8 bytes) is emitted after case 2's
//     positive-arm store instead of just before case 2's head, so case 2 starts at +0x22C here
//     against retail's +0x234 and every branch target below it shifts by 8. Every variant measured
//     (with and without case 0's pointer local, with case 1 inline) places it there.
// ROUND 631 - THE PERMUTER FOUND A 97.37% BODY AND IT IS UNDEFINED BEHAVIOUR: base=257 best=167,
// 1412 iterations, one edit - wrap case 1's 'i = a1;' in `if (pMenu || g_Menu->menuUnk2) { i = a1; }
// else { i = a1; }`. That reads pMenu BEFORE its first assignment (an uninitialised local), gcc
// deletes the condition entirely (stream stays 171/684, no extra insn) but the pseudo's live range
// now starts above the loop, which drops its global-alloc priority below the counter's - and case 1
// PHASE 1 becomes INSTRUCTION-IDENTICAL (26 differing lines, 97.37%). Every honest substitute for
// that condition costs instructions and is worse: `g_Menu->menuUnk2 != NULL` 94.74 / 688 / 172,
// `a1 || g_Menu->menuUnk2` 90.99 / 724 / 181. So retail's phase-1 hand-out is reachable only
// through the UB read; do not ship it.
// MEASURED DEAD THIS ROUND on the 96.84 body (all XenoMenu260 = 2.6.0 -O2, retail 684/171):
// block-scoped `s32 value = a1 - 3` as case 1's own counter (the levers.md round-591 lever for the
// sibling) = 95.79 / 680 / 170 - loses the loop-inversion 'addiu v0,a1,-3' + 'move a0,v0' copy, the
// same instruction the sibling's split loses; a 'do { } while (0)' wrapper around case 1's
// assignment + loop = 95.82 / 688 / 172; the plain `for (i = a1; i - 3 >= 0; i -= 3)` form (which
// case 0 uses and matches with) = 91.32 / 676 / 169. Still standing from earlier rounds: per-case
// pointer locals byte-identical, declaration order byte-identical, case 0 phase 2 pointer-first
// 94.47, case 1 with no pointer local 95.97 / 688 / 172, gcc-2.7.2-cdk and plain 2.7.2 both worse,
// preset screened (2.6.0 -O2 is right).
// ROUND 641 re-measured 96.84% / 684 bytes / 171 insns = retail's EXACT size and count (XenoMenu260),
// 50 differing lines: (a) case 1 mirrored, (b) case 0 phase 2's exit block emitted after case 2
// instead of just before case 2's head, so every target below it shifts by 8 (same as the sibling).
// NEW EVIDENCE (this round): the mirror is CROSS-FUNCTION CONSISTENT, which is what makes it a
// source shape and not a tie - in case 0 phase 2 retail also keeps the STORE VALUE in a0
// ('addiu v0,a1,-3 / bltz v0 / move a0,v0' then 'sw a0,20348(a2)') with pMenu in a2 and the biv in
// a3, while this build gives the value a2 and pMenu a0. Retail puts the store value in the lowest
// caller-saved register in every loop of these two functions that was read (func_801C9EF4 case 0
// and case 1 x 2 phases, here case 0 and case 1 x 2 phases); a qty that local-alloc has already
// placed in a2 in an earlier block keeps
// a2 while it is free, so the value's reg is fixed before the loop's own block is reached. The
// sibling func_801C9EF4's -dg dump (its park note) shows the same pinning.
// 97.37% was reachable only through an uninitialised-local read (permuter find) - UB, not shippable.
// ROUND 661 re-parked unchanged: un-parked and re-measured 96.84% / 684 bytes / 171 insns (retail 684 / 171,
//  50 differing lines), so every number above still holds. ONE NEW SPELLING MEASURED, chasing the UB find's
//  mechanism (lengthen pMenu's live range above the loop so global-alloc demotes it below the value): case 1
//  phase 1 with `pMenu = g_Menu->menuUnk2;` hoisted ABOVE the while and the in-loop assignment dropped =
//  93.15% / 688 / 172, 91 differing lines. gcc keeps the hoisted load (one extra insn), so the range does grow
//  but the load is no longer inside the loop, which is what retail has; the UB read was free only because gcc
//  deleted the whole `if`. Direction closed - do not retry a hoisted pMenu load.
// ROUND 693 re-measured 96.84% / 684 bytes / 171 insns, retail's exact size and count (XenoMenu260), 50
//  differing lines: both residuals unchanged, and the case-1 mirror is now the SAME closed class as the
//  sibling func_801C9EF4's (retail {value a0, pMenu a2, biv a3} in phase 1, {value a0, pMenu a1, biv a2} in
//  phase 2, against {value a2, pMenu a0, biv a3} and {value a2, pMenu a0, biv a1} here; this build copies the
//  guard's `i - 3` into a2 where retail copies it into a0). Case 0 of both functions keeps retail's registers,
//  so the contest is case 1's pMenu-vs-value global-alloc order, which -dg evidence in the sibling note shows
//  is cross-block retention, not priority. Residual (b), case 0 phase 2's hit block emitted after case 2
//  instead of before its head, is 2 instructions of block placement and has survived every body shape.
// ROUND 733 re-measured 96.84% / 684 bytes / 171 insns = retail's EXACT size and count (XenoMenu260). Both residuals unchanged: (a) case 1's {value,pMenu,biv} triple rotated (retail {value a0, pMenu a2, biv a3} phase 1 and {value a0, pMenu a1, biv a2} phase 2, this build {value a2, pMenu a0, biv a3} / {value a2, pMenu a0, biv a1}); (b) case 0 phase 2's hit block placed after case 2 instead of before its head. The rotation is a global-alloc quotient, not a qty-order tie: -da in round 641 prints the phase-2 preheader RTL already in retail's order (a3=a0 g_Menu, a2=v1+4 store value, a1=v0+v1 biv) with a0 free, so the value giv loses a0 to the in-loop pMenu reload because pMenu's live_length inside the loop body is the shorter one and its quotient (floor_log2(refs)*refs/live_length) is the higher - raising the giv or shortening pMenu both need an instruction retail does not have. Measured dead across rounds 631-693 and not retried: block-scoped value counter (95.79), hoisted pMenu load (93.15), no pointer local (95.97), per-case pointer locals (byte-identical), declaration order (byte-identical), derived-count for-loop (91.32), cdk / plain 2.7.2 / 2.6.0 screens, 4-minute permuter (PERMUTER_NONE base=200 best=200; its 97.37 find reads an uninitialised pMenu - UB, not shippable).
/*
// PARK_LIVE: 96.84% 684 bytes / 171 insns, retail 684/171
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
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CA1D4);












// Best attempt: 95.71% (368 bytes = retail's exact size, 92 = 92 insns; 48 differing
// lines). 86.47 -> 95.71 this round.
//
// THE LEVER THAT CLOSED 5.2%: THE STORE BLOCK MUST SIT INSIDE THE LOOP'S LINEAR
// INSTRUCTION RANGE. gcc 2.6 has no alias analysis, so a store *physically* between
// the loop top and its back edge makes the loop-invariant "lw 0x32C(g_Menu)"
// non-hoistable (loop.c move_movables), which is what retail's case 1 shows: its hit
// block at 0x5578 sits between the continue block 0x5570 and the test 0x5580. Writing
// case 1 as an inverted fail path whose arm is "i++; continue;" and keeping the
// store/break AFTER it puts the store block in range: 86.47 -> 91.68 at 88 insns (the
// store still cross-jumped to case 2's). Spelling the index as retail's own raw
// "i = a1" with "i + 1" as the tested and stored value (instead of "i = a1 + 1" with
// "i < 0x1E") then reproduces retail's loop-inversion copy register a0 = v1, the
// separate a0 induction and retail's exact instruction count: 91.68 -> 95.71.
//
// Measured dead this round, all under 2.6.0 -O2: "i = a1 + 1" with the non-inverted
// && (85.82), the same with the inverted || (91.68), for (i = a1 + 1; i < 0x1E; i++)
// with a bare continue in the || arm (85.82), an if (i < 0x1E) do {} while (i < 0x1E)
// guard (identical to its while form), declaring pMenu after i/j (byte-identical), a
// case-1-only second pointer pSlotMenu (92.59 / 356 / 89), reading g_Menu->menuUnk2
// inline at all three sites (92.59 / 356 / 89), and j-before-pMenu in the loop body
// (95.58). Keep the shared pMenu local: it is the whole difference at case 1.
//
// NAMED RESIDUAL: one register pair swapped. Retail keeps pMenu in a1 and the table
// biv in a2; this build mirrors them, and since the same pseudo is shared by cases 0
// and 2 their rotation follows (case 0 retail: value a2 / const a3 / pMenu a0; here
// value a3 / const t0 / pMenu a2). pMenu's local-alloc priority is what disagrees;
// neither the declaration order nor a second variable moves it. The parked note that
// used to sit here blamed a loop.c savings threshold - that reading was wrong, the
// hoist is alias-driven and the source fixes it.
//
// MEASURED (round 539), the per-case-variable lever from levers.md
// (a-local-shared-by-two-blocks-is-one-global-allocno): retail's pMenu really is ONE
// VARIABLE PER CASE - it sits in a0 in case 0, a1 in case 1 and v1 in case 2, which one
// pseudo cannot produce. Giving each case its own block-scoped `MenuUnk2*` does land
// retail's hand-out at cases 0 and 2 exactly (case 0's store `sw a2,20348(a0)` and
// case 2's `sw a2,20348(a0)` become instruction-identical, and case 0's dispatch
// delay slot gains retail's `addiu a2,a1,1` and its `li a3,0xff`) but case 1 drops to
// 93.02% / 356 bytes / 89 insns: with the pseudo split, case 1's store block is no
// longer cross-jumpable with case 0's, so it leaves the loop's linear instruction
// range, the `lw 0x32C` hoist comes back and the continue arm loses retail's
// `j test / addiu value,value,1` pair. So the 95.71 body is the best trade: it buys
// case 1's shape with the shared pseudo and pays for it with the a1/a2 mirror. Also
// measured on the split body: case 1 as a non-inverted `!= 0xFF && hasGameSave != 0`
// is 85.27% / 364 bytes / 91 insns, worse.

// Best attempt: 95.76% (368 bytes = retail's exact size, 92 = 92 insns), up from 95.71:
// the TYPED subscript pMenu->cardStatus[i / MENU_CARD_SLOT_COUNT] (was a (u8*)&...cast)
// emits retail's base-FIRST addu v0,a2,v0 in case 2 - same lever as func_801CA5F0 (round 582).
// NAMED RESIDUAL: one register rotation, and it is a single root: the ONE shared pMenu pseudo
// spans all three cases, so global-alloc gives it a2 everywhere, while retail's per-case values
// sit in a0 (case 0, loaded in place over the dead g_Menu reg), a1 (case 1) and v1 (case 2, also
// in place). Cases 0 and 2 want a BLOCK-LOCAL pointer each; case 1 wants a loop-live one - which
// is exactly the per-case split, so retail's source IS the split.
// MEASURED THIS ROUND: the per-case split (pMenuFirst/pMenuLast) puts cases 0 and 2
// INSTRUCTION-IDENTICAL (incl. the store sw a2,20348(a0) / sw a1,20348(v1)) but case 1 drops to
// 3 insns short at 356 bytes / 89 insns / 93.13%: with its own allocno gcc emits the D_801E9820
// load BEFORE the in-loop 'lw 812(a3)', and lays the loop's bottom test inline in the continue arm
// (addiu val,val,1 / slti / beqz / j top) instead of retail's separate 'j test; addiu val,val,1' +
// hit block + test block. So the split body is 3 insns short but only ONE layout decision away.
// Also measured on the split body: case 1 as an explicit 'if (i+1 < 0x1E) do {...} while (i+1<0x1E)'
// is BYTE-IDENTICAL to the while form (89/356/93.13), so the rotation is not source-order reachable.
// Levers left for a later round: get case 1's own-allocno body to emit the pMenu load first (a
// sched2 swap) - the load order is the only instruction-order difference and it is what the loop
// layout follows.
// ROUND 588 re-measured all of the above from source and they hold: the shared-pseudo body is
// 95.76 / 368 / 92, the per-case split 93.13 / 356 / 89. Two cheap splits of the split body's
// case-1 residual, both dead:
//   * `for (i = a1; i + 1 < 0x1E; i++) { ... if (two-test) continue; ... }` = 85.38 / 364 / 91:
//     the for-increment gives the loop a second `addiu value,value,1` chain (3 copies of it) and
//     rotates pMenu to a3, so the while form is load-bearing.
//   * an empty `do { } while (0);` between `i++;` and `continue;` (the levers.md block-boundary
//     barrier, h-an-empty-do-while-is-a-load-hoist-barrier) is BYTE-IDENTICAL to the barrierless
//     split body, 93.13 / 356 / 89 / 49 lines: the hit/test merge is not a block-boundary question,
//     so the 3 missing insns are not reachable with that lever.
// Also dead on the 95.76 body, and worth knowing because its FUZZY SCORE RISES: case 2 with no `i`
// local (`cardStatus[(a1 + 1) / MENU_CARD_SLOT_COUNT]`, which is the spelling retail's own block
// order suggests - retail's case-2 block starts with the `lui v0,0x8888` of the divide) measures
// 96.25 / 376 / 94 / 82 differing lines: 4 instructions OVER retail, because the inline index is
// recomputed at each of the three uses (`addiu v0,a3,1` three times). Judge it dead by the size.
// ROUND 589: shared-pseudo body re-measured 95.76 / 368 / 92 (48 lines) and the per-case split
// 93.13 / 356 / 89 (49 lines); both notes hold. The split's 3-insn gap now has a NAMED cause and
// it is NOT the load order the note above proposed: with the split, case 0 and case 1 STILL get
// the same pair (pMenu a0, value a2), so their two hit blocks cross-jump into ONE tail block
// ('j end / sw a2,20348(a0)' targeted by both `bne`s); case 1's store leaves the loop, its continue
// arm folds into the loop's bottom test and retail's `j test` / `addiu value,value,1` + separate
// test block disappear. Retail's case 1 is {value a0, pMenu a1, biv a2} and this build's is
// {pMenu a0, biv a1, value a2}, so only a DIFFERENT hand-out for case 1 can stop the merge.
// Measured dead this round on the split body: putting `j = D_801E9820[i];` BEFORE the pMenu load in
// case 1's body is BYTE-IDENTICAL (356 / 89 / 93.13) - sched2 picks the loop's two-load order, so
// the brief's "the load order is the whole job" reading is not reachable from source order; an
// explicit `s32 next = i + 1; while (next < 0x1E) { ... i++; next++; ... }` = 91.99 / 352 / 88
// (value is still a2, and the loop loses one more insn); two separate `continue` arms (one per
// test) = 80.22 / 376 / 94.
// Best attempt: 96.30% (368 bytes = retail's exact size, 92 = 92 insns; 30 differing lines), up from 95.76.
// THE FIND THIS ROUND: case 0 must NOT share the pointer local with cases 1 and 2. Taking case 0 off the shared
// 'MenuUnk2* pMenu' (either as its own block-scoped pointer, or - byte-identical - as an inline
// g_Menu->menuUnk2 read at its two uses) makes case 0 INSTRUCTION-IDENTICAL: retail's dispatch-slot
// 'addiu a2,a1,1', its in-place 'lw a0,812(a0)', 'li a3,0xff' and 'sw a2,20348(a0)' all come back. One pMenu
// across all three cases is 95.76; this body is 96.30. So retail's per-case registers are at least partly the
// split, as the round-539 note said - but only case 0's half of it.
// Also measured (all XenoMenu260 = 2.6.0 -O2):
//   * case 2 with NO pointer local (g_Menu->menuUnk2 inline at both uses) = 93.13 / 356 bytes / 89 insns: case 2
//     becomes instruction-identical (lw v1,812(v1) in place over the dead g_Menu reg, sign in a0,
//     sw a1,20348(v1)) but case 1's store then merges with case 0's (both sw value a2,20348(pMenu a0)), the hit
//     block leaves the loop and 'j test / addiu value,value,1' disappear - the round-589 cross-jump exactly.
//     That is why case 2 must keep the shared pointer in this body.
//   * case 1 with its own pointer pseudo AND its own 'value' counter (value = a1 + 1; while (value < 0x1E)) =
//     91.99 / 352 / 88: the counter loses retail's loop-inversion 'move a0,v1' copy and the arm folds. So case
//     1's a0 value induction comes from the 'i + 1' spelling, not from a counter local.
//   * presets on this body: 2.7.2 94.39, 2.7.2-cdk 93.36, 2.6.0 -O3 96.30 (identical to -O2). No switch.
// NAMED RESIDUAL: (1) case 1's pMenu/biv pair is swapped - retail {value a0, pMenu a1, biv a2}, this build
// {value a0, pMenu a2, biv a1}; the a0 value induction is retail's and only the pMenu<->biv contest remains,
// not reachable by statement order (byte-identical) or a second pseudo (measured dead rounds 588/589 and above).
// (2) case 2's dispatch delay slot holds 'addiu a1,a1,1' here against retail's 'lui v0,0x8888' (this build's
// case-2 block is [addiu, lui, ori, mult], retail's [lui, ori, addiu, mult]) and its pMenu sits in a2 against
// retail's v1 - both are the shared-pseudo hand-out, and the one spelling that fixes them (inline case 2) breaks
// case 1, so 96.30 is the best trade found.
// ROUND 591 re-measured 96.30 / 368 / 92 from source (30 differing lines; the note above holds).
// The named next step (split case 2 too) was measured and it goes the WRONG WAY alone: with its own
// block-scoped pointer case 2 becomes instruction-identical (lw v1,812(v1) in place, sign in a0,
// sw a1,20348(v1)) but case 1's store cross-jumps with case 0's exactly as predicted - 93.13 / 356 / 89,
// 49 differing lines: the block leaves the loop and retail's separate 'j test' + 'addiu value,value,1' go.
// NEW FIND worth a later round: giving case 1 its OWN counter variable (block-scoped 's32 value = a1 + 1;',
// the value retail's hit store writes, distinct from case 0's 'i') instead of the shared 'i' DOES put that
// counter in retail's a0 and the table biv in retail's a2, so the per-case registers are real - but the
// body is 91 insns: retail's loop-inversion copy 'addiu v1,a1,1' + 'move a0,v1' is gone and the biv init
// uses the counter where retail uses the raw parameter (sll v0,a0,2 against retail's sll v0,a1,2), while
// pMenu lands in a2 against retail's a1. With case 2 split that body is 95.25 / 364 / 91; with the counter
// shared with case 0's 'i' it is also 95.25 / 364 / 91 but with the other pair right (counter a1, pMenu a0,
// biv a2). Block-scoping pMenu inside the while body is BYTE-IDENTICAL to the case-scoped form.
// So of retail's case-1 triple (value a0, pMenu a1, biv a2) the best body here holds two of the three, and
// which two depends on whether case 1's counter is shared with case 0; the missing instruction is loop.c's
// inversion copy, which no spelling tried so far re-creates.
// Best attempt: 99.13% (368 bytes = retail's EXACT size, 92 = 92 insns; 26 differing lines), up from
// 96.30 and 96.25. THE FIND (round 599): case 2 must be the NESTED-IF form with the +1 inline in the
// divide's index and the counter assigned as the FIRST statement of the if body -
//     if (pMenu->cardStatus[(a1 + 1) / MENU_CARD_SLOT_COUNT] != 0) { i = a1 + 1; if (i < 0x1E) {...} }
// - which is the same lever that closed the sibling func_801C9EF4's case 2: with the index expression
// computing the increment, the 0x88888889 'lui'/'ori' pair is the case-2 block's first insn, so reorg
// pulls the *lui* into the case-2 dispatch delay slot exactly as retail has it, and the single
// 'i = a1 + 1' keeps the one addiu retail has. (The bare-inline spelling with NO counter - the index
// recomputed at all three uses - is still dead at 376 bytes / 94 insns.) That one line of the block
// order was 4 of the 30 differing lines and 2.83 points.
// MEASURED DEAD THIS ROUND, on the 99.13 body (all XenoMenu260 = gcc-2.6.0 -O2, retail 368/92):
//   * THE NAMED UNTRIED SPLIT (case 1 given its own block-scoped pointer, case 2 keeping the local) =
//     93.13 / 356 / 89, 49 lines: EXACTLY the round-589/591 prediction - with its own allocno case 1
//     lands pMenu a0 like case 0's, the two hit stores become identical 'sw value,20348(pMenu)', they
//     cross-jump into one tail block outside the loop and retail's separate 'j test' /
//     'addiu value,value,1' disappear. The shared pseudo is load-bearing for case 1's shape.
//   * an empty 'do { } while (0);' between the in-loop 'pMenu = ...' and 'j = D_801E9820[i];' (the
//     block-boundary scheduling barrier) = BYTE-IDENTICAL, 92/368/96.30; sched2 owns that pair.
//   * pMenu shared by cases 0 AND 1 with case 2 inline = 99.08 / 368 / 92 / 30 lines: case 0 loses
//     retail's a2 dispatch copy (a3) and gains a t0 0xFF, case 2 does not improve. Worse.
//   * permuter, 3 min / 1249 iterations: PERMUTER_NONE base=80 best=80.
// NAMED RESIDUAL, 26 lines, no missing instruction and no size difference: (1) 21 of them are case 1's
// pMenu<->biv pair swapped - retail {value a0, pMenu a1, biv a2}, this build {value a0, pMenu a2,
// biv a1}; (2) 5 are case 2's register hand-out downstream of the same pseudo (g_Menu in v0 against
// retail's v1 which menuUnk2 then takes in place, sign in v1 against a0, store base a2 against v1).
// Both are one root: the single pMenu pseudo spans cases 1 and 2, and stretching it across case 2 is
// what makes it lose a1 to the loop's biv (levers.md: a pointer reused later in a function makes the
// pseudo span it and lose the ranking) - yet shortening it hands it a0 and destroys case 1. A per-case
// variable set is what retail's registers say, and it is 3 insns short; the shared pseudo is the best
// trade. Everything earlier in this note still holds.
// ROUND 609: re-measured 99.13 / 368 bytes / 92 insns (retail's exact size and count; 26 differing lines). The note above holds.
// NEW EVIDENCE, from the cc1 dumps (-dl and -dg on build/.dump.i, the recipe in levers.md): the whole residual is the
// contest between allocno 73 and allocno 74, and it is a 9 percent margin, not a fixed tie. 73 is pMenu, 'used 9 times
// across 21 insns; dies in 2 places; pointer'; 74 is loop.c's strength-reduced table biv, 'used 15 times across 32
// insns'. The -dg processing order is '75 101 132 71 74 73 ...', i.e. 71 (the i+1 counter) takes a0, 74 takes a1 and 73
// takes a2 - monotone in floor_log2(refs)*refs/live: 73 = 3*9/21 = 1.29 against 74 = 3*15/32 = 1.41. The flip needs one
// of: 73 at 10 refs (3*10/21 = 1.43), 73 live in 19 insns or fewer (27/19 = 1.42), or 74 at 7 refs or 36 insns live -
// every one of those four numbers is pinned by retail's own instruction stream, which this body already reproduces
// exactly, so the pair is unreachable from source while the byte count stays 368.
// MEASURED DEAD THIS ROUND, on the 99.13 body:
//   * swapping the loop body's two loads ('j = D_801E9820[i];' before 'pMenu = g_Menu->menuUnk2;') = 99.00 / 368 / 92,
//     and it DOES reorder the stream ('lw v0,0(a1)' before 'lw a2,812(a3)'), so the statement order is source-visible
//     here - the earlier 'sched2 owns that pair' reading came from a do-while barrier test and does not survive a plain
//     statement swap. Retail has the pMenu load first, so keep pMenu first.
//   * a hand-written table walk instead of the SR biv ('s32* pSlotIndex = D_801E9820 + a1;' then 'j = *pSlotIndex;' and
//     'pSlotIndex++;' in the continue arm) = 89.12 / 368 / 92 / 52 lines: it does give the biv a3 (fewer refs, as the
//     quotient wanted) but gcc hoists the whole address computation ABOVE the 'slti 0x1E' guard and the counter loses
//     retail's loop-inversion 'addiu v1,a1,1' + 'move a0,v1' copy, so it is not one whole instruction away.
//   * permuter, 3 min / 1592 iterations: PERMUTER_NONE base=80 best=80 (the second run on this body, both flat).
// ROUND 618: re-measured 99.13 / 368 bytes / 92 insns (retail's exact size and count, 26 differing
// lines) - the note above holds unchanged and the body is clean C (every local initialised on the path
// that reads it). THIRD 3-minute permuter run on this body: PERMUTER_NONE base=80 best=80, 1338
// iterations; three flat runs now, so the permuter is exhausted here.
// Both halves of the residual are the pair the round-609 cc1 dump pins (see levers.md
// an-exact-refs-and-live-tie / a-three-way-rotation): case 1's pMenu (allocno 73, 9 refs / 21 insns,
// quotient 1.29) against loop.c's strength-reduced table biv (74, 15 / 32, 1.41), and case 2's
// hand-out downstream of that same pseudo. The one spelling that fixes case 2 (inline
// g_Menu->menuUnk2 in both uses) shortens pMenu to case 1 alone, which hands it a0 - case 0's
// register - so the two hit stores cross-jump; measured 93.13 / 356 / 89.
// MEASURED THIS ROUND on the 99.13 body: case 2 with the increment hoisted above the pointer load
// (i = a1 + 1; pMenu = g_Menu->menuUnk2; if (pMenu->cardStatus[i / MENU_CARD_SLOT_COUNT] != 0)) =
// 96.30 / 368 / 92 / 30 lines: it pulls retail's lui v0,0x8888 out of the case-2 dispatch delay slot
// and leaves addiu a1,a1,1 after the mult, so the inline-index form is load-bearing. Nothing else in
// the note above changed.
// ROUND 627 (redo lane): un-parked, re-measured from source 99.13% / 368 bytes / 92 insns = retail's EXACT size and count, 26 differing lines - the allocno 73/74 pair described above, unchanged. lever.py a-global-allocno-priority-is settles it: 73 (pMenu, 3*9/21 = 1.29) needs 10 refs or live <= 19 insns and 74 (SR table biv, 3*15/32 = 1.41) needs 7 refs or live >= 36, and every one of those numbers is a function of the emitted code, which this body already matches instruction for instruction - so no spelling that keeps 368 bytes moves the pair. No fourth permuter run (three flat: 1249 / 1592 / 1338 iterations, all base=80 best=80).
/*
// PARK_LIVE: 99.13% 368 bytes / 92 insns, retail 368/92
void func_801CA480(s32 a0, s32 a1) {
    MenuUnk2* pMenu;
    s32 i;
    s32 j;

    switch (a0) {
    case 0:
        for (i = a1; i + 1 < 0x1E; i++) {
            j = D_801E9820[i];
            if (g_Menu->menuUnk2->slotRecordIndexes[j] != MENU_SLOT_NONE) {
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
        pMenu = g_Menu->menuUnk2;
        if (pMenu->cardStatus[(a1 + 1) / MENU_CARD_SLOT_COUNT] != 0) {
            i = a1 + 1;
            if (i < 0x1E) {
                pMenu->selectedSlot = i;
            }
        }
        break;
    }
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CA480);





















/* Best attempt: 96.14% (352 bytes / 88 insns = retail's EXACT size and instruction count) under
   XenoMenu260 (gcc-2.6.0). Residual is one caller-saved mirror plus one delay slot:
   (a) case 1 keeps pMenu in a2 and the strength-reduced &D_801E9818[i] biv in a1 where retail is
       the mirror (pMenu a1, biv a2). The loop's instruction order and shape are already retail's,
       so this is a pure caller-saved allocator tie. The shared case1+2 pMenu pseudo is
       LOAD-BEARING: splitting case 1 onto its own pointer gives pMenu a0 and re-breaks the loop
       (85 insns, 92.70), and splitting CASE 2 onto its own pointer does the same - measured round
       616 at 85 insns / 340 bytes / 92.82, where case 1's separate 'j end; sw 20348' store block
       cross-jumps away. Case 0's own pMenuFirst pointer is what made case 0 instruction-exact
       (95.51 -> 96.08), and the typed subscript pMenu->cardStatus[i / MENU_CARD_SLOT_COUNT] is
       what made case 2's arithmetic exact (96.08 -> 96.14).
   (b) case 2: reorg steals 'i = a1 - 1' into the switch's beq delay slot where retail has the
       divide constant's 'lui v0,0x8888' and does the addiu at the case head.
   Measured dead across rounds 580-616: pMenuLast split for case 1 (92.70) and for case 2 (92.82);
   declaration order (byte-identical); the loop's two statement orders swapped (96.00); the -1
   carried inside the index expression, cardStatus[(a1 - 1) / MENU_CARD_SLOT_COUNT] (it does move
   the lui into the slot but costs cases 0/1 two insns: 90 / 360 / 96.42); j = D_801E9818[i]
   inlined at both field uses (byte-identical); retail's own parameterisation i = a1 - 1 with
   index i + 1 (86 insns, 83.92 - gcc inverts the loop and loses the separate test block); a
   4-minute permuter run (PERMUTER_NONE base=200 best=200, 1713 iterations). Preset is right
   (2.6.0 -O2; -O3 84.60, -O1 61.64, 2.7.2 -O3 81.59, cdk -O2/-O3 81.59). The siblings
   func_801C9EF4, func_801CA1D4 and func_801CA480 carry the same case-1 and case-2 shapes - read
   func_801CA480's park, whose round-609 cc1 allocno dump proves the analogous pair unreachable
   at retail's byte count. */
// ROUND 643: re-measured 96.14 / 88 insns / 352 bytes from a clean unpark. NEW DEAD END: case 1's counter given its own local (s32 k in place of i) is BYTE-IDENTICAL - so the two switch arms' i pseudos are not one shared global allocno here, and the a1/a2 mirror is not a variable-sharing question on the counter. Retailed order in case 2 (lui 0x8888 first, addiu a1,a1,-1 second) is not reachable by source order: the -1 is a real variable at retail's byte count. Do not re-run the permuter (two runs, NONE).
// ROUND 663 re-measured 96.14 / 88 insns / 352 bytes = retail's exact size and count from a clean unpark - number current. NEW DEAD END: case 2 given its own s32 'slot' local (leaving i to cases 0/1) DOES move retail's lui 0x8888 into the beq delay slot, but it costs two instructions elsewhere (case 0 gains 'move a2,a1' and a duplicate addiu): 90 insns / 360 bytes / 96.42 - same 90/360/96.42 the round-616 in-expression variant measured, so that 2-insn price is the case-2-local family's, not the expression's. Everything else in the old note holds; two permuter runs are already on record (NONE).
// Best attempt: 99.09% (352 bytes / 88 insns = retail's EXACT size and instruction count) under XenoMenu260
// (gcc-2.6.0 -O2). Up from 96.14 this round.
// THE FIND: case 2 must be the SIBLING func_801CA480's nested-if form with the -1 INLINE in the divide's
// index and the counter assigned as the FIRST statement of the if body --
//     if (pMenu->cardStatus[(a1 - 1) / MENU_CARD_SLOT_COUNT] != 0) { i = a1 - 1; if (i >= 0) {...} }
// That single line of block order moves retail's 'lui v0,0x8888' into the case-2 dispatch delay slot (the
// body had 'addiu a1,a1,-1' there instead) and took the function from 96.14 to 99.09; it is the same lever
// that closed func_801CA480's case 2 (round 599). The earlier note's 'case 2's dispatch slot is unreachable'
// is dead - it was the in-expression spelling without the counter, not this one.
// NAMED RESIDUAL, 26 differing lines, two clusters, ONE root: the single pMenu pseudo spans cases 1 and 2.
//  (a) case 1: pMenu is in a2 and the loop.c table biv in a1, retail's mirror (pMenu a1, biv a2); the loop
//      shape, the counter a0 and g_Menu a3 are already retail's.
//  (b) case 2: g_Menu v0, sign v1, pMenu a2 against retail's v1 / a0 / v1 - i.e. the hand-out downstream of
//      that same allocno.
// MEASURED THIS ROUND, all on the new case-2 form:
//  * case 2 on its own pointer (pMenuLast) = 95.83 / 340 bytes / 85 insns. Case 2 then comes out
//    INSTRUCTION-EXACT (lui v1 / lw v1 / sra a0 / lw v1,812(v1) / sw a1,20348(v1)), which PROVES retail's
//    case-2 pointer is a separate allocno - but a case-1-only pMenu wins a0 over its own counter, its hit
//    store becomes case 0's 'sw v,20348(a0)' shape, the two hit blocks cross-jump and gcc folds the loop's
//    separate dec/test blocks away (exactly the 3-insn loss the sibling func_801CA480 measured).
//  * case 2 sharing case 0's pMenuFirst = 95.32 / 340 / 85: worse, the case-2 registers break again.
// So the shared case1+2 pseudo is the best trade and case 1's a1/a2 mirror is the price.
// WHY IT IS CLOSED: this is the func_801CA480 allocno pair, already read out of cc1 in round 609 - pMenu
// 1.29 (9 refs / 21 insns) against the StrengthReduce table biv 1.41 (15 / 32), and retail's own
// instruction stream pins both refs and live lengths (this body emits that stream instruction for
// instruction; only the register names differ). Closing it needs pMenu at 10 refs or live <= 19, or the biv
// at 7 refs, and each of those is one instruction retail does not have. Two 4-minute permuter runs on the
// older bodies came back base=best (NONE); no third run was spent on the arithmetic-closed pair.
// ROUND 681 (XenoMenu260 = gcc-2.6.0 -O2, re-measured from a clean unpark): the 99.09% body still measures
// 99.09 / 352 bytes / 88 insns (retail's exact size and count) / 26 differing lines, so the note above holds.
// NEW FIND - case 2 needs its pointer defined in the INNERMOST block, not at the case head and not folded into
// the test:
//     if (g_Menu->menuUnk2->cardStatus[(a1 - 1) / MENU_CARD_SLOT_COUNT] != 0) {
//         i = a1 - 1;
//         if (i >= 0) { pMenu = g_Menu->menuUnk2; pMenu->selectedSlot = i; }
//     }
// The test keeps the inline expression and the def is the pointer's ONLY use, so pMenu is a block-local pseudo
// there and case 2 comes out INSTRUCTION-EXACT (lui v1 / lw v1 / sra a0 / lw v1,812(v1) / sw a1,20348(v1) =
// retail's in-place reuse) at retail's 88 insns / 352 bytes: 99.01% / 22 differing lines. That beats the recorded
// case-2-own-variable split (95.83 / 340 / 85), which cost the three instructions case 1's hit store loses to the
// cross-jump with case 0, and it is not the sibling's dead 'case 2 with no pointer local' (where BOTH uses are
// inline). The body parked below is this 22-line one, not the 99.09 two-cluster one: one residual cluster and
// retail's byte count.
// RESIDUAL NOW: case 1 alone - this build {counter a2, biv a1, pMenu v1}, retail {counter a0, pMenu a1, biv a2},
// a three-way rotation with a0 left FREE. Case 0's pMenuFirst (a0) and all of case 2 are instruction-exact.
// CC1 ARITHMETIC for THIS function (fresh -da -dl -dg on the 99.09 body, not the sibling's numbers): priority list
// '75 98 125 76 71 130 73 126 78 74 108 72 123 92 89 102', pMenu = 'used 9 times across 20 insns; dies in 2
// places; pointer' -> 3*9/20 = 1.35 against loop.c's strength-reduced table biv '15 times across 28 insns' ->
// 3*15/28 = 1.61. pMenu needs ELEVEN refs (3*11/20 = 1.65; ten is 1.5 because floor_log2(10) is still 3) or a
// live range of 16 or less.
// MEASURED DEAD THIS ROUND (88 insns unless noted):
//  * the pointer's def moved AFTER the divide (an s32 idx = (a1 - 1) / MENU_CARD_SLOT_COUNT; local before it) =
//    BYTE-IDENTICAL 99.09 / 88 / 352: gcc's live length is a SUM OF BLOCK LENGTHS, so moving a def inside its own
//    block does not shorten it - the live-range half of that arithmetic is unreachable while pMenu is live in the
//    case-2 block at all.
//  * the def in the OUTER if block with the test inline = 95.23 / 340 / 85 insns: the two loads CSE into one
//    pointer live across the divide and gcc hoists g_Menu's load to the case head.
//  * a redundant second 'pMenu = g_Menu->menuUnk2;' before the store = BYTE-IDENTICAL (folded before allocation,
//    no ref gain), so the +2-refs side is not buyable from a no-op copy the way the round-670 lever buys one.
// NEXT LEVER: case 1 has a0 free, so its hand-out is no longer the shared-pseudo contest described above - push
// case 1's pointer to 11 refs, or find the spelling that puts the counter back in a0, and case 1 should fall.
// Two permuter runs (4 min each, NONE) are on record on the older bodies; no third was spent here.
/*
// PARK_LIVE: 99.01% 352 bytes / 88 insns, retail 352/88
void func_801CA5F0(s32 a0, s32 a1) {
    MenuUnk2* pMenu;
    MenuUnk2* pMenuFirst;
    s32 j;
    s32 i;

    switch (a0) {
    case 0:
        for (i = a1; i - 1 >= 0; i--) {
            pMenuFirst = g_Menu->menuUnk2;
            j = D_801E9818[i];
            if (pMenuFirst->slotRecordIndexes[j] != MENU_SLOT_NONE) {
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
                pMenu = g_Menu->menuUnk2;
                pMenu->selectedSlot = i;
            }
        }
        break;
    }
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CA5F0);

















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

/* Best attempt: 87.03% (272 bytes, 68 insns) under XenoMenu260 (gcc-2.6.0) against retail's
   264 / 66. The old body without the goto measures 87.02 / 268 / 67. THE FIND: the named
   residual of every earlier round is source-controllable after all. The odd byte's base is
   `lui %hi(g_GameState + 0x1)` / `addiu %lo(...)` in retail, rematerialised at the TOP OF
   EVERY ROW in the call-clobbered $t0; a plain `addiu` is hoistable where a `high` insn is
   not, so gcc 2.6 counted the pair as `symbol+1` folded onto the register that already holds
   &g_GameState (the strength-reduced row pointer), hoisted it, and it took a fifth callee-saved
   register. Spelling the ROW loop with a goto back edge - `offset = 0; if (offset < 0x26C) {
   row: ...; offset += 0x14; if (offset < 0x26C) goto row; }` - keeps loop.c off it: the
   lui/addiu pair now sits in the row body in $t0 exactly as retail has it, and the frame drops
   to retail's 0x58. levers.md g-which-four-invariants-are-hoisted, round 584 found this on the
   twin first.
   NAMED RESIDUAL, all of what is left: outBuf's address is live across the SystemDecodeGlyphCodesN
   call, so global-alloc puts it in a callee-saved register, where retail rematerialises it twice
   per row (`addiu a1,sp,40` before the jal, `addiu a0,sp,40` again for the copy-back). Saves are
   therefore $s0 outBuf, $s1 offset, $s2 row base, $s3 inBuf+1, $s4 inBuf against retail's four
   ($s0 row base, $s1 offset, $s2 inBuf+1, $s3 inBuf), i.e. +2 = the $s4 save/restore pair.
   Everything else is retail instruction for instruction, including both induction variables, the
   double lbu of each byte, the j::2 srl/sra pair and the copy-back walk, modulo caller-saved
   naming (retail's j is a0, this keeps it in a1). Measured this round, all with the goto:
   - the two inBuf stores as pIn[j] / pIn[j + 1] on ONE anchored pointer (`u8* pIn = inBuf;`, disp
     1 off the giv, no second pointer) = 86.17 / 252 / 63 with 4 saves: retail really does have two
     hoisted inBuf pointers, so this is 3 insns SHORT.
   - the plain inBuf[j] / inBuf[j + 1] index pair = 79.70 / 248 / 62: gcc then rematerialises all
     three addresses per row (retail's treatment of outBuf) but loses the inBuf pair as well.
   - `pOut = outBuf;` after the call, read as pOut[j] in the copy-back = byte-identical to this
     body (copy-propagated), so the outBuf slot is not reachable through a second pointer.
   Measured dead in earlier rounds: odd index as j + offset + 1 (86.86), odd read via
   &g_GameState.strings (byte-identical), a pOdd pointer local as the row body's first statement
   (86.94), and a permuter run whose only win moved pEntry's assignment into the break arm, where
   it is dead and uninitialised - wrong code, do not port. Preset is right (2.6.0 -O2 87.0, -O3
   87.02, 2.7.2 86.42, cdk rejects the body).
   TWIN: slus_006.64/system/temp3_b func_8001B970 is the same skeleton (terminator 0xF instead of
   0) and parks on the same outBuf-versus-inBuf slot tie. Whoever closes one closes both. */
//  ROUND 635 re-measured 87.03% / 272 bytes / 68 insns (retail 264 / 66). Every earlier note holds.
//  THE GAP IS EXACTLY ONE REGISTER AND IT IS A HOIST CHOICE, both directions measured this round:
//   * this body (two inBuf pointers + outBuf indexed) = 68 insns / 272 bytes: FIVE values cross the call
//     (pEntry, offset, inBuf, inBuf+1, &outBuf) and gcc 2.6.0 gives all five a register, spending the
//      $s4 save/restore pair. Retail's four are exactly {pEntry s0, offset s1, inBuf s3, inBuf+1 s2},
//     with &outBuf rematerialised twice per row (addiu a1,sp,40 at the jal, addiu a0,sp,40 after it).
//   * the EVEN destination written indexed instead (no pIn pseudo, case-0 lever from the twin) = 85.48 /
//     260 bytes / 65 insns with only FOUR saves, i.e. the 5 values fit but the register goes to &outBuf
//     instead of inBuf and retail's entry addiu s3,sp,16 (plus its per-row move) becomes addiu sp-relative.
//     So retail sits BETWEEN the two measured bodies: 65 + that one hoist = 66, and no spelling of the
//     copy loop moves WHICH sp-relative address wins.
//  MEASURED THIS ROUND, all XenoMenu260: a pointer local for the jal's out-buffer argument (pOut = outBuf;
//   the split is then pre-call, dies at the jal) = BYTE-IDENTICAL to this body (copy-prop + cse fold both
//   uses back to one (plus sp 40) pseudo); reaching the copy source through the inBuf+1 pointer
//   (pInOdd[0x17 + j]) = 84.73 / 248 / 62, gcc loses the strength reduction entirely. Earlier rounds
//   already measured byte-identical: pOut assigned after the call, a pDst walk, outBuf as a u16 array
//   (frame grows to 0x68), the plain both-indexed form (79.70), and one inBuf pointer with pIn[j+1]
//   (86.17 / 252 / 63, three short).
//  WHAT IS LEFT: retail's 66 = the 65-insn indexed body PLUS the inBuf hoist, so the only reachable
//   close is a compile where gcc hoists inBuf AND remats &outBuf; every spelling tried gives one or the
//   other. Do not re-measure the spellings above; the untried handles are a 2.7.2/cdk screen on the
//   65-insn indexed body (it has retail's four-save shape) and any construct that makes gcc spill the
//   out-buffer address instead of allocating it.
// ROUND 661 re-parked unchanged: un-parked and re-measured 87.03% / 272 bytes / 68 insns (retail 264 / 66); the one
//  residual is still the cross-call CSE of &outBuf. Confirmed in the asm this round: retail materialises it TWICE
//  (addiu a1,sp,40 as the decode's arg, addiu a0,sp,40 as the copy base) so it never lives across the jal; this
//  body forms it once at the inner loop's exit (reorg puts it in the beqz delay slot) and cse2 keeps it because
//  it sits in a call-saved register, costing the $s4 save/restore pair. No new spelling tried: the twin
//  (temp3_b func_8001B970) records that (u8*)outBuf and ((u8*)&outBuf[0]) are the same rtx to gcc 2.x, so the
//  cast direction cannot break that CSE either.
// ROUND 682 re-measured 87.03% / 272 bytes / 68 insns (retail 264 / 66); all earlier notes hold.
//  NEW MECHANISM FACT (corrects the round 635/661 wording): the extra callee-saved slot is NOT one
//  pseudo live across the jal. The 87.03 body's own asm contains 'addiu s0,sp,40' TWICE (in the
//  inner loop's exit beqz delay slot and again right before the call) plus 'move a1,s0', so gcc has
//  given the frame address sp+40 - which is not a C local, it is the outBuf rtx in the jal argument
//  and in the copy-back's giv preheader - a callee-saved register of its own choosing. &outBuf is the
//  only value here that is not a C local, so the residual is 'gcc allocates the frame address sp+40 a
//  register at all', not a cse across the call; the copy-loop's pointer init and the call's argument
//  stay two separate rtx (two addius), they merely share the $s0 register.
//  MEASURED THIS ROUND, XenoMenu260:
//   - ((volatile u8*)outBuf)[j] as the copy source (a test of whether the merge is address cse - it
//     survives a call because sp is not clobbered): BYTE-IDENTICAL 87.03 / 272 / 68. Dead end.
//   - the 65-insn indexed body re-measured 85.48 / 260 / 65 with the full row diff read: its -1
//     against retail is exactly the inBuf base. Retail hoists sp+16 in $s3 and does 'move a2,s3' per
//     row (2 insns); that body emits 'addiu a2,sp,16' per row (1) because sp+40 took $s0 and is the
//     copy-back's walk register. So it is retail minus the inBuf hoist, as the round 635 note says.
//   - presets re-screened on the 87.03 body: 2.7.2 84.91, 2.7.2-cdk 67.61 (cdk now COMPILES this
//     body - the older note said it rejected it - it is just much worse). Preset is settled.
//  Untried and still the only handle: a source shape in which the outBuf address is used as a value
//   whose register gcc cannot justify - every spelling that reaches the same rtx (pOut local before
//   or after the call, (u8*)outBuf, &outBuf[0], a volatile pointee) measures byte-identical, and any
//   spelling that changes the rtx changes the argument instruction away from 'addiu a1,sp,40'.
//  ROUND 709 park lane: re-measured 87.03 / 272 / 68 (retail 264 / 66). TWO new measurements:
//   - retail's literal copy-loop emission (dest walk + dest limit + source walk: pDst/pSrc/pEnd with
//     'while (pDst < pEnd) *pDst++ = *pSrc++;') is 79.76% / 280 bytes / 70 insns - it ADDS two frame
//     words and still gives sp+40 $s0, two 'addu $16,$sp,40' and the same saved slot. Dead.
//   - the single-pointer body ('pIn[j]' / 'pIn[j + 1]', no pInOdd) re-measures 86.17 / 252 / 63 and its
//     register map settles the MECHANISM the earlier notes only guessed at: with only FOUR cross-call
//     candidates left (inBuf $s3, pEntry $s2, offset $s1, sp+40 $s0) the frame address STILL wins a
//     callee-saved home, over inBuf+1, which is the value that drops out. So the extra $s4 pair in the
//     87.03 body is not what buys outBuf its register and freeing a candidate cannot give it back:
//     gcc 2.6.0 allocates the frame address sp+40 as its own cross-call allocno unconditionally, where
//     retail rematerialises it twice per row from reload. That agrees with the twin's round-687 reading
//     (slus_006.64/system/temp3_b func_8001B970, same C, 91.57%, "not source-reachable from this
//     direction"). No spelling of the two occurrences of 'outBuf' can change this: they are one rtx.
//
// PARKED 98.76% (264 bytes / 66 insns = retail's exact size and count; frame 0x58 either way).
// Only residual: gcc gives the frame address sp+40 (the out buffer) a callee-saved home, costing
// the $s4 save/restore pair; retail rematerialises it twice per row and keeps only the four real
// values (pEntry $s0, offset $s1, inBuf+1 $s2, inBuf $s3). Un-park and re-measure before trusting.
// ROUND 723 re-measured 87.03% / 272 bytes / 68 insns (retail 264 / 66); every earlier note holds. Two
//  untried spellings measured dead this round, both byte-identical to the parked body: ONE 0x28-byte
//  buffer for both halves ('SystemDecodeGlyphCodesN((u16*)buf, buf + 0x18, j / 2)' + 'buf[0x18 + j]'
//  copy-back) = 87.00 / 272 / 68, and the out buffer declared at ROW-BLOCK scope instead of function
//  scope = 87.03 / 272 / 68. So neither the rtx's base nor its scope moves the allocator: sp+40 still
//  takes a callee-saved register, which is the whole residual (see the round-682 mechanism note).
// ROUND 757 redo lane: un-parked, re-measured 87.03% / 272 bytes / 68 insns (retail 264 / 66); every earlier note holds, no new spelling tried (the 87.03 body is the best).
// ROUND 770 park lane: THE 87.03 RESIDUAL IS BROKEN. 98.76% / 264 bytes / 66 insns - retail's EXACT
// size and instruction count (was 272 / 68 for six rounds) - by ONE edit the permuter found: declare
// `outBuf` BEFORE `inBuf` instead of after. permute.sh 3 min: PERMUTER_BETTER base=990 best=75, 1233
// iterations, and the candidate diff was exactly that declaration swap.
// MEASURED THIS ROUND, all XenoMenu260:
//  - outBuf declared first: 98.76% / 264 / 66, four callee-saved (inBuf, inBuf+1, pEntry, offset) =
//    retail's count. The &outBuf allocno is now spilled and reload rematerialises it twice per row
//    (`addiu a0,sp,...` at the jal argument and again as the copy-back's walk) - retail's own emission.
//    THE MECHANISM is the frame OFFSET, not the allocator's taste: the local that sits at the bottom of
//    the local area (0x10, the virtual-stack-vars base) is rematerialised, the one at 0x28 is not. That
//    is why six rounds of rtx-level spellings failed and a one-line declaration reorder works.
//  - the twin's body ported (slus_006.64/system/temp3_b func_8001B970: pRow/pIn/pDst/k,
//    `*pDst++ = outBuf[k++]`, pRow+0x14 limit) is 80.95% / 256 / 64: the `pIn[j + 1]` odd-destination
//    spelling loses retail's separate inBuf+1 pointer (`sb v0,1(a0)` where retail copies the s2 pointer)
//    and the dest walk repartitions the row block. Dead.
//  - pointers declared before the two buffers (retail's frame order, different pseudo numbers) is
//    87.03 / 272 / 68: pseudo numbering is not the knob, the frame slot is. Dead.
//  - a `do { } while (0)` barrier around the pair loop's two stores plus one around the copy-back (the
//    round-666 lever) is 79.36% / 272 / 68. Dead.
// REMAINING RESIDUAL: 34 differing rows, TWO causes, both created by that same swap:
//  (1) the frame slots are retail's mirror - outBuf sp+16 / inBuf sp+40 here, inBuf sp+16 / outBuf sp+40
//    in retail (4 rows: the jal's `addiu a0,sp,40` against 16, and the copy-back's two addius). Reverting
//    the declaration order restores retail's slots and the fifth save together, so the swap and the
//    spill are ONE knob: the next lane needs a spelling whose inBuf is at 0x10, outBuf at 0x28, and whose
//    &outBuf allocno is still left unallocated - i.e. an out buffer address rematerialised although it
//    is not the frame base.
//  (2) the $s0/$s1 mirror: pEntry in $s1 and offset in $s0 here, retail's pEntry $s0 / offset $s1 (the
//    `move a1,s0` and `addu v0,s1,a0` rows). Same allocno-quotient class as the neighbour
//    func_801CBA4C's note; untried from this body.
// Still true from the older notes: pIn/pInOdd must stay two pointer variables (one `pIn[j + 1]` drops
// the inBuf+1 save and the size with it), the odd read is `((u8*)&g_GameState)[offset + j + 1]` (retail's
// `addu v0,s1,a0` / `addu v1,v0,t0` pair), and the row loop wants the goto.
/*
// PARK_LIVE: 98.76% 264 bytes / 66 insns, retail 264/66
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
*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CB184);


















void MenuApplySaveSlot(u32* pSrc) {
    int i;

    MenuSaveSlotReadGameState(pSrc, g_Menu->pDressingRoom);
    g_SpuChannelMask = *pSrc;
    for (i = 0; i < 0x10; i++) {
        g_BattleWordTable[i] = g_MenuBattleWordTableShadow[i];
    }
    func_801CB184();
}

/* Best attempt: 98.56% (1440 bytes vs retail's 1448; 360 vs 362 insns) under XenoMenu260
   (gcc-2.6.0), 110 differing lines - the same body the previous lane left at 90.42. THREE
   measured finds this round:
   (1) BLOCK LAYOUT, the residual the old note called unreachable - it IS reachable, by
   source order alone. gcc 2.6.0 emits each block where its label is WRITTEN (the old probe
   that showed "no reordering" was right, and that is exactly why label position is the
   whole control), so retail's cold islands at 0x65A4 (close + j HeapFree) and 0x65B4 (the
   three-call resource arm + j HeapFree) are simply the source's textual order. Put the
   happy path AFTER them, reached by `if (MenuLoadWindow2Text(0x65, ...) != 0) goto
   cardRead;` whose false arm is the two statements ending in `goto updateCursor` - the
   then-arm's trailing goto is what skips the islands, and gcc inverts the test to
   `bnez v0,<happy path>`, exactly retail. 90.42 -> 96.83%, both islands at retail's own
   offsets, and it also turned the close/j and resource-arm/j tails into retail's
   `j <HeapFree>` shape.
   (2) THE -1 IS A VARIABLE: retail's `li s0,-1` in the open-loop preheader feeding
   `bne s2,s0` is a local holding -1, not the literal, which rematerialises as `li a3,-1`
   at the compare. `s32 noFd; ... noFd = -1; if (fd == noFd)` - 96.83 -> 98.26%, 132 -> 110
   differing lines. Found by `permute.sh --minutes 4 -j 2` (PERMUTER_BETTER base=1774 best
   1123, its `new_var` was the only edit that mattered), then hand-checked: it changes no
   value and is the preheader store retail has, so it is right code.
   (3) The checksum-ok arm needs an explicit `pData = pBuffer + 0x100;` before it, and
   MenuApplySaveSlot takes pData: retail reloads pData there and passes it (`addiu
   a0,s4,256` filling the beq delay slot, then `move a0,s0`) rather than forming the sum
   inline. 98.26 -> 98.56%.
   NAMED RESIDUALS left, all allocator or scheduler, 2 instructions in total:
   (a) THE $s0/$s1 MIRROR: retail keeps retry in $s1 and pData in $s0, this body mirrors
   them. Look up tools/rounds/levers.md under regalloc/callee-saved tie first; a permuter
   run from THIS body is the cheap next move - the 4 minutes spent above went on the -1
   find, not on this.
   (b) sum loop, 1 instruction: retail has `addu v0,a0,v0` then `move a0,v0` in the bgez
   delay; `sum += *pData++` gives the in-place `addu a0,a0,v0` in that slot. Measured dead
   this round: a second accumulator (`total = sum + *pData++; sum = total;`) compiles
   byte-identically to the plain form, so the two-pseudo shape cannot be asked for that way.
   (c) HeapAlloc preheader, placement only: retail has `move s3,zero` after the two li's,
   this body puts it in the branch delay slot.
   (d) `result = 0` in the slot==MENU_SLOT_NONE arm is scheduled two instructions earlier
   here than retail's, which puts the sb just before the MenuLoadWindow2Text call.
   (e) the prefix's s16 is spelled g_MenuCardPathPrefix0 + 4 against retail's D_801C50AC -
   same address, relocation only (SECOND EXCEPTION class).
   Keep from the old note, still true: MenuIsSlotUsable must stay declared s32 at the call
   site (retail has no andi after the call), and the old preset numbers (-O1 70.63,
   -O3 51.91, 2.7.2 78.09, 2.7.2-cdk 76.13) were measured on the 84% body - re-measure
   before believing them. This round: 2.7.2 -O2 90.19 / -O3 68.64, cdk -O3 68.48 on the
   90.42 body. */
/* Best attempt: 98.86% (1444 bytes vs retail's 1448; 361 vs 362 insns) under XenoMenu260
//    (gcc-2.6.0), 107 differing lines. Re-measured fresh in this redo lane from the 98.56 park
//    left by the previous round; the ONE find this round is a lever:
//    (1) THE SUM ACCUMULATOR IS A u_char, NOT s32. Retail's loop is `addu v0,a0,v0` + `move a0,v0`
//    in the bgez delay slot where `sum += *pData++` with `s32 sum` gives the in-place
//    `addu a0,a0,v0`, one instruction short; the previous note's "second accumulator is
//    byte-identical" was right and the axis was the TYPE. `u_char sum` (with the then-redundant
//    `(u8)sum` cast dropped from the compare) - semantically the same, because retail masks the
//    promoted value with `andi v0,a0,0xff` only at the compare - reproduces retail's two-insn
//    add exactly: 98.56 -> 98.86%. Found by permute.sh (base 873 -> 573, 1643 iterations).
//    NAMED RESIDUALS, ONE instruction and one register pair in total:
//    (a) THE LAST INSTRUCTION IS A LOAD-DELAY SLOT THIS BODY FILLS. Retail leaves a `nop` in the
//    slot after `lw v0,%lo(g_Menu)(v0)` at 0x63FC and stores `result = 0` (`sb zero,0x58(sp)`) at
//    0x6408 just before the jal; this body's dbr fills that slot with the same store and emits one
//    instruction fewer. Measured dead: writing the arm as `result = 0;` AFTER the second
//    `pManager->characterWindowBuilt = 0;` instead of before it is BYTE-IDENTICAL (gcc reorders the
//    two stores either way), so statement order is not the knob.
//    (b) THE $s0/$s1 MIRROR: retail keeps pData in $s0 (with noFd sharing it) and retry in $s1;
//    this body mirrors them (retry $s0, pData and noFd $s1). Measured dead: splitting the read
//    loop's counter into its own `u_char readRetry` (two disjoint lives could share $s1 the way
//    retail's do) is byte-identical; a second permuter run from this body (base 573, 2062
//    iterations) returned only WRONG-CODE candidates - duplicating `open(path,1)` and
//    `offset += 0x100`/`pData += 0x100` inside both arms of a dead `if`, and substituting the
//    u_char `card` for the s32 `offset` (truncates) - all rejected.
//    Still true from the old note: the copy-loop arm's `MenuIsSlotUsable` must stay declared s32 at
//    the call site (retail has no andi after the call); the block layout (cold islands at 0x65A4
//    and 0x65B4 before the happy path, reached by `if (MenuLoadWindow2Text(0x65,...) != 0) goto
//    cardRead;`), the `s32 noFd = -1` variable, and the explicit `pData = pBuffer + 0x100;` before
//    the checksum arm are all load-bearing. Presets re-measured on the 90.42 body: 2.7.2 -O2 90.19,
//    -O3 68.64, cdk -O3 68.48. */
// ROUND 542 re-measured this body at the same 98.86 / 361 / 1444 and adds two dead ends to (a):
// putting `result = 0;` FIRST in the arm is byte-identical too, an empty `do { } while (0);`
// before it changes nothing (the barrier splits the region but the store is already first in the
// new one), and the other plausible source order - the second `characterWindowBuilt = 0` AFTER
// MenuLoadWindow2Text - is worse: 96.58% / 360 insns / 1440 bytes.
// ROUND 582 re-measured this exact body: 98.86% / 361 insns / 1444 bytes against retail's 362 / 1448 under XenoMenu260 - the note's number is current, not stale. Two residuals, unchanged and both allocator/scheduler: (a) ONE instruction, and it is the 4 bytes that keep this body from linking - retail leaves the load-delay nop after 'lw v0,%lo(g_Menu)(v0)' (0x63F8/0x63FC) and stores result = 0 ('sb zero,0x58(sp)') at 0x6430 just before the jal, while this body's scheduler fills that slot with the same store; the arm is otherwise retail's instruction for instruction. (b) THE $s0/$s1 MIRROR: retail keeps noFd (-1, s0 at 0x65E8) and pData (reusing s0 at 0x665C, disjoint lives) in $s0 and retry in $s1, this body mirrors them (retry $s0, noFd/pData $s1). NEW DEAD END measured this round: local DECLARATION order does not move it - moving 'u8* pBuffer; u8* pData;' above 'u_char retry;' is byte-identical (107 differing lines both ways), as expected since cc1 numbers a local pseudo at its first assignment, so only the statement order could flip the pair and the -1 store must precede the open loop. Keep the earlier finds: block layout (cold islands at 0x65A4/0x65B4 before the happy path via 'if (MenuLoadWindow2Text(0x65,...) != 0) goto cardRead;'), the s32 noFd = -1 variable, the explicit 'pData = pBuffer + 0x100;' before the checksum arm, 'u_char sum', and MenuIsSlotUsable declared s32 at the call site. Two permuter runs on this body returned only wrong-code candidates (documented in round 542); do not re-run it.
// ROUND 622 re-confirmed 98.86 / 361 / 1444 from a clean unpark of this body. Two more dead ends on
// residual (a), both byte-identical to the park body: 'result = 0;' written as the FIRST statement of the
// arm, and written LAST (after the second characterWindowBuilt store, immediately before the call) - so the
// store's slot is sched2's rank, not source order; cc1's own output (build/src/menu/main/misc3.c.s) already
// has 'sb $0,88(sp)' between 'lw $2,g_Menu' and 'lw $2,828($2)' before maspsx sees it. The store is a frame
// slot holding a constant 0, so it has no dependence on anything in the block to pin it; do not spend
// another lane re-ordering these four stores.
// ROUND 643: re-measured this body from a clean unpark at 98.86 / 361 insns / 1444 bytes (retail 362 / 1448) - number is current. The residual is exactly TWO things, neither reachable by source order: (a) the missing instruction is the assembler's load-delay nop at 0x63FC after 'lw v0,%lo(g_Menu)(v0)', which retail needs because its next instruction uses v0 - our sched2 fills that slot with the constant frame store 'sb zero,0x58(sp)' (result = 0), which retail schedules LAST in the block at 0x6430 just before the jal; (b) the s0/s1 mirror (retail noFd/pData in s0 and retry in s1, ours the reverse). Do not re-run the permuter (two runs, wrong-code candidates only) and do not re-order the arm's stores (measured byte-identical in rounds 542/622).
// ROUND 663 re-measured 98.86 / 361 insns / 1444 bytes (retail 362 / 1448) from a clean unpark - number current. One new dead end on (a): the h-an-empty-do-while-is-a-load-hoist-barrier spellings do not bite here - an empty do{}while(0) between 'g_Menu->cardSlotState = 1;' and 'result = 0;' is BYTE-IDENTICAL (gcc drops it, same 1444 bytes / 98.86), so the load-delay slot cannot be pinned off with a block boundary either. The missing instruction remains sched2's fill of the 'lw v0,%lo(g_Menu)(v0)' slot with the constant frame store 'sb zero,0x58(sp)', and (b) the s0/s1 mirror is unchanged. Do not re-run the permuter.
// ROUND 683 redo lane: re-measured this body from a clean unpark at 98.86 / 361 insns / 1444 bytes (retail 362 / 1448) - current. Two NEW measurements, both against the residual (a) store slot: (1) the unit preset is confirmed best on THIS body - 2.6.0 -O2 98.86, 2.7.2 -O2 98.01, cdk -O2 96.60 (the note's earlier preset numbers were measured on the old 90.42 body). (2) The early position of the result = 0 store is NEITHER sched2 NOR reorg/dbr: recompiling this exact body with -fno-schedule-insns2 still emits the store between 'lw $2,g_Menu' and 'lw $2,828($2)' (1448 bytes, 95.06 pct), and with -fno-delayed-branch it is still there in the same place, so the move happens before both passes and no compile knob or statement order reaches it. Combined with the fact that retail's three stores sit in exactly source order, the remaining hypothesis is that retail's block contained an insn reorg stops at (a code label) that no shaping of this arm produces. Do not re-run the permuter (two runs, wrong-code candidates only).
// ROUND 724 redo lane: un-parked, re-measured 98.86% / 361 insns / 1444 bytes (retail 362 / 1448) from a clean body - number current. NEW MEASUREMENT that closes residual (a) as a pass question: the hoist is SCHED1, not sched2/reorg. Compiling build/src/menu/main/misc3.c.i with this unit's exact cc1 flags plus -fno-schedule-insns puts the store at 'after li $5,0xff, before lw 828' (not retail's position, which is after lw 828 and move $6,$0), and -fno-delayed-branch leaves it exactly where the normal compile puts it - so no statement order can place 'sb zero,88(sp)' at 0x6430: the pre-sched1 RTL order itself differs from retail's by that one insn. Also measured this round: moving 'result = 0;' BELOW the second 'characterWindowBuilt = 0;' (the last statement before the call) is BYTE-IDENTICAL to the park body (107 differing lines, 98.86%), one more dead end for the record. Residual (b) s0/s1 mirror unchanged. Do not re-run the permuter.
/*
// PARK_LIVE: 98.86% 1444 bytes / 361 insns, retail 1448/362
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
                result = 0;
                g_Menu->pManager->characterWindowBuilt = 0;
                MenuLoadWindow2Text(0x62, MENU_WINDOW_TEXT_NONE, 0);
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
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CB304);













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
// MEASURED DEAD (round 580): reaching the walker's flip by EXTENDING THE INDEX'S live range
// upward instead of shortening the walker's - sharing one variable for the 0x10-entry
// halfword copy loop and the later loops ('for (i = 0; i < 0x10; i++) g_MenuBattleWordTableShadow[i] =
// g_BattleWordTable[i];' instead of the separate 'n') scores 95.12% / 836 bytes / 209 insns with
// 56 differing rows: the copy loop's counter leaves $a1 for a saved register and the
// $s0/$s1 pair does NOT flip. So neither end of that quotient is reachable from the source;
// the walker needs 12 refs (it has 11) or live_length <= 34 (it has 36).
// Re-measured again (round 457 redo lane): un-parked, compiled, scored 96.29% / 836 bytes / 209 insns - unchanged, the body in the note above is the best one. Do not un-park again without a NEW idea for the walker's allocno quotient: the ~4% margin (2393 vs 2291) needs the walker's live_length <= 34 or 12 refs, and its def is a dependency-free la that loop.c hoists to the head of the preheader (both source positions measured identical), so statement order cannot move it.
// ROUND 620 re-measured 96.29% / 836 bytes / 209 insns (retail's exact size and count). The ENTIRE diff is the
// $s0/$s1 rename (48 rows): retail keeps the text walker pText in $s0 and the loop index i in $s1, this body mirrors
// them. NEW THIS ROUND, and it corrects the old note: the loop PREHEADER is instruction-identical to retail's, so the
// ~4-insn live-length gap the note claimed ('retail forms the walker address in the fifth slot, ours in the first') does
// NOT exist in the emission - the walker's live_length is 36 on both sides and only its refs/live QUOTIENT ordering
// differs, i.e. the pivot is an RTL ref that cse folds and the .s cannot show. Two spellings measured this round:
//   * an empty 'do { } while (0);' between the three header stores and 'pText = (u8*)g_GameState.strings;' (a block
//     boundary meant to stop sched2 hoisting the la) is BYTE-IDENTICAL - the empty block is optimized away. Dead.
//   * a SEPARATE per-loop counter for the text loop ('s32 k; for (k = 0; k < 0x1F; k++)', the char loop keeping i) is
//     95.93% / 836 / 209 with 68 rows: the walker DOES take retail's $s0 (the whole point) but k then lands in $s2, so
//     the freed $s1 goes to another loop-live pseudo (the &outBuf giv in retail's $s2), trading one mirror for another.
//     That is the one shape that reaches retail's walker register - and round 645 CLOSED that invitation: with the
//     separate text-loop counter the walker does take $s0, but the char-loop index (now no longer live across the
//     SystemEncodeGlyphCodes call) leaves the saved set for $a1 ('move a1,zero' where retail has 'move s1,zero') and
//     the freed $s1 goes to the &outBuf giv, so 68 rows of mirror replace the 48. Retail's single index variable is
//     confirmed by its own two 'addu s1,zero,zero' at both loop heads. Do not retry either direction.
// PARKED 98.01% (836 bytes vs retail's 836, 209 insns vs 209 - identical size; 10 differing rows are ONLY the $s0/$s1 swap).
// Retail: text walker pText in $s0, shared loop index i in $s1. This body mirrors them (i in $s0, pText in $s1).
// CAUSE: gcc-2.6.0's allocno sort is floor_log2(refs)*refs/live_length with NO size term (levers.md
// an-allocno-sorts-on-refs-times-log-refs-over-live-with-no-size-term): index 4*28/117 = 0.957, walker 3*11/36 =
// 0.917. The walker needs live_length <= 34 or 12 refs to take $s0 first; the index needs 123 live or 15 refs.
// Nothing in the source moves either:
// its def is a dependency-free la that loop.c hoists to the head of the preheader (both source positions measured
// byte-identical in round 620), and the index's refs/live are fixed by retail's own reload-per-statement emission.
// ROUND THIS LANE re-measured 96.29 / 836 / 209 and re-measured the per-loop-counter shape at 95.93 / 836 / 209:
// with a SEPARATE text-loop counter (s32 k) the char-loop index's live range no longer spans the
// SystemEncodeGlyphCodes call, so it drops out of the saved set into $a1 ('move a1,zero' where retail has
// 'move s1,zero') and the freed $s1 goes to the &outBuf giv: walker does reach $s0, but two mirrors replace one.
// This CONFIRMS retail's index is ONE variable defined twice ('addu s1,zero,zero' at both loop heads), so the
// 96.29 body's structure is right and only the allocno quotient order differs. Do not retry the separate-counter
// shape; below the 99 gate, so no permuter run.
// ROUND 666: 96.29 -> 98.01% (836 bytes / 209 insns = retail's exact size and count; 48 -> 10 differing rows) by ONE edit that flips the allocno pair: wrap the header group in a one-iteration do-while barrier, as
//     pSlot->spuChannelMask = g_SpuChannelMask;
//     do { pSlot->unk1F = 0; pSlot->index = index; pText = (u8*)g_GameState.strings; } while (0);
// (retail's own statements as far as the C can say; the barrier is only an allocation barrier). That body gives retail's map (pText $s0, i $s1) and keeps every other instruction, so the 'quotient is unreachable from the source' verdict in the older notes is WRONG - see levers.md a-do-while-barrier-around-a-group-reorders-the-callee-saved-hand-out. Measured dead on the way (all 836 bytes / 209 insns unless noted): the for-init form 'for (i = 0, pText = ...)' 96.50 / 48 rows (no flip), an empty do-while(0) between the stores and the walker 96.50, a barrier around the char-loop if-arm 96.50, a barrier around the three header stores alone 96.50, a barrier around {mask store, walker} with the two byte stores after it 96.77 / 14 rows (flip, but the preheader order is worse), and 'pText = (u8*)&g_GameState;' (same la) 98.01 / 10 rows identical to the strings spelling.
// RESIDUAL (10 rows, one cause): the preheader's instruction ORDER. Retail emits move i,0 / &inBuf / &outBuf / lw mask / la walker / sb / sb / sw; this body emits la walker FIRST, then move i,0 / &inBuf / lw mask / &outBuf / sb / sb / sw. So the walker's la sits 5 slots early (and the &outBuf giv 2 late) - the la is placed at the head of the loop preheader whatever the source order (measured from three different source positions, including inside the barrier before and after the mask store), i.e. it is loop.c inserting the invariant at the preheader head. Every spelling that moved the OTHER insns moved nothing for the la. Reporting it as the single remaining blocker rather than hunting more.
// ROUND 691 re-measured 98.01% / 836 bytes / 209 insns (retail's exact size and count), 10 rows, the same
// preheader order. Two new spellings measured on this body, both dead: (a) the walker derived per iteration from
// the index inside the loop ('pText = (u8*)&g_GameState.strings[i];' with the 'pText += 0x14;' latch removed, so
// the walker becomes a real giv instead of a moved invariant) is 95.53% / 852 bytes / 213 insns with a FIFTH save
// ($s5) and a 0x60 frame - the giv form costs a callee-saved register, which is the whole point of the 98.01 body;
// (b) the mask store moved INTO the barrier after the two byte stores (source order sb, sb, sw, walker) is 96.77% /
// 836 / 209 with 14 rows: the load then lands after the two byte stores and the outBuf addiu stays 2 slots late.
// So the la / mask-lw / outBuf-addiu order is sched2's ordering of the same eight instructions in every spelling
// tried - the multiset is retail's, the order is not, and nothing measured reaches it. Do not un-park without a
// mechanism for the preheader SCHEDULE (not for the source positions: they are all byte-identical or worse).
// ROUND 675 (kept from the previous park) measured on this same body: (a) the mask load hoisted into a source local
// ('s32 mask; pSlot->spuChannelMask = mask = g_SpuChannelMask;') is BYTE-IDENTICAL, 98.01 / 10 rows - so the mask lw
// is not a source-position knob either; (b) swapping the inner copy loop's two statements ('outBuf[j] = 0;' before
// 'inBuf[j] = pText[j];') is 97.44 / 28 rows - it moves the movable hand-out (s4/s2 swap homes) and leaves the la
// exactly where it was.
// ROUND 742 lane: re-measured 98.01% / 836 bytes / 209 insns (retail's exact size and count) and re-tried two more
// preheader orders, both dead: pText assigned FIRST inside the barrier (before the two byte stores) is BYTE-IDENTICAL
// 98.01 / 10 rows - the la's head-of-preheader slot does not follow source position; and the two byte stores in their
// own do-while(0) with the mask store outside it and the walker in a third block is 96.77 / 836 / 209 with 14 rows
// (the la still first, and &outBuf then lands after the lw). Preset screened too: the unit preset gcc-2.6.0 is the
// best of the four (2.6.0 -O2 98.01, 2.6.0 -O3 98.01, 2.7.2 93.66, cdk -G8 80.13), so the preheader slot order is
// not a compiler-version question. levers.md an-symbol-address-is-always-hoisted-above-the-load-in-the-preheader is
// the named mechanism: a symbol-address initialiser is emitted ahead of a loaded one in the preheader whatever the
// source order, and the slot order inside that block is sched2's. Parked at 98.01 with this one 2-slot residual.

/*
// PARK_LIVE: 98.01% 836 bytes / 209 insns, retail 836/209
void func_801CBA4C(MenuSaveSlotHeader* pSlot, s32 unused, u8 index) {
    u8 inBuf[0x14];
    u8 outBuf[0x14];
    u8* pText;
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
    do {
        pSlot->unk1F = 0;
        pSlot->index = index;
        pText = (u8*)g_GameState.strings;
    } while (0);
    for (i = 0; i < 0x1F; i++) {
        for (j = 0; j < 0x14; j++) {
            inBuf[j] = pText[j];
            outBuf[j] = 0;
        }
        SystemEncodeGlyphCodes(inBuf, (u16*)outBuf);
        for (j = 0; j < 0x14; j++) {
            pText[j] = outBuf[j];
        }
        pText += 0x14;
    }
    if (g_MenuSaveSlotForceDiscOne == 0) {
        discNumber = ArchiveGetDiscNumber() - 1;
    } else {
        discNumber = 1;
    }
    g_GameState.fieldScriptMemory[0x52] = discNumber;
    MenuSaveSlotWriteGameState(pSlot);
    func_801CB184();
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CBA4C);










// PARKED 88.91% (2348 bytes vs retail's 2376, 587 insns vs 594, frame 0xE8 vs 0x100).
// The card-slot SAVE routine: it copies the selected record from the card the slot lives on to
// the OTHER card, one 0x200 block at a time, writing to that card's D_801C50B8 temp name and
// then renaming it to prefix+gameSerialCode+chunkDigit.
// FIXED THIS LANE (88.70 -> 88.91, +8 bytes, +2 insns): the free chunk the copy targets is a
// SECOND variable, not a reuse of chunkIndex. Retail keeps MenuFindFreeChunkIndex's result in
// $s6 (used twice: chunkDigit[0] = free + 0x30 at 0x7210 and MenuBuildSaveTitleSlotNumber(free) at 0x7358),
// while the record's own chunk index goes to the 0xD0 stack slot (lbu a3,0xD0 for the call's
// arg1 at 0x71F4) - so `freeChunk = MenuFindFreeChunkIndex(card, chunkIndex);` with the later
// uses off freeChunk spills chunkIndex like retail. One value spanning the call as both input
// and output (the previous spelling, `chunkIndex = MenuFindFreeChunkIndex(card, chunkIndex)`)
// pins it in a saved register and cascades through the whole hand-out.
// FIXED IN AN EARLIER LANE (85.54 -> 88.70): the happy arm of the 0x38 window text re-forms the
// record-index chain THREE times in retail and holds no local for it, and its strcpy(path,
// prefix) comes FIRST (strcpy 0x706C, chain 0x7074, strcat 0x70C8, erase 0x70D0, chain again
// 0x70D8 for chunks[rec].index). Writing strcpy first and inlining
// slotRecordIndexes[g_MenuCardSlotOrder[menuUnk2->selectedSlot]] at the strcat and the
// chunks[].index site (no recordIndex local there) gave retail's three separate chains.
// Also kept: the init order chunkIndex, ready, repeat, arg0, result - retail emits those stores
// in exactly that order (0xD0, 0xC0, 0xB0, 0xA8, 0xC8); worth 0 bytes but it is retail's order.
// NAMED RESIDUALS (one cause):
// (a) MENU_SLOT_NONE in a register. Retail loads 0xFF ONCE into $fp at 0x6DE0 (the loop
//     preheader, just after the MenuResetSlotSelection jal) and uses it at all six NONE sites to
//     the end (bne 0x6E84, beq 0x703C, sw 0x7180, sw 0x71D4, sb 0x71E0, sb 0x71FC); this body
//     rematerialises `li a3,0xff` at each site. All six are plain MENU_SLOT_NONE literals in the
//     source - it is loop.c hoisting one constant load and sharing the register, so the lever is
//     the allocator's choice, not a spelling. Tried and MEASURED: a source local
//     `u_char none = MENU_SLOT_NONE` used at all six sites (cse constant-propagates it, bytes
//     identical). Not reached: any spelling that makes gcc 2.6.0 give a CONST_INT a callee-saved
//     register.
// (b) The spill set, which follows from (a). Retail spills SIX scalars - arg0 0xA8, repeat 0xB0,
//     fileFd 0xB8, ready 0xC0, result 0xC8, chunkIndex 0xD0 - in this body's declaration order;
//     this body spills FOUR (arg0 0xA0, ready 0xA8, result 0xB0, chunkIndex 0xB8) and keeps
//     repeat in $s7. Frame 0xE8 vs 0x100 and 7 instructions short, all of it spill traffic plus
//     the six rematerialised `li`s. The register map otherwise differs only by rotation: retail
//     s4 pBuffer s5 card s6 freeChunk s7 &path, this body s4 &path s5 freeChunk s6 card.
// (c) The copy-loop failure arm (close(fileFd); strcpy(path,prefix); strcat(path,D_801C50B8);
//     erase(path); goto freeBuffer) is emitted ONCE in retail at 0x73C0, i.e. between the
//     header-write retry loop and HeapAlloc, and its only entry is the BACKWARD branch at
//     0x7490; its tail `j 0x752C` shares the erase(path) that the rename exhaust falls into.
//     This body emits the arm in place inside the copy loop, so it has six erase calls to
//     retail's five. No C shape found that produces the out-of-line shared block (the preceding
//     block ends with `j freeWindow`, so the block has no fall-through predecessor).
// Presets re-measured in an earlier lane and still standing: 2.6.0 -O1 70.6, -O3 51.9, 2.7.2
// -O2 78.1, 2.7.2 -O3 51.8, 2.7.2-cdk 76.1 - the unit's 2.6.0 -O2 is right. Permuter not run:
// below the 99 gate and the residual is a register/spill decision, not statement order.
// ROUND 669 re-measure: un-parked and re-diffed honestly, 90.71% / 2348 bytes / 587 insns vs
// retail's 2376 / 594, frame 0xE8 vs 0x100 -- the number above is not stale. Re-tested the one
// residual with the round-663 lever (a sentinel named into a local whose assignment sits in a
// different basic block from its uses: `u_char none;` declared with the locals, `none =
// MENU_SLOT_NONE;` right where retail's `ori $fp,$zero,0xFF` sits, all seven use sites respelled):
// BYTE-IDENTICAL, 2348 / 587, still `li a3,0xff` at six sites (object offsets in the .text dump:
// 0x1690 0x1848 0x1990 0x19a0 0x19f4 0x1a10). gcc 2.6.0 folds a const_int into every use here whatever block the def is in, so the
// callee-saved home retail gives it (`ori $fp` once at 0x6DE0, live across the loop's calls, and
// the frame's 0xE8 -> 0x100 + 7 instructions all follow from it) is not source-reachable by a
// constant spelling. `$s8` in this body is fileFd (`move s8,s1` at 0x1ae8), not the sentinel.
// PARKED 90.71% (REDO-lane re-measure: 2348 bytes / 587 insns vs retail's 2376 / 594, frame 0xE8 vs 0x100).
// Un-parked the 88.91 note above and re-measured it honestly -- no stale object. The +1.8% came from
// two source-order fixes applied in one step (not separated): `offset = 0x100;` moved BEFORE
// `pBuffer = HeapAlloc(...)` (retail's `li s3,0x100` sits there, 16 instructions earlier than this
// body's old placement after the checksum do-while), and the tail arm order swapped to
// `if (fd != 0) { ... textId = 0x5C; } else { textId = 0x35; }` (retail materialises `li a0,0x5c`
// in the fall-through arm and jumps over the 0x35 arm to the shared MenuLoadWindow2Text call).
// RE-TRIED, still refused: the 0xFF-in-a-register residual (retail `li s8,0xff` in the loop
// preheader; objdump names register 30 s8, maspsx names it $fp -- same register). A `s32 none`
// declared and assigned after MenuResetSlotSelection, and the same assignment moved to the TOP of
// the loop body (to invite loop.c preheader hoisting), both compile BYTE-IDENTICAL to the six
// literals: cse folds a CONST_INT whatever the local's type or block, so only a value cse cannot
// see through would reproduce retail's shape. Not found.
// CORRECTION to item (2) of the note above: retail is `beqz $v0,.L801CC138` straight off
// MenuWaitForCardStatusChange and .L801CC138 IS the shouldUpdatePosition[0] = 1 arm, so `== 0` is
// the honest reading -- the old "the honest spelling is != 0" has the polarity backwards. Keep `== 0`.
// Still owed, in order of size: (a) the 0xFF register -- six `li a3,0xff` = 24 of the 28 missing
// bytes; (b) retail spills `repeat` to 0xB0 and reloads it for the loop test (sw zero / lw a3 /
// bnez a3) where this body keeps it in $s7, downstream of (a); (c) frame 0x100 vs 0xE8; (d) at the
// record-index chain retail emits `addu v0,v0,v1; lbu v0,3255(v0)` where this body emits
// `addu v1,v1,v0` -- try the index-first source order per the "addu operand index-first" lever;
// (e) the retry loops: retail branches `beqz fd` at the second `open(path, 2)` exhaust where this
// body branches `bnez` -- try the nested `if (fd == 0) { retry--; ... } else { break; }` shape.
// Permuter not run: the residual is a register/spill decision and rc order, not statement order.
// ROUND 699 (park lane): re-un-parked and re-diffed the body below honestly -- 90.71% / 2348 bytes /
// 587 insns against retail's 2376 / 594, frame 0xE8 vs 0x100. The 90.71 note is not stale. Re-tested
// the one engine blocker with new evidence: `u_char none;` declared with the locals and assigned
// `none = MENU_SLOT_NONE;` as the first statement after MenuResetSlotSelection() (retail's
// `ori $fp,$zero,0xFF` sits at 0x6DE0), all seven uses respelled -- BYTE-IDENTICAL 2348 / 587, and
// build/src/menu/main/misc3.c.s shows the constant folded into a FRESH `li $5,0xff` / `li $7,0xff` at
// every use. So cse substitutes a const_int into uses inside the loop, no pseudo survives for loop.c
// to hoist, and lever g-hoisted-loop-invariant-constant cannot apply (it needs a `set reg,const`
// movable; here there is no movable at all). Retail's $fp is written ONCE (0x6DE0) and read six
// times, so it is a single-def constant pseudo this cc1 refuses to keep. Everything else in the diff
// follows from that one home: retail spills arg0/repeat/fileFd/ready/result/chunkIndex (six 8-byte
// slots) where this body spills four and keeps repeat in $s7, fileFd in $s8.
// Read retail's `path` address off the same body while there: `addiu $s7,$sp,0x50` in the preheader
// and `addu a0,$s7,zero` at exactly the three string-building sites (0x7220 strcpy, 0x7260 strcat,
// 0x7274 erase) while the open/erase sites re-form `addiu a0,$sp,0x50` -- this body keeps &path in a
// register at ALL sites, so its &path allocno is longer-lived than retail's (a second, separate
// home difference, not the sentinel).
// Presets stand (screened in earlier lanes): 2.6.0 -O1 70.6, -O3 51.9, 2.7.2 -O2 78.1, -O3 51.8,
// 2.7.2-cdk 76.1. Permuter not run: below its 99% gate and the residual is a register home, not
// statement order.
// ROUND 719: unparked and measured again honestly -- 90.71% / 2348 bytes / 587 insns against retail's
// 2376 / 594, frame 0xE8 vs 0x100. Read the FULL side-by-side hunk by hunk: every differing line
// traces to the one documented cause, and nothing else is left. Retail's `li s8,0xff` ($fp) in the
// loop preheader feeds six sites; this body emits `li a3,0xff` at each (six insns = 24 of the 28
// missing bytes). The remaining effects downstream of that register: retail spills `repeat` as a
// WORD (`sw a3,176(sp)` = 0xB0, reloaded for the loop test) and `fileFd` to 0xB8 (`sw s1,184(sp)` in
// the open-retry loop, `lw a0,184(sp)` for close), because $fp is taken, and spills six scalars;
// this body keeps repeat in $s7 and fileFd in $s8 and spills four. Same rotation after that: retail
// card $s5 / freeChunk $s6, body card $s6 / freeChunk $s2. Two of the differing lines are the
// typed-access relocation artefact, not a difference: the prefix memcpy's second half reads
// g_MenuCardPathPrefix0 + 4 where retail names D_801C50AC (link-identical, see SECOND EXCEPTION).
// The retry loops' exhaust branches (item (e) of the note above), the shared erase/close tail and
// every block-loop hunk now MATCH apart from renumbered branch offsets, so (e) is closed by this
// body. Item (d) (the
// load-address `addu v0,v0,v1` at the chunks[].index chain) is closed by lever
// b-a-dying-temp-result-is-tied-by-local-alloc: when both inputs of a load address die at the add,
// local-alloc ties the result through the commutative constraint, so no parenthesisation flips it
// (the embedded-assignment spellings are store-address levers only). Not re-tried: the sentinel
// local spellings measured dead in rounds 663, 669 and 699.
// ROUND 740: un-parked and re-measured honestly -- 90.71% / 2348 bytes / 587 insns vs retail's
// 2376 / 594, so the number above is not stale. Tried the lever-533 shape that closes this in
// gcc 2.7.2 (lever a-constant-assigned-inside-the-loop-hoists-into-the-preheader): `u_char none;`
// plus `none = MENU_SLOT_NONE;` as the loop body's FIRST statement (a real movable inside the loop,
// which is also where retail's preheader `ori $fp,$zero,0xFF` sits) with its single use at the
// FARTHEST site from the def (`previousCardSlotCounts[1] = none;`, retail 0x71FC) and the other five
// sites left as literals. Measured 90.85% / 2344 bytes / 586 insns -- a percentage point up but 4
// bytes further from retail's 2376, and the object still holds THIRTEEN fresh `li $5/$7,0xff` inside
// func_801CBD90 and no callee-saved home, so cse substitutes the const into uses in blocks far beyond
// its def and no movable reaches loop.c at all. That closes the last spelling of this residual for
// 2.6.0; the honest body (five literals + one local read) is kept, not the 90.85 hack.
/*
// PARK_LIVE: 90.71% 2348 bytes / 587 insns, retail 2376/594
u_char func_801CBD90(u_char a0) {
    char newPath[0x40];
    char path[0x40];
    MenuCardPrefix prefix;
    char chunkDigit[2];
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
    s32 sum;
    s32 count;

    chunkIndex = MENU_CHUNK_INDEX_NONE;
    ready = 1;
    repeat = 1;
    arg0 = a0;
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
                            chunkIndex = g_Menu->menuUnk2->chunks[g_Menu->menuUnk2->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot]]].index;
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
                    erase(path);
                    break;
                }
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
                    close(0);
                    erase(path);
                    goto freeWindow;
                }
            }
            offset = 0x100;
            pBuffer = HeapAlloc(0x1F00, 1);
            bzero(pBuffer, 0x1F00);
            pData = pBuffer;
            func_801CBA4C((MenuSaveSlotHeader*)pBuffer, card, chunkIndex);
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
                        close(fileFd);
                        strcpy(path, (char*)&prefix);
                        strcat(path, (char*)D_801C50B8);
                        erase(path);
                        goto freeBuffer;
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
                if (rename(path, newPath) != 0) {
                    fd = 0;
                    MenuWaitCardOperationFrames(card);
                }
                if (fd != 0) {
                    break;
                }
                retry--;
                if (retry == 0) {
                    erase(path);
                    break;
                }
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
                textId = 0x5C;
            } else {
                textId = 0x35;
            }
            MenuLoadWindow2Text(textId, MENU_WINDOW_TEXT_NONE, 0);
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
            if (arg0 == 0) {
                repeat = 0;
            }
            break;
        case 2:
            repeat = 0;
            break;
        }
    }
    g_Menu->menuUnk2->cardPollMode = 1;
    g_Menu->unk334 = 1;
    return result;
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CBD90);











/* Best attempt: 2936 bytes / 734 insns vs retail's 2960 bytes (objdiff 80.29% -- the
   fuzzy score went DOWN from 81.46% while 51 fewer lines differ, so judge this one by
   the byte count and the instruction diff, not the percentage). Frame 0x530 and the
   saved set (ra, $fp, s0-s7 -- no $s8) now match retail exactly.
   CLOSED THIS ROUND: the 8-byte frame gap and the $fp mystery. Retail's
   `addiu $fp,$sp,0x98` right after MenuResetSlotSelection() is a POINTER LOCAL to
   tempPath (`pTempName = tempPath;`), not a frame pointer: gcc 2.6.0 allocates $fp as
   an ordinary callee-saved register, so the pointer is live from entry to exit. Retail
   uses it at exactly the 3 places the temp name is REBUILT (the strcpy+strcat after the
   prefixes, the two block-loop failure exits that end in the shared .L801CCF00, and the
   rename before copyDone) and uses `addiu a0,$sp,0x98` at the 6 places that pass
   tempPath to open/erase -- which is also why retail's open(tempPath,2) exhaust does not
   cross-jump into .L801CCF00: different arriving register. +32 bytes, +10 insns, one
   more $fp, 51 fewer differing lines.
//    The save-COPY routine of the card submenu: it
//    moves the record of the selected slot
//    (records[slotRecordIndexes[g_MenuCardSlotOrder[selectedSlot]]]) from the card
//    the slot lives on to the OTHER card -- read its file a 0x200 block at a time
//    and write the blocks to that card's D_801C50B8 temp name, then rename it to
//    prefix+ids. Everything below the first MenuHandleCardSlotInput arm keys off the
//    DESTINATION card: retail's index is `sltiu` of selectedSlot / MENU_CARD_SLOT_COUNT,
//    i.e. otherCard = (ownCard == 0), and that value indexes
//    cardStatus/cardErrorCodes/g_MenuCardSlotTotals/cardSlotCounts and is the
//    MenuWaitForCardStatusChange and write-arm MenuWaitCardOperationFrames argument,
//    while the SOURCE-file retries (open(ownPath), read(headerBlock), the block-read
//    arm) pass ownCard (`lbu a0,0x4E0($sp)` in retail). Those three now pass ownCard
//    (+0.29%).
//    FIXED THIS ROUND: the body did not compile at all -- `MenuWaitCardOperationFrames(card)`
//    kept a name that no longer exists, so the old 81.86% note was measured against a
//    STALE object. Now six waits with retail's arguments.
//    FIXED THIS ROUND: the two block-loop failure exits are the ONE shared retail
//    block `.L801CCF00` = close(fileFd); close(destFd); strcpy(tempPath, ownPath-slot);
//    strcat(tempPath, D_801C50B8); erase(tempPath); goto copyDone (retail reaches it
//    from both loops with `j`, i.e. gcc cross-jumped the two copies). Adding the
//    strcpy/strcat rebuild before erase produced exactly that merge.
//    Residuals, in order of what is left:
//    (1) STILL 24 bytes / 23 insns short after the $fp pointer lever. The body is
//        missing retail's SECOND evaluation of the destination-card test: at 0x310
//        retail recomputes `lui a0,0x8888; lw v1,0x4F7C(menuUnk2); mult; subu;
//        sltiu s4,s4,1` where this body reuses the `otherCard` local from the first
//        arm, so `otherCard` cannot be a named local in the source. Related and
//        measured on retail's side: ownCard is a WORD local at 0x4E0 stored only in
//        the two prefix arms (`sw $zero,0x4E0($sp)` / `sw $a3,0x4E0($sp)`), never
//        from the division, and `ok` lives in $s7 here (`move $s7,$zero`) while this
//        body spills it to 0x500 ($s7 is free now that $fp has the temp pointer).
//        That trio -- rename ownCard, drop/spell the second division, get `ok` into
//        $s7 -- is the next thing to try; the `ok` spill is the bigger one because
//        it is 6 extra sb/lbu pairs.
//    (2) SEMANTICS QUESTION in the cardErrorCodes[otherCard] == -2 arm: retail is
//        `beqz v0` straight off MenuWaitForCardStatusChange, i.e. the
//        shouldUpdatePosition[0] = 1 block runs when the call returns NON-zero, so
//        the honest spelling is `!= 0`. That spelling measures 81.46% while `== 0`
//        (wrong code) measured 82.15%; with 82% of the body still off, do not read
//        anything into the 0.7%, keep `!= 0`.
//    (3) MenuIsSlotUsable(0) needs no `andi 0xff` in retail (`bnez v0` straight off
//        the jal) but the u_char return type of this file's own definition forces
//        one; the prototype is the thing to test, not the call.
//    (4) MENU_CARD_PREFIX COPY IS A STRUCT ASSIGNMENT in retail (lw + lh, `sh` for
//        the 2-byte tail) where `memcpy(&x, &g_MenuCardPathPrefix0, 6)` (the idiom
//        MenuLoadCardChunk uses) emits a different shape; `ownPrefix =
//        g_MenuCardPathPrefix0;` gives lw + lw + sw + sw (reads the struct as 8
//        bytes), so neither spelling is proven here yet.
//    (5) Every stack offset still differs by the 8-byte frame gap. Retail's array
//        layout is sp+0x10 otherPath, sp+0x50 ownPath, sp+0x90 a prefix, sp+0x98
//        tempPath ($fp), sp+0xE0 block, sp+0x2E0 headerBlock, sp+0x4E0 ownCard,
//        0x4E8 ready, 0x4F0 result, 0x4F8 chunkMissing; finding which local this body
//        is missing is what closes (1).
//    Tried: card as the destination index and as the own-card index (2.4% worse),
//    the read/write arms of the block loop in both orders (retail's read is the
//    fall-through: +1.4%), a `slot` local for MenuFindFirstValidSlot, the own/other
//    prefix swap folded out of the arm, the wait-argument assignment above, the
//    shared-exit rebuild above, `== 0` vs `!= 0` in the -2 arm.
//    Not tried: a pointer local for the temp path (residual 1), the permuter (81.5%
//    is far below its floor: structure is still moving), the prefix copy spellings.
//    Was 757 insns / 2960 bytes retail. */
// Best attempt: 2992 bytes / 748 insns vs retail's 2960 bytes / 757 insns,
// objdiff 81.57% (was 80.29% / 2936 / 734). Frame 0x530, the saved set
// (ra, $fp, s0-s7) and the array layout (otherPath sp+0x10, ownPath sp+0x50,
// a prefix sp+0x90, tempPath sp+0x98 = $fp, block sp+0xE0, headerBlock sp+0x2E0,
// ownCard sp+0x4E0, ready 0x4E8, result 0x4F0, chunkMissing 0x4F8) match retail.
// CLOSED THIS ROUND: retail's SECOND evaluation of the destination-card test
// (the mult 0x88888889 chain at 0x310). gcc only re-derives it if the source
// recomputes it, because the 'selectedSlot' load cannot be CSE'd across the
// MenuLoadWindow2Text/MenuCreateWindow2Strings calls in between. Re-assigning
//         otherCard = (g_Menu->menuUnk2->selectedSlot / MENU_CARD_SLOT_COUNT) == 0;
// as the first statement of the third 'if (ok)' block (the own/other prefix one)
// put retail's second chain back and bought +1.28% / +14 insns.
// REMAINING RESIDUAL: 'ok' is spilled to sp+0x500 here (six sb/lbu pairs) where
// retail keeps it in $s7; one value is live in this body that retail does not
// keep, so the allocator has one fewer callee-saved register (otherCard lands in
// $s5, retail's in $s4). Everything after that is the same code with registers
// shifted, so this is one liveness difference, not structure.
// MEASURED AND REVERTED: otherCard = (... / MENU_CARD_SLOT_COUNT) == 0 at the
// first site with ownCard = otherCard in the two prefix arms (retail stores the
// constants 0/1 to sp+0x4E0 in those arms, which only makes sense if ownCard is
// assigned there, not from the division) -- 81.57% / 2996 / 749, no gain.
// Earlier measured: the read/write arms of the block loop in both orders (retail's
// read is the fall-through), a 'slot' local for MenuFindFirstValidSlot, the
// own/other prefix swap folded out of the arm, '== 0' vs '!= 0' in the -2 arm
// (the honest '!= 0' spelling stands), the prefix copy as a struct assignment vs
// memcpy vs a byte copy, the shared-exit rebuild before erase.
// NOT TRIED: the permuter (81.5% is far below its floor); the exact source of the
// extra live value above.
// SUPERSEDED by the PARKED 88.98% note below. 83.71%: retail is 3028 bytes / 757 insns; this body is 2992 / 748, so it is 9 instructions SHORT (the older notes below that say 'retail 2960 bytes' are stale: the stub .s spans 0x76D8..0x82AC = 3028 bytes).
// Frame 0x530, the saved set (ra,$fp,s0-s7) and every stack slot match retail: otherPath 0x10, ownPath 0x50, readPath 0x58, tempPath 0x98 ($fp = pTempName), otherPrefix 0xD8, block 0xE0, headerBlock 0x2E0, ownCard 0x4E0, ready 0x4E8, result 0x4F0, chunkMissing 0x4F8.
// RESIDUAL: 'ok' is spilled to 0x500 (6 sb + 6 lbu) where retail keeps it in $s7 (andi $v0,$s7,0xFF), so otherCard lands in $s5 against retail's $s4 and every later register is shifted; that spill alone is +12 bytes, so ~15 instructions are also missing somewhere.
// CLOSED THIS ROUND (+2.14%): (1) ownCard takes literal 0/1 in the two prefix arms - retail never stores the selectedSlot/10 quotient, the first division is only 'otherCard = (selectedSlot / MENU_CARD_SLOT_COUNT) == 0;'; (2) the prefix copy is memcpy(&x, &g_MenuCardPathPrefixN, 6), this file's own idiom (lw+lh+sw+sh) - a struct assignment reads 8 bytes (lw+lw+sw+sw); (3) u8 block[0x200] must be declared BEFORE u8 headerBlock[0x200]; (4) the arms are spelled 'if (otherCard != 0) {prefix0, ownCard=0} else {prefix1, ownCard=1}' so retail's fall-through is the otherCard!=0 arm; (5) 'repeat = 1;' is the FIRST initialisation, before chunkMissing/ready/result.
// ALSO SEEN: the tail's chunkMissing test has the opposite polarity in retail (its delay slot holds 0xAC and jumps over the 0x44 line) - flipping those if arms not tried.
// NOT TRIED: where the 9 missing instructions are; any type or declaration-order change that gets 'ok' into $s7; the permuter (83.7% is below its floor while structure is still moving).
// PARKED 88.98% (best). Retail 3028 bytes / 757 insns; this body 3008 bytes / 752,
// so it is 5 instructions SHORT. Frame 0x530, the saved set (ra,$fp,s0-s7) and the
// stack slots all match retail: otherPath 0x10, ownPath 0x50 (== otherPrefix, proven
// by format(a0 = sp+0x50) in the -2 arm), pTempName 0x98 ($fp), ownPrefix 0xD8,
// block 0xE0, headerBlock 0x2E0, ownCard 0x4E0, ready 0x4E8, result 0x4F0,
// chunkMissing 0x4F8.
// CLOSED THIS ROUND, 83.71 -> 88.98: (1) the headerBlock write loop's
// retry-exhaustion does NOT goto copyDone in retail - at 0x7F80 it is close(fileFd),
// close(destFd), erase(tempPath) and then FALLS THROUGH into
// MenuSetCellGridPanelState(1) and the block-copy loop, so the source spelling is a
// bare break (adding retail's 'destFd = 0' there measured 83.44 / 747, worse: that
// store is an allocator artifact); (2) ownCard is a u8 - retail reads it with
// 'lbu a0,0x4E0(sp)' where the s32 spelling loads a word and andis (+1.07);
// (3) retail RE-DERIVES recordIndex at the second strcat (lw 0x4F7C, lw 812, the
// g_MenuCardSlotOrder load, then 'addu v0,v1,v0' + 'lbu v0,20398(v0)' = the
// slotRecordIndexes byte at 0x4FAE, then the x*0x5C+0x18 chain), so the source
// recomputes g_MenuCardSlotOrder[selectedSlot] before the otherPath strcat (+3.87).
// RESIDUAL 1 (regalloc): ok is spilled to 0x500 (6 sb + 6 lbu) where retail keeps it
// in $s7; otherCard is $s5 here against retail's $s4, so every later register is
// shifted. Retail gives i and retry ONE register ($s0: 'ori s0,0,3' in the read arm's
// bnez delay slot, 'addiu s0,s0,-1' in both retry loops, i read as 'bnez s0'), this
// body keeps them apart ($s0 = i, $s1 = retry), and that extra callee-saved value is
// what spills ok. Retail's block write arm has NO retry init at all - its counter
// starts at i = 1, so retail's write arm retries ONCE. The only source shape that
// emits that is a missing 'retry = 3' in the write arm, i.e. UB by this body's
// spelling, so it was not tried.
// RESIDUAL 2 (5 insns): the final records-clearing loop. Retail keeps a byte offset
// in a0 and a separate count in v1 ('addu v0,v0,a0; sb zero,88(v0); slti v0,v1,32;
// bnez; addiu a0,a0,92'), this body indexes ('addiu s0,s0,1; addu v0,v0,v1'). Retail
// strength-reduces the index to an offset, so its source likely walks a records
// pointer (records[i].unk58 with i used elsewhere in the same iteration) while this
// body only has the i form - untried direction.
// ALSO SEEN: retail's tail chunkMissing test is NOT reversed. Retail tests fd != 0
// first (0x80B4) and only then does 'lbu 0x4F8 / bnez' (0x80EC); this body already
// has that shape, so the older note claiming the opposite polarity is stale, and the
// 'li a0,0xac' / 'li a0,0x5c' line differences are only operand placement.
// Earlier measured and reverted: the read/write arms in both orders (retail's read is
// the fall-through), a 'slot' local for MenuFindFirstValidSlot, the own/other prefix
// swap folded out of the arm, a struct assignment (reads 8 bytes) vs memcpy vs a byte
// copy for the 6-byte prefix, '== 0' vs '!= 0' in the -2 arm, otherCard from the
// division at the first site.
// NOT TRIED: walking records by pointer in the final loop (residual 2), the permuter
// (752 of retail's 757 instructions, so structure is still open).
// PARKED 89.80% (best; REDO-lane re-measure). Retail 3028 bytes / 757 insns; this body
// 3012 bytes / 753, so 4 instructions and 8 frame bytes (0x530 vs 0x528) SHORT - the
// frame gap says retail owns one more stack local (its saves start at 0x508, ours at
// 0x500), which is also where the missing instructions probably live.
// CLOSED THIS ROUND, 88.98 -> 89.80 (+0.82):
// (1) the final records-clearing loop uses its own local (record), not the function's
// i: retail keeps i in a VOLATILE register there (v1) with a separate byte offset in
// a0 ('addiu v1,v1,1 / addu v0,v0,a0 / sb zero,88(v0) / slti v0,v1,32 / addiu a0,a0,92'),
// and only a variable whose live range is confined to that loop gets one - with the
// shared i gcc kept i in $s0 and swapped the two roles (+0.67).  The loop is now
// INSTRUCTION-IDENTICAL to retail.
// (2) the headerBlock write-retry exhaustion does have retail's 'destFd = 0'
// (0x7F90 'addu s2,zero,zero'): close(fileFd); close(destFd); destFd = 0;
// erase(tempPath); break; (+0.15, 753 insns).
// MEASURED AND REVERTED this round: ownCard as s32 ('sw' stores like retail at 0x4E0,
// and 755 insns - closer to retail's 757) measures 88.79: the word store matches
// retail's two 'sw' but the extra callee-saved/liveness reshuffles the whole register
// assignment and loses more than the store wins.  ownCard stays u8.
// RESIDUAL (all of it one register-assignment permutation, no structural diff left):
// retail {s1 fd, s2 destFd, s3 offset, s4 otherCard, s5 0x200, s6 fileFd, s7 ok,
// s8 pTempName}; this body {s1 destFd, s2 fd, s3 offset, s4 fileFd, s5 otherCard,
// s6 0x200, s7 pTempName, s8 ok} - i.e. allocation priority puts destFd above fd,
// fileFd above otherCard and pTempName above ok.  Register REUSE inside the first
// arm (textCreateId/dupTextId in s1/s2, then fd/destFd in the same pair) is why the
// textual diff overstates the mismatch.
// Two other real (non-register) differences left: (a) gcc hoists &tempPath into s3
// for the three tempPath uses ('addiu s3,sp,152' + 'move a0,s3' where retail re-forms
// 'addiu a0,sp,0x98' each time, +1 insn); (b) the prefix copy reaches
// g_MenuCardPathPrefix0 + 4 where retail names D_801C50AC (relocation only, same
// bytes - the same accepted difference as MenuEnumerateCardSaveFiles above).
// PARKED 89.80% (best; re-measured this lane). Retail 3028 bytes / 757 insns; this
// body 3012 bytes / 753. Frame 0x528 vs retail 0x530.
// NEW THIS LANE (each measured, then reverted; the numbers are the value here):
// (1) ownCard as s32 DOES reproduce retail's two word stores at 0x4E0 ('sw zero' /
//     'sw a3'), but all three reads then come out 'lw a3,1248(sp)' where retail has
//     'lbu a0,1248(sp)'. That variant is 3024 bytes / 756 insns (2 closer than this
//     body on BOTH counts) yet objdiff 88.73, i.e. 1.07 BELOW this body, because the
//     extra callee-saved liveness reshuffles the whole permutation. So retail's
//     object has a WORD store and BYTE loads on the same slot 0x4E0: 'u8 ownCard'
//     cannot give the 'sw' and 's32 ownCard' cannot give the 'lbu'. Neither
//     declaration is the original one - that is the real open question here.
// (2) retail's 'blez $v0' at 0x7B60 (cardSlotCounts guard) against this body's
//     'beqz' is NOT reachable by casting: 'if ((s32)...->cardSlotCounts[otherCard] > 0)'
//     is folded away by cc1 and yields a byte-identical object (same 446 diff lines,
//     same 89.80); an s8 cast would emit 'lb', not retail's 'lbu'.
// (3) THE FRAME GAP IS A DEAD SLOT, not a live buffer. Retail's four byte locals sit
//     8 bytes apart at 0x4E0/0x4E8/0x4F0/0x4F8, so its save area starting at 0x508
//     means one more 8-byte slot at 0x500 than this body has - and nothing in retail
//     touches 0x500 at all ('grep 0x500($sp)' on the stub .s: no hits). The fifth byte
//     local is DEAD in the final code. Do not chase it by spilling 'ok' to 0x500: the
//     83.71% note above did exactly that and lost $s7, where retail keeps ok.
// (4) LEAD EXAMINED AND KILLED: this body emits a SECOND 'lui/lw g_Menu' (3 insns)
//     before the duplicate-record loop where retail reuses the value it loaded at
//     0x7B40 for the guard - a CSE miss on our side. It is NOT a cached-pointer
//     opportunity: retail RELOADS g_Menu on the loop back-edge (0x7BDC, after the
//     strcmp), so the source has no 'Menu *pMenu = g_Menu;' local there and that
//     spelling was not worth a run.
// NEW THIS LANE (each measured, then reverted):
// (5) 's32 ownCard' -> 3024 bytes / 756 insns, objdiff 88.73. The word stores at 0x4E0
//     DO appear ('sw $0' / 'sw $7'), but the three call-site reads then take TWO
//     instructions, 'lw $7,1248($sp)' plus 'andi $4,$7,0xFF' in the jal delay slot,
//     never retail's single 'lbu $a0'. gcc narrows a load to lbu only when the memory
//     reference is already QImode: cc1_probe with 'void h(int *p) { g(*p); }' and
//     g(u_char) gives 'lbu $4,0($4)' under 2.6.0, 2.7.2 and cdk, so the narrowing
//     exists - it just cannot fire for an int-typed variable. That leaves retail's
//     'sw' store plus 'lbu' load on ONE slot as two variables sharing slot 0x4E0
//     (a dead word one plus the byte ownCard), which no C spelling reproduces.
// (6) PRESET SCREENED AND DEAD: under gcc-2.7.2-psx the unit's matched functions do
//     not hold (MenuEnumerateCardSaveFiles 92.23, MenuLoadCardChunk 99.82,
//     MenuHandleCardSlotInput 99.89, MenuBuildSaveTitleSlotNumber 99.89) and this body
//     scores 89.35 there against 88.73 on 2.6.0, so the preset is not the answer.
// PARKED 89.80% (best; re-measured this lane). Retail 3028 bytes / 757 insns; this body 3012 / 753.
// ROUND 757 redo lane: un-parked, re-measured 89.80% / 3012 bytes / 753 insns (retail 3028 / 757); unchanged. Two NEW readings from an opcode-normalised LCS diff of the two dumps (registers and immediates folded), both in the same allocator class as (5): (a) at the strcmp de-dup loop's guard retail has 'blez v0' where this body has 'beq v0,zero' - retail's C compared that u_char count as '> 0' in a shape gcc 2.6.0 did NOT fold to != 0, so the comparison is spelled differently from ours (one instruction either way, no size effect); (b) the 4 missing instructions are the same frame-address-vs-register family as func_801CB184: retail re-forms 'addiu a0,sp,80' at each call site (O501/O515/O519) and this body hoists that stack buffer's address into $s3 and 'move a0,s3's it, which is what shifts the whole callee-saved map by one ($s4/$s5 and $s7/$s8 mirrored throughout, retail's sp+152 in $s8 vs this body's $s7).
// ROUND 772 park lane (89.80%, re-measured: 3012 bytes / 753 insns vs retail 3028 / 757, 446 differing rows; the note block above this line is the accumulated history - read it first, (1)-(6) are all still dead).
// THE 8-BYTE FRAME GAP IS NOW CLOSED AS A QUESTION: levers.md j-the-frame-and-the-slot-offsets (round 414) says that when the real spills already sit on retail's offsets and only the frame is short, the missing bytes are a pseudo that alter_reg gave a slot and reload then rematerialised - 'no declaration closes it'. This body is exactly that case: ready/result/chunkMissing sit at retail's 0x4E8/0x4F0/0x4F8 and the frame is 0x528 where retail has 0x530 with all ten saves 8 low. MEASURED this lane: a dead 'u8 unusedFrame[8];' declared straight after 'headerBlock' (levers j-an-unused-local-array-is / round 445's XenoMenu260 win) DOES buy retail's exact 0x530 frame, its ten save offsets at 0x508..0x52C and costs no instruction - 3012 bytes / 753 insns / 426 differing rows - but it lands BELOW the spills and pushes ready/result/chunkMissing to 0x4F0/0x4F8/0x500, i.e. it trades 20 prologue/epilogue rows for three wrong local slots and reads 89.82% against 89.80%. Reverted: retail's 8 bytes are a FIFTH spilled pseudo (a value live across calls whose reload rematerialised), so the missing value is the cause of both the frame gap and part of the instruction gap, not the frame itself. Do not re-try the dead array, and do not try it in a nested block - expand-time objects always take the lowest free slot, below every spill.
// THE 4 MISSING INSTRUCTIONS are the same family as this unit's own func_801CB184 (levers.md round 723, XenoMenu260): an sp-relative address that retail re-forms per site ('addiu a0,sp,0x98' in three jal delay slots at 0x7E40/0x7EEC/0x7F94, and 'addiu a0,sp,0x58' at 0x7DA4/0x7DDC) is an allocno gcc 2.6.0 keeps in a callee-saved register here. Retail holds BOTH spellings' worth: $fp = sp+0x98 for the 'pTempName' uses (strcpy/strcat/erase/rename) AND the raw re-forms for the 'tempPath' uses (open/erase), so the source already has the two-spelling split this body has - the extra register is not a missing local, it is the allocator refusing the re-form. That is why every 'ok'-to-0x500 or ownCard-as-s32 attempt (items (3) and (5) above) moved the saved map instead of closing the gap.
// Remaining untried directions for a later lane: (a) find the FIFTH live-across-calls value retail keeps (a rematerialisable one - an address); it would fix the frame, the ten save offsets and possibly the register map in one edit, and the place to look is the de-dup/record region where retail keeps g_Menu in a register across loop iterations (0x7B40/0x7BDC) while this body re-loads it (2 extra insns, the offsetting CSE miss); (b) the 'blez' vs 'beq v0,zero' guard at 0x7B60 says that u_char count was compared as '> 0', one instruction either way.
/*
// PARK_LIVE: 89.80% 3012 bytes / 753 insns, retail 3028/757
u_char func_801CC6D8(void) {
    char otherPath[0x40];
    MenuCardPrefix otherPrefix;
    char ownPath[0x40];
    char tempPath[0x40];
    MenuCardPrefix ownPrefix;
    u8 block[0x200];
    u8 headerBlock[0x200];
    u8 ownCard;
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

    repeat = 1;
    chunkMissing = 0;
    ready = 1;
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
                        ok = 0;
                        repeat = 0;
                        g_Menu->pManager->shouldRenderCursors = 0;
                        MenuLoadWindow2Text(0xAC, MENU_WINDOW_TEXT_NONE, 0);
                    }
                }
            }
            if (ok) {
                otherCard = (g_Menu->menuUnk2->selectedSlot / MENU_CARD_SLOT_COUNT) == 0;
                if (otherCard != 0) {
                    memcpy(&ownPrefix, &g_MenuCardPathPrefix0, 6);
                    memcpy(&otherPrefix, &g_MenuCardPathPrefix1, 6);
                    ownCard = 0;
                } else {
                    memcpy(&ownPrefix, &g_MenuCardPathPrefix1, 6);
                    memcpy(&otherPrefix, &g_MenuCardPathPrefix0, 6);
                    ownCard = 1;
                }
                if (g_Menu->menuUnk2->cardErrorCodes[otherCard] == -2) {
                    if (MenuWaitForCardStatusChange(otherCard) != 0) {
                        g_Menu->pCursors->shouldUpdatePosition[0] = 1;
                        break;
                    }
                    MenuCreateWindow2Strings(0x26);
                    if (format((char*)&otherPrefix) != 0) {
                        MenuFreeWindow2Strings();
                        MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                    } else {
                        MenuFreeWindow2Strings();
                        ok = 0;
                    }
                }
                if (ok) {
                    i = 0;
                    if (g_Menu->menuUnk2->cardSlotCounts[otherCard] > 0) {
                        do {
                            if (strcmp(g_Menu->menuUnk2->records[g_Menu->menuUnk2->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->menuUnk2->selectedSlot]]].ids,
                                    g_Menu->menuUnk2->records[otherCard * MENU_CARD_RECORD_COUNT + i].ids) == 0) {
                                i = MENU_SLOT_NONE;
                                break;
                            }
                            i++;
                        } while (i < g_Menu->menuUnk2->cardSlotCounts[otherCard]);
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
                            MenuWaitCardOperationFrames(ownCard);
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
                            if (read(fileFd, headerBlock, 0x200) == -1) {
                                fd = 0;
                                MenuWaitCardOperationFrames(ownCard);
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
                                    close(fileFd);
                                    erase(tempPath);
                                    goto copyDone;
                                }
                            }
                            retry = 3;
                            offset = 0x200;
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
                            MenuSetCellGridPanelState(1);
                            i = 0;
                            while (1) {
                                MenuRenderFrame();
                                if (!i) {
                                    retry = 3;
                                    while (1) {
                                        if (read(fileFd, block, 0x200) != 0x200) {
                                            fd = 0;
                                            MenuWaitCardOperationFrames(ownCard);
                                        }
                                        if (fd != 0) {
                                            break;
                                        }
                                        retry--;
                                        if (retry == 0) {
                                            close(fileFd);
                                            close(destFd);
                                            strcpy(pTempName, (char*)&otherPrefix);
                                            strcat(pTempName, D_801C50B8);
                                            erase(pTempName);
                                            goto copyDone;
                                        }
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
                                            close(fileFd);
                                            close(destFd);
                                            strcpy(pTempName, (char*)&otherPrefix);
                                            strcat(pTempName, D_801C50B8);
                                            erase(pTempName);
                                            goto copyDone;
                                        }
                                    }
                                    offset += 0x200;
                                    if (offset >= (headerBlock[3] << 13)) {
                                        break;
                                    }
                                    i = 0;
                                }
                            }
                            close(destFd);
                            close(fileFd);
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
                    textId = 0x5C;
                } else if (chunkMissing) {
                    textId = 0xAC;
                } else {
                    textId = 0x44;
                }
                MenuLoadWindow2Text(textId, MENU_WINDOW_TEXT_NONE, 0);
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
        updateCursor:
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
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801CC6D8);


