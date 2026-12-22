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

extern void BattleUpdateFrame(void);
extern void HeapFree(void *pMem);
extern void func_8008FC1C(s32, s32, s32, s32, u8);
extern s32 BattleDrawSpritePackage(s32, s32, s16, s16);
extern void BattleSetPolyFT4RectH13(POLY_FT4 *p, s16 x, s16 y, u8 u, u8 v, s16 dx);
extern void BattleLoadImageAndSync(RECT *pRect, u_long *pData);
extern void *BattleAllocTextBuffer(s32);
extern void bzero(void *p, s32 n);
extern u8 *GetStringEntry(u8 *, s32);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern u8 g_BattleCommandGridAltIds[];
extern void *BattleAllocHeapBlock(s32, s32);
extern void BattleInitSlotPrims(s32);
extern void func_8008F6E4(u8, s32, s32, s32, s32);
extern void BattleDrawSpriteQuad(u8, s32, s32, s32, u16);
extern void BattleBuildTileRow0Prims(u8, s32, s32, s32);
extern void BattleBuildTileRow1Prims(u8, s32, s32, s32, u16);
extern void BattleBuildTileRow2Prims(u8, s32, s32, s32);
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
extern u8 BattleRunTargetSlotSelection(u16, u8, s32);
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

// ROUND 446 RE-MEASURE: 89.25% at retail's EXACT 452 bytes / 113 insns under the unit's gcc-2.6.0 (the 86.50 this note used to carry was measured under 2.7.2; 2.7.2 re-measures 86.50 now, -O3 89.25, -G0 and 2.7.2-cdk do not compile). The callee-saved SET is already retail's (s0-s5 + ra, frame 0x50) and every instruction of the body and epilogue is retail's; the whole residual is the ENTRY BLOCK's ORDER, 21 diff lines. Retail: lui/lw g_BattleDisplayState BEFORE 'addiu sp,sp,-0x50', then sw s1/move s1,zero (i=0), sw s3/move s3,a0, sw s4/move s4,a1, sw ra, sw s5, sw s2, sw s0, sw zero,0xFC(v0), lbu s2,0x60(sp)+nop (the load-delay slot), beqz s2 with 'move s5,a2' in its delay slot, and 'move s0,a3' AFTER the branch in the fall-through preheader. Ours: 'addiu sp' first, lbu s2 at the very top, then the lui/lw, then the a0/a1/a2/a3 copies, i=0 last, and 'sw zero,0xFC(v0)' pushed into the beqz delay slot. So retail's incoming-stack-arg load is NOT the BB_HEAD insertion that global-alloc makes (that is why it keeps a load-delay nop and sits after the store) - it looks like a reload at its use, and our body makes 2.6.0 hoist it every time. PROBED, not guessed: a cc1_probe of this exact body shape (probe_fc1c.c: one global store, then the same 4-arg loop with a s32 arg3 offset) reproduces OUR entry order under 2.6.0 AND under 2.7.2 AND under 2.7.2-cdk (all three emit 'subu sp; lbu; lw g_State; sw/move pairs'), so no compiler in the repo turns this body into retail's entry. Measured dead this round: 's32 i = 0;'/statement order for i, a 'u8 count; count = arg4;' local (88.84, 456 bytes - adds 'move s2,v1'), 'arg3 += 8' in the for-increment instead of the offset local (89.25 identical).
// ROUND 471 RE-MEASURE: 89.25% again, retail's exact 452 bytes / 113 insns, compiles on the first run under the unit's gcc-2.6.0 (XenoBattle260 - NOT the cdk preset this round's brief named).
// Two new facts measured this round, both narrowing the entry block further.
// (1) IT IS NOT SCHED1: the built build/src/battle/main/misc16_r2.c.i recompiled with the unit's cc1 plus -fno-schedule-insns emits the SAME entry order (subu / sw s2 / lbu s2,0x60(sp) / lw g_BattleDisplayState / copies / i=0 / beq with the store in the delay slot), so the residual is in the RTL stream, as the round-446 note concluded.
// (2) RETAIL'S HOISTED 'lui/lw' ABOVE THE FRAME ADJUST IS REACHABLE IN THIS cc1 - the matched neighbour BattleDrawColumnSpriteCells emits 'lw $2,g_BattleDisplayState' BEFORE 'subu $sp,$sp,32' in this very compile - and the difference between the two is that BattleDrawColumnSpriteCells' entry block has NO incoming-stack-argument load. So the whole residual (the hoisted state load, the store before the lbu, the load-delay nop) hangs on cc1's assign_parms placing the 5th parameter's 'lbu 0x60(sp)' at BB_HEAD, which is exactly what the j-the-callers-single-sw lever below rules out as an aggregate.
// ROUND 485 RE-MEASURE: 89.25% again, retail's exact 452 bytes / 113 insns, first run, no edits needed -
// the ROUND 446 and 471 notes above stand. Lever j-the-callers-single-sw-rules-out-the-aggregate-parameter
// names this function by address and says park on it: the matched caller BattleInitMenuColumnPrims passes
// the 5th argument with a bare 'ori v0,zero,0xE' + 'sw v0,0x10(sp)' in the jal delay slot, so the 5th
// parameter is a SCALAR and the late 'lbu s2,0x60(sp)' cannot be the 4-byte-aggregate shape that moves a
// narrow stack load out of the prologue (and the two in-unit call sites forbid changing the signature
// anyway). Re-parked with no new measurements: nothing is left that rounds 446/471 did not already
// measure (s32/u8 locals, statement orders, -O3, -G0, 2.7.2-cdk, -fno-schedule-insns).
// ROUND 551 re-measure: 89.25% again, retail's exact 452 bytes / 113 insns, first run under the unit's gcc-2.6.0. Residual unchanged and still the ONLY one: the entry block's insn order (21 diff lines, retail 114 insns vs our 113 - the extra one is maspsx's load-delay nop after retail's 'lbu s2,0x60(sp)'). Three NEW facts measured this round in cc1 directly (tools/gcc-2.6.0-psx/cc1 on build/src/battle/main/misc16_r2.c.i): (1) -fschedule-insns2 and -fschedule-insns explicitly ENABLED change NOTHING - the .s is byte-identical to the build's, so no scheduler is the mechanism (this supersedes round 471's -fno-schedule-insns result in the same direction); (2) the entry block's saves come out one-per-register immediately BEFORE the insn that first writes that register (sw 18; lbu 18; sw 19; move 19; ...), with assign_parms' 'lbu 18,96(sp)' right after the frame adjust, where retail defers the arg2/arg3 copies (s5's lands in the beqz delay slot, s0's after the branch) and the lbu to the END of the entry block - so the residual is assign_parms' placement, not statement order; (3) the NOTE ABOVE IS WRONG that 2.7.2-cdk -G0 does not compile this body: it does, but it reallocates to NINE callee-saved (.mask 0x80ff0000, vars=0, s0-s7) against retail's seven + vars=8, so it is not the missing flag set. A flag sweep of {2.6.0,2.7.2,2.7.2-cdk} x {-O2,-O3} x {-G8,-G0} gives our entry order in every combination that keeps retail's callee-saved set (2.6.0 and 2.7.2 both, all four flag pairs), so it is the source shape and it is stuck at a lever the notes already name (j-the-callers-single-sw-rules-out-the-aggregate-parameter: the 5th arg is a scalar per the matched caller BattleInitMenuColumnPrims' 'ori v0,zero,0xE' + 'sw v0,0x10(sp)'). Measured dead earlier and standing: s32/u8 local copies, statement orders, -O3, -G0, 2.7.2-cdk, -fno-schedule-insns.
// ROUND 595 re-measure: 89.25% again, retail's exact 452 bytes / 113 insns, first run under the unit's gcc-2.6.0. The residual is unchanged and is the only one: the 21-line entry block (state load hoisted above the frame adjust in retail, lbu s2,0x60(sp) deferred to the branch, a2/a3 copies deferred into the delay slot and the fall-through) which the round-446/471/485/551 notes below measure exhaustively. NEW this round: swapping the two leading statements ('i = 0;' before the menuColumnPackageCount store, retail's save order starts with s1/move s1,zero) is no change at all - identical 89.25 / 21 lines / 113 insns, so the pseudo order does not follow statement order here either.
// ROUND 658 re-measure: 89.25% again, retail's EXACT 452 bytes / 113 insns, first run under the unit's gcc-2.6.0, body unchanged from rounds 446/471/485/551/595 - every note below stands (not schedulers, not -O3/-G0/2.7.2/2.7.2-cdk, not statement order, and the 5th parameter is a scalar per the caller).
// NEW STRUCTURAL READING THIS ROUND, from the .s alone, which explains why no source spelling moved it: retail's two later parameter copies are NOT in the entry block at all. Its entry block ends at the 'beqz s2,.L8008FCD0' with 'addu s5,a2,zero' in the DELAY SLOT, and 'addu s0,a3,zero' is the first insn of the fall-through block (0x8008FC64, immediately before the loop head at .L8008FC68 with 'ori a0,zero,0x65'). A delay slot filled from the fall-through IS a cross-block move (reorg fill_slots_from_thread), so retail's RTL had arg2's copy and arg3's copy AFTER the branch, while our build has all four copies in the entry block (per the entry-order diff: ours is lbu s2, move s3, move s4, move s5, move s0, move s1, sw ra, beqz; retail is move s1, move s3, move s4, sw ra, sw s5, sw s2, sw s0, store, lbu, beqz). So the residual is PARM-COPY PLACEMENT per basic block, which neither a statement order nor a do-while barrier can produce (the barrier would have to sit between the parm copies and the branch, and the copies are emitted before the body RTL exists).
// Do not re-brief the measured-dead list: s32/u8 count locals (88.84/456, adds move s2,v1), arg3+=8 in the for-increment (identical), i=0 statement order (identical 89.25/21 lines/113), -fno-schedule-insns and explicitly ENABLED schedulers (byte-identical), the {2.6.0,2.7.2,2.7.2-cdk} x {-O2,-O3} x {-G8,-G0} grid (our entry order in every combination that keeps retail's callee-saved set).
// ROUND 678 re-measure: 89.25% again, retail's EXACT 452 bytes, 21 differing lines = the entry block only, first run under the unit's gcc-2.6.0, body unchanged (all notes below stand; not schedulers, not -O3/-G0/2.7.2/2.7.2-cdk, not statement order, 5th parm is a scalar per the matched caller). THIS ROUND's full entry diff, for whoever picks it up: ours = 'subu sp' / 'sw s2' / 'lbu s2,0x60(sp)' / state load / s3,s4,s5,s0 copies / 'sw s1'+'move s1,zero' / 'sw ra' / beqz with the count store IN the delay slot; retail = state load / 'subu sp' / saves+copies s1,s3,s4 / 'sw ra' / 'sw s5' / 'sw s2' / 'sw s0' / count store / 'lbu s2,0x60(sp)' / maspsx nop / beqz with 'move s5,a2' in the slot and 'move s0,a3' as the preheader's first insn. So the single cause is assign_parms' EAGER load of the 5th (stack) parm at BB_HEAD, which pushes the state load below the frame adjust and pulls the a2/a3 copies into the entry block; retail's compiler defers that load to the pre-loop guard at the end of the entry block. Same evidence the round-471 note drew from the matched neighbour BattleDrawColumnSpriteCells (no incoming stack arg -> it DOES hoist the state load above the frame adjust). Dead and measured, do not retry: u8/s32 count locals (88.84/456), offset/i=0 statement orders (identical), -fno-schedule-insns and schedulers enabled (byte-identical), the {2.6.0,2.7.2,2.7.2-cdk} x {-O2,-O3} x {-G8,-G0} grid (our entry order whenever retail's callee-saved set is kept).\n
// ROUND 699 re-measure: 89.25% again, retail's EXACT 452 bytes / 113 insns (retail 114), first run
// under the unit's gcc-2.6.0, body unchanged. Residual unchanged and still entry-block-only (21 lines).
// NEW THIS ROUND, and it closes the last axis: a minimal cc1_probe snippet with the same signature
// (four register parms + one u8 stack parm used only as a loop bound) emits
// 'subu sp / lbu $2,24(sp) / sw $0,g_Count / andi / blez' - gcc 2.6.0 places the stack parm's load
// IMMEDIATELY after the frame adjust at BB_HEAD for ANY source shape, so retail's deferred
// 'lbu s2,0x60(sp)' (at the END of the entry block, after the count store) is unreachable from C on
// this compiler. Together with the round-471/658 fact that this same cc1 DOES hoist a global load
// above the frame adjust when there is no incoming stack parm (matched neighbour
// BattleDrawColumnSpriteCells), the whole residual - the hoisted state load, the a2/a3 copies left in
// the entry block, the count store in the beqz delay slot - is that one assign_parms artefact.
// Do not re-brief the measured-dead list of the notes above: s32/u8 count locals, statement and
// declaration order, -O1/-O3/-G0, the 2.6.0/2.7.2/2.7.2-cdk grid, schedulers explicitly on and off.
// Lever j-the-callers-single-sw-rules-out-the-aggregate-parameter names this function by address and
// says park on it (the 5th argument is a scalar: the matched caller passes 'ori v0,zero,0xE').
// ROUND 718 re-measure: 89.25% again, retail's EXACT 452 bytes, 114 vs our 113 insns, 21 differing
// lines = the entry block only, first run under the unit's gcc-2.6.0, body unchanged since round 446.
// NEW THIS ROUND: the aggregate route of lever j-a-narrow-stack-argument-is was measured on THIS
// unit's compiler with cc1_probe.sh on the same body shape. With the 5th parameter a 4-byte BLKmode
// aggregate, cc1 2.6.0 emits 'subu sp' then the count store then 'lbu $2,0x40(sp)' - retail's
// deferred order, past the store - while the scalar u8 variant of the same snippet loads at BB_HEAD
// before the store, which is exactly our build. So retail's entry block IS reachable from C, and the
// only thing barring it is the signature: that route needs the 5th parameter declared a 4-byte
// struct, and BOTH call sites in this unit are already matched 100% and hand the argument over as a
// bare word - BattleInitMenuColumnPrims 'ori v0,zero,0xE' + 'sw v0,0x10(sp)' in the jal delay slot,
// and BattleBuildCommandGridText the same 'ori' + 'sw v0,0x10(sp)' pair before its jal. Measured
// this round with cc1_probe.sh on the unit's flags: a 4-byte struct passed on from a struct
// parameter is handed over as 'sw $4,0x20(sp)' + 'lwl/lwr' + 'swl/swr' (four insns), never one
// 'ori' + 'sw'; levers.md also records 'sh' + 'sh' from a braced compound literal. Taking the route
// would cost two matched callers to buy at most this one, so it is a SIGNATURE CONFLICT: park here
// and keep the scalar parameter.
// Measured dead earlier and still standing: s32/u8 count locals, statement and declaration order,
// -O1/-O3/-G0, the 2.6.0/2.7.2/2.7.2-cdk grid, schedulers explicitly enabled and disabled, and
// every scalar parm spelling loads at BB_HEAD (assign_parms, not a schedule).
// ROUND 739 re-measure: 89.25% again, retail's EXACT 452 bytes / 113 insns (retail 114),
// 21 differing lines = the entry block only, first run under the unit's gcc-2.6.0, body unchanged
// since round 446. One NEW spelling measured this round and dead: a WORD bound local
// ('s32 n; ... n = arg4; for (offset = arg3; i < n; i++)') is 88.84% / 456 bytes / 114 insns - it
// loads 'lbu v1,96(sp)' then 'andi s2,v1,0xff' and 'blez', i.e. exactly the extra 4 bytes the
// 'u8 count; count = arg4;' local cost in round 446, so widening the copy does not defer the load
// either. Every note below stands: the residual is assign_parms' eager BB_HEAD load of the narrow
// 5th (stack) parameter, which is why retail's lui/lw g_BattleDisplayState hoists above the frame
// adjust and its a2/a3 copies land in the beqz delay slot / after the branch. Round 718 proved the
// only reachable route (a 4-byte BLKmode aggregate parameter) costs both matched callers their
// 'ori v0,zero,0xE' + 'sw v0,0x10(sp)', so this is a SIGNATURE CONFLICT: park, keep the scalar.
// ROUND 771 re-measure: 89.25% / retail's EXACT 452 bytes / 113 insns (retail 114), 21 differing lines = the entry block only, first run under the unit's gcc-2.6.0, body unchanged since round 446. Every note below stands; the residual is assign_parms' eager BB_HEAD load of the narrow 5th (stack) parameter (round 699 cc1_probe proved it for any source shape) and round 718 measured the only reachable route (a 4-byte BLKmode aggregate parameter) as a SIGNATURE CONFLICT: it would cost both matched callers in this unit their 'ori v0,zero,0xE' + 'sw v0,0x10(sp)'. Do not re-brief.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc16_r2", func_8008FC1C);
#else
void func_8008FC1C(s32 arg0, s32 arg1, s32 arg2, s32 arg3, u8 arg4) {
    s32 i;
    s32 offset;
    s32 size;

    g_BattleDisplayState->menuColumnPackageCount = 0;
    i = 0;
    for (offset = arg3; i < arg4; i++) {
        size = BattleDrawSpritePackage(0x65, (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * 0x50 + 0x1E68), arg0, offset);
        g_BattleDisplayState->menuColumnPackageCount = size + g_BattleDisplayState->menuColumnPackageCount;
        offset += 8;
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
}/* 81.85% (400 bytes; retail 0x188 = 100 insns). The array-extern
   `extern s32 g_BattlePrimStartIndex[]` + `g_BattlePrimStartIndex[0]` gave retail's
   `lui s2,%hi / addiu s2,s2,%lo / lw v1,0(s2)` (74.61 -> 81.85); the base is
   `*(u8 **)((u8 *)g_BattleGraphicsWork + 0xA230)`, which reproduces retail's
   `lui at,0x10000 / addu at / lw -0x5DD0(at)` - the earlier `g_BattleGraphicsWork + 0xA230`
   spelling scaled by sizeof(BattleGraphicsWork) and never compiled.
   Remaining: retail keeps index in a1 and reuses s1 for index % 2, ours puts index in s1
   and reuses it for the modulo; retail sets `li a1,0x18 / li a2,0x33 / andi a3,0xf8`
   before it loads the packet base, ours after; and the 0x140 must be added to the
   prim-index product (`sll/addu/sll; addiu a0,a0,0x140`, base in the jal delay slot) where
   gcc folds it onto the base (`addiu v0,t0,0x140; addu a0,a0,v0`). An `ofs` local for
   `prim * 0x28 + 0x140` before `ofs + (s32)pBase` drops it to 65.93.
   Two shapes are load-bearing: the palette store duplicated into BOTH if-arms (gcc
   cross-jumps the shared tail into retail's `j .L80090398`) and the `& 0xF8` / `& 0xD0`
   masks on the u arguments (retail's `andi a3,a3,0xf8` / `andi a3,s1,0xd0`; a plain u8
   parameter gives `andi 0xff`).
*/
/* PARKED 98.70% at retail's exact size (400 bytes / 100 insns) under the unit's gcc-2.6.0.
   Structure, size, instruction multiset, the u8 masks, the duplicated palette store in both
   arms and the two inline `(POLY_FT4 *)(*(u8 **)((u8 *)g_BattleGraphicsWork + 0xA230)) +
   (g_BattlePrimStartIndex[0] + 8 / + 10)` call addresses are all retail's (round 406).
   Residual, ONE cause: a local-alloc tie inside the palette block. Retail loads prim into $v0
   and its prim*5 product into $v1, then reuses $v0 for the pool base, so the join reads
   `sll v1,v1,3`; this build mirrors the pair (prim $v1, product $v0, base $v1). ROUND 419:
   a 3-minute permuter run from THIS body found nothing (1618 iterations, base=130 best=130),
   and an initialised `s32 prim = g_BattlePrimStartIndex[0];` declaration at the top of each
   arm is no change at all. The round-406 dead ends (ofs local for the prim product, POLY_FT4
   pointer + subscript, a do-while tie mover, statement and declaration order, volatile) stand.
*/
/* PARKED 98.70% (400 bytes / 100 insns = retail's exact size), unit gcc-2.6.0 -O2 -G8.
   Residual is ONE mirrored pair: retail loads prim into v0 and its prim*5 into v1 and then reuses v0
   for the pool base; this build mirrors them (prim v1, product v0, base v1), so 30 diff lines are
   register names only. ROUND 432 -dl on the live body: the two qtys are 'Register 89 used 2 times
   across 3 insns in block 1' and 'Register 90 used 2 times across 3 insns in block 1' (and 99/100 in
   block 2), i.e. IDENTICAL priority (floor_log2(2)*2/3 both), so local-alloc's hand-out is a genuine
   tie broken by qty-scan order - neither qty can be given a distinguishing ref/live count without
   changing retail's instruction stream, which is why the 1618-iteration permuter run (round 419,
   base=130 best=130) found nothing. Also dead this round: a u16 pal local assigned before the store in
   each arm (85.09%, 94 insns - the arms stop being cross-jump-mergeable), and a per-arm
   'ofs = g_BattlePrimStartIndex[0] * 0x28' local (91.35%, 104 insns). Earlier dead ends stand: an ofs
   local over the whole expression (65.93), POLY_FT4 pointer + subscript, s32 prim = ...[0] initialisers,
   statement/declaration order, volatile; 2.7.2-cdk compile-fails this body.
*/
// ROUND 446 re-measured 98.70% (400 bytes / 100 insns = retail's exact size, unit gcc-2.6.0). Residual unchanged: ONE mirrored caller-saved pair in the palette block (retail prim=$v0, prim*5=$v1, pool base reuses $v0 and the join reads 'sll v1,v1,3'; this build prim=$v1, product=$v0, base $v1). NEW this round, and KEPT because it is the realistic spelling and measures identically: the store is the prim's clut - '((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0] + 8].clut' (the 0x140 folds into the 0x14E displacement exactly as retail's 'sh a0,334(v0)' shows), and both call bases are 'g_BattleGraphicsWork->pPacketPrims' instead of the '(u8 *)g_BattleGraphicsWork + 0xA230' cast. -dl/-da on this body: the palette block's three qtys are 72 (4 refs/6 insns, ->$v0), 80 (4/4, ->$v1), 86 (4/3, ->$v0), so the contested pair is the prim load (80) against the product; local-alloc hands v0 to the product, retail to the prim. Nothing in the C moves it: 3 prior rounds + a 1618-iteration permuter (base=130 best=130) are on the earlier note, and the store's u8*-plus-0x14E spelling (the pre-round-446 body) measures the same 98.70.
// ROUND 551 re-measure: 98.70%, 400 bytes / 100 insns = retail's exact size. Diff is 30 register-name lines in the palette block only (every instruction, the frame and the saved set are retail's). NEW measured this round: writing the store index base-first ('[8 + g_BattlePrimStartIndex[0]]') is no change at all - same 98.70/30 lines, so qty-scan order is not moved by operand order either. Round 432's -dl reading stands: the two qtys tie on priority (floor_log2(2)*2/3), so the allocation is a qty-scan-order tie; the rotating find_free_reg phase in the block decides it and nothing in the C shifts it (ofs locals, u16 pal locals, POLY_FT4 pointer+subscript, statement/declaration order, volatile, u8*+0x14E spelling, 2.7.2-cdk compile-fails, 1618-iteration permuter base=130 best=130).
// ROUND 595 re-measure: 98.70% again, 400 bytes / 100 insns = retail's exact size, first run, body unchanged. Diff is 30 register-name lines in the palette block only. The four earlier notes below stand in full; the round-432 -dl reading (qtys 89 and 90 identical priority, qty-scan-order tie) and the round-419 1618-iteration permuter (base=130 best=130) close it.
// ROUND 658 re-measure: 98.70% again, 400 bytes / 100 insns = retail's EXACT size, unit gcc-2.6.0 -O2 -G8, first run, body unchanged. The residual is still ONE thing: the palette block's {prim, product, work} triple is allocated one register-step over (retail prim=+v0, product=+v1, work=+v0; ours prim=+v1, product=+v0, work=+v1), 30 register-name lines and nothing else.
// NEW THIS ROUND, the reason no spelling can reach it: the two builds' RTL is IDENTICAL - same insn stream, same size, same frame, same saved set, and both arms/join emit the maspsx macro form (2 insns) rather than an la (3), so the only difference is WHICH of the equal-priority qtys local-alloc processes first, and our cc1 processes the PRODUCT before the prim load while retail's processes the prim first. That order is the qsort tie order over qty_compare_1 (all four block-1 qtys tie on floor_log2(refs)*2/3, quoted from round 432's -dl), i.e. an implementation detail of the sort, not a source shape: the product cannot be created before the value it multiplies, so the one knob the an-exact-refs-and-live-tie lever names is structurally unavailable here.
// Measured dead across rounds (do not retry): u8*+0x14E spelling (=98.70, pre-446 body), typed [prim+8].clut (=98.70, this body), base-first index '[8 + prim]' (no change), u16 pal local per arm (85.09 / 94 insns, kills the arm merge), per-arm ofs local (91.35 / 104), function-scope prim pointer, POLY_FT4*+subscript, statement/declaration order, volatile store, -O3, -G0, 2.7.2, 2.7.2-cdk (9 callee-saved), 1618-iteration permuter base=130 best=130.
// ROUND 678 re-measure: 98.70%, 400 bytes / 100 insns = retail's exact size, unit gcc-2.6.0 -O2 -G8, body unchanged, first run. Residual = the palette block's `{prim, product, work}` triple one register-step over (retail prim=$v0 product=$v1 work=$v0, ours prim=$v1 product=$v0 work=$v1), 30 register-name lines and nothing else. NEW THIS ROUND, the preset question closed with numbers: try_flags on this body scores 55.79 under gcc-2.7.2-cdk and 81.95 under gcc-2.7.2 against 98.70 under the unit's 2.6.0, so no compiler in the repo hands the pair out retail's way. Every spelling the earlier notes list stays dead (u8*+0x14E, typed [prim+8].clut, base-first [8+prim], u16 pal per arm, per-arm ofs local, function-scope prim pointer, POLY_FT4*+subscript, statement/declaration order, volatile, -O3, -G0, 1618-iteration permuter base=130 best=130).\n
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
// PARKED 68.62% (544 bytes / 136 insns; retail's 0x254 = 596 / 149). Re-measured from
// scratch under the unit's gcc-2.6.0; the old 36.86 body was measured under 2.7.2 and also
// multiplied the `s32 g_BattlePrimStartIndex[]` array by 0x28, which cannot compile.
// What matches: the slti 0x68 / -0x68 / vofs 0x10 split, `pal` live in a1 across the join
// from either palette symbol, the (primIdx*0x28 + K) strides, all four BattleSetPolyFT4Rect
// argument sets (u 0 / 0x78 / vofs / vofs|0x40, v = index narrowed to u8 once, dx 0x60 and
// 0x10, dy 0x68) and the trailing lbu/sb of the prim index at +0x668.
// THE WHOLE 13-INSTRUCTION GAP IS ONE BLOCK: retail's first palette store sits inside BOTH
// if-arms (the store at +0xE duplicated, ~12 instructions each, each arm also re-forming
// `lui/addiu &g_BattlePrimStartIndex`), while gcc 2.6.0 cross-jumps my two identical arm
// tails into the join and drops the copy - the same cross-jump func_80090310's note above
// hit. To match, the arms have to differ in pseudo-registers; tried and still merged: the
// store written twice from the inline expression, and a per-arm `u16 *pSlot = ...;
// *pSlot = pal;` local. The body is 13 instructions short, so no amount of register work
// can finish it - the duplicated arm tail is the target.
// Tried and dead: `s32 *pPrim = g_BattlePrimStartIndex` + `*pPrim` at every site (532
// bytes, 68.22, and no lui/addiu form, unlike BattleDrawCommandCellIcons), `vofs = 0` hoisted above the
// if (identical 544), gcc-2.7.2 (56.88), gcc-2.7.2-cdk (compile-failed).
// ROUND 427 RE-MEASURE: still 68.62% (544 bytes / 136 insns; retail 0x254 = 596 / 149) with
// the body below unchanged, so the note above stands. Measured and dead this round: the
// single store after the if with 'vofs = 0' hoisted to the top (56.14%, 132 insns - it
// loses retail's duplicated arm), gcc-2.6.0 -O1 (43.08%) and -O3 (68.62%, identical to
// -O2). The 13-instruction hole is retail's duplicated palette store, which this cc1
// always cross-jumps into the join.
// PARKED 68.62% (544 bytes / 136 insns; retail 0x254 = 596 / 149). ROUND 552 re-measure of
// the body below, unchanged: 68.62. Shape that is exact: the slti 104/-104/vofs 0x10 split,
// pal surviving the join in a1, the (primIdx*0x28 + K) strides and the four
// BattleSetPolyFT4Rect argument sets (u 0 / 0x78 / vofs / vofs|0x40, v = index narrowed to
// u8 once, dx 0x60 then 0x10, dy 0x68), and the trailing lbu/sb of the prim index at 0x668.
// THE 13-INSTRUCTION HOLE, re-diagnosed this round: retail STORES the palette word inside
// BOTH arms (each arm loads pPacketPrims, forms primIdx*0x28 and does 'sh a1,0xE(v0)');
// this cc1 keeps one palette load per arm but SINKS the address chain and the store into
// the join, so each arm ends at 'j <.L800909F4>' with only its palette in flight - that is
// jump optimisation merging the identical arm tails (the arms differ only in the palette
// symbol, which is the arm's first instruction of the tail). Nothing in the source dodges
// it: writing the store twice inline, a per-arm 'u16 *pSlot = ...; *pSlot = pal;' local, and
// the single-store-after-the-if form (56.14) were all measured in earlier rounds.
// ROUND 552 lead, measured and NOT available: '-fno-cross-jumping' (and the older
// '-fno-cross-jump') are rejected by this cc1/maspsx pair - try_flags prints compile-failed
// for both under 2.6.0 and 2.7.2 - so the merge cannot be turned off from a flag. gcc-2.7.2
// scores 57.11 on this body. A different spelling that makes the two arm tails differ (or a
// 2.6.0 build with cross-jumping off) is what this function needs.
// PARKED 73.72% (544 bytes / 136 insns; retail's 0x254 = 596 bytes / 149 insns). Re-measured
// from scratch under the unit's gcc-2.6.0 this round; the old park was 68.62 at the same size.
// BEST BODY IS BELOW. What is exact now: the slti 104 / -104 / vofs 0x10 split, pal live in one
// register across the join, all four BattleSetPolyFT4Rect argument sets, the trailing lbu/sb at
// +0x668, and the CALL-SITE chains. The chains only came out right when each prim pointer was
// written base-first through a byte pointer:
//     (POLY_FT4 *)((u8 *)pPrims + (idx * 0x28 + K))      retail: sll/addu/sll, addiu K, addu base in the jal slot
// not  (POLY_FT4 *)(idx * 0x28 + (s32)pPrims)           -> gcc folds K onto the base (addiu v0,v0,K)
// not  (POLY_FT4 *)(pPrims + idx * 0x28 + K)            -> addiu K lands in the jal delay slot (68.62)
// THE 52-BYTE HOLE IS ONE THING: retail keeps the whole palette store inside BOTH if-arms (each arm
// re-forms &g_BattlePrimStartIndex, loads pPrims and does sh a1,14(v0), then reloads the index);
// this cc1's jump pass moves that identical 13-instruction arm tail into the join, leaving each arm
// with a DEAD 'lw $4,g_BattlePrimStartIndex'. The two arms are textually identical in RTL apart
// from the palette symbol, so no source spelling stops it: measured and dead this round and before -
// store written twice inline, per-arm 'u16 *pSlot' local, a 'do { } while (0);' block barrier
// between the two stores (identical 544/68.62 -> no RTL, no effect), the single store after the if
// (56.14), 's32 *pPrim = g_BattlePrimStartIndex' at every site (532 bytes). -fno-cross-jumping /
// -fno-cross-jump are rejected by this cc1, so the merge cannot be turned off from a flag; gcc-2.7.2
// scores 57.11 on the old body, gcc-2.7.2-cdk 46.21 (this round, this body), so it is not a preset
// question either. This is the same cross-jump that func_80090310's note hit.
// NEXT: a cc1 whose jump pass does not merge identical arm tails (retail's Psy-Q 2.6.0 build looks
// like it). Retail's remaining per-site shape (lw idx, lw gw, ..., lw prims BEFORE the last sll,
// addiu K, sw, jal, addu) also differs only in the scheduling of the prims load.
// PARKED 90.85% at retail's EXACT size (596 bytes / 149 insns), unit gcc-2.6.0 -O2 -G8.
// ROUND 605 FOUND THE REAL SOURCE SHAPE, which the five earlier notes below missed: the 0x5E palette
// store is written INSIDE BOTH if-arms too (four stores in the source: 0xE and 0x5E in each arm), not
// once after the if. That is what produces retail's duplicated per-arm chain (the 52-byte hole the
// 73.72 park blamed on cross-jumping) - no cc1 flag is involved. And 'vofs = 0;' belongs BEFORE the
// if, not in the else arm: retail's 'move s4,zero' sits in the entry block, so the else arm has no
// store there and maspsx supplies the load-delay nop after its last 'lw' (that nop is retail's 149th
// insn). With both, the body compiles to retail's exact 596 bytes / 149 insns in address order.
// RESIDUAL, two parts, both in the per-arm palette-store block.
// (1) ADDRESS FORM: retail holds &g_BattlePrimStartIndex in a2 per arm ('lui a2,%hi; addiu a2,%lo;
//     lw v0,0(a2)' then 'lw v1,0(a2)' for the second store); a plain 'g_BattlePrimStartIndex[0]'
//     makes cc1 emit a bare 'lw ,sym' per read (maspsx: lui+lw), same 4 insns per arm but the value
//     lands in the address register. MEASURED: spelling the read '*(&g_BattlePrimStartIndex[0])'
//     DOES produce retail's la+lw 0(a2) form (probe-confirmed) but scores 87.81% / 620 bytes here
//     because the two arms then allocate the idx-address/gw pair MIRRORED (A: a0/a1, B: a1/a0), which
//     shortens the final pass's tail merge by 6 insns (the arms keep chain2's head).
// (2) With the folded form the chain's roles mirror: ours idx value in v1 / product v0 / base v1,
//     retail idx v0 / product v1 / base v0. (1) and (2) are the same qty tie.
// MECHANISM, measured this round (supersedes the older 'needs a cc1 without cross-jumping' notes):
// gcc 2.6.0's LAST jump pass (post global-alloc, .jump2; order rtl/jump/cse/loop/cse2/flow/sched/lreg/
// greg/sched2/jump2) merges the identical arm tails. It does it in 2.6.0, 2.7.2 AND 2.7.2-cdk alike,
// at -O1/-O2/-O3, and no flag turns it off (-fno-thread-jumps, -fno-cse-follow-jumps,
// -fno-delayed-branch, -fno-expensive-optimizations all measured: identical 149/596; these cc1s have
// no -fcross-jumping at all). A volatile-qualified arm store does not stop it either.
// Still dead (measured earlier rounds, unchanged): single store after the if (56-73%), per-arm 'u16
// *pSlot' local, 'do{}while(0)' barrier between the stores, s32* pPrim reader, 2.7.2, 2.7.2-cdk.
// PARKED 90.85% at retail's EXACT size (596 bytes / 149 insns), XenoBattle260 = gcc-2.6.0 -O2 -G8 (also 90.85 at -O3).
// NAMED RESIDUAL (4 spots, all one class): the index global's ADDRESS FORM inside the arms plus the
// destination register of the final 'addu'. Retail reads it as 'lui a2,%hi; addiu a2,%lo; lw v0,0(a2)'
// and reloads with 'lw v1,0(a2)' after the store (the address stays live across the 'sh'), so idx lands
// in v0, the product in v1 and the prim base coalesces with the PRIMS register (v0 in the arms, v1 in the
// join). Our bare 'g_BattlePrimStartIndex[0]' makes maspsx expand 'lui v1,%hi; lw v1' (v1 = both address
// and value), so idx lands in v1, the product in v0, and every final 'addu' takes the product as its
// destination. Same in the join ('addu v0,v0,v1; sh a1,94(v0)' against retail's 'addu v1,v1,v0; sh a1,94(v1)').
// MEASURED THIS ROUND, all dead (each byte-identical or worse): function-wide 's32 *pPrimIndex = g_BattlePrimStartIndex;'
// used at all seven sites (77.40%, 572 bytes / 143 insns - the pointer live across the calls makes the
// arms keep their own prims chain and the join collapses), the typed-array spelling
// '((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0]].clut = pal;' (BYTE-IDENTICAL
// to the byte-pointer form, 90.85 - the 0x28 stride is sizeof(POLY_FT4) but gcc canonicalises both to the
// same RTL), '*(&g_BattlePrimStartIndex[0])' in both arm stores (BYTE-IDENTICAL, so the earlier park note's
// 'la+lw form probe-confirmed' does NOT survive in this body), pal assigned through the store's value
// ('= (pal = g_SystemPalette1)', the permuter's best candidate - BYTE-IDENTICAL), -O3 (90.85).
// Permuter: 4 min / 2352 iterations, base=1240 best=770 and the 770 candidate ports to identical code.
// The remaining difference is cc1 prematerialising the absolute address of g_BattlePrimStartIndex instead
// of holding it, i.e. a pre-RA address-form tie, not a scheduling or statement-order one.
// Earlier rounds' dead list (still valid): single store after the if (56-73%), per-arm 'u16 *pSlot' local,
// 'do{}while(0)' barrier, s32* pPrim reader, gcc-2.7.2 (57.11), gcc-2.7.2-cdk (46.21), and every
// -fno-thread-jumps/-fno-cross-jumping spelling (rejected by this cc1).
// ROUND 630 re-measure: 90.85% again, retail's exact 596 bytes / 149 insns, first run, body unchanged.
// The residual is unchanged too. Round 605's 0x5E-store-in-both-arms shape is right: the merge produces
// retail's join verbatim, so the ONLY residual is the prim-index ADDRESS FORM in the two arms (retail
// 'lui a2,%hi / addiu a2,%lo / lw v0,0(a2)' ... 'lw v1,0(a2)'; ours 'lui v1 / lw v1' twice) plus the
// mirrored destination of the join's 'addu'. Three new spellings measured this round, all dead:
// (1) a volatile array-alias view of the same symbol ('extern volatile s32 X[] __asm__("g_BattlePrimStartIndex");'
//     used at the two arm stores - the a-an-asm-label-array-extern lever, found on this very global in
//     battle/misc2) is BYTE-IDENTICAL to the bare body, 90.85: cc1 folds a volatile array element read
//     back into the same bare symbolic mem here, so that lever does not apply to a plain value read;
// (2) a FUNCTION-SCOPE 's32 *pIdx; pIdx = g_BattlePrimStartIndex;' before the if gives 86.03% / 580 bytes /
//     145 insns - the 'la' hoists into the ENTRY block (before 'slti') and the arms lose their chains;
// (3) a BLOCK-SCOPED per-arm 's32 *pIdx = g_BattlePrimStartIndex;' gives 87.64% / 580 bytes / 145 insns -
//     the address is materialised per arm as wanted, but the two arms' pointer objects differ, so the
//     post-RA .jump2 tail merge no longer fires and the join is duplicated (4 insns short).
// So retail needs a materialised address PER ARM that is still ONE pseudo across both arms, which this
// cc1 cannot express: a shared pointer cse-hoists it out of the arms, and per-arm objects break the merge.
// ROUND 640 re-measure: 90.85% again, retail's exact 596 bytes / 149 insns, first run, body unchanged from round 630 - the wall stands. Round 605's 0x5E-store-in-both-arms shape is right and the merge reproduces retail's join verbatim; the only residual is the prim-index ADDRESS FORM in the two arms plus the mirrored 'addu' destination in the join.
// NEW MEASURED THIS ROUND (three facts, all narrowing further):
// (1) '*(&g_BattlePrimStartIndex[0])' in all FOUR arm stores (the la form round 605 probe-confirmed and round 630 called byte-identical) is NOT byte-identical: 87.81% / 620 bytes / 155 insns. A cc1_probe of this arm shape shows the form is real ('la $5,sym; lw $3,0($5)' plus a reload 'lw $3,0($5)'), but in the real body each arm then allocates the idx-address and the gw base MIRRORED (fast arm $5=idx-addr/$4=gw, else arm $4/$5), so the post-RA .jump2 tail merge truncates at 'sll $2,$2,3' instead of covering the whole second chain and 6 insns (3 per arm) are duplicated. Round 630's BYTE-IDENTICAL claim is wrong; round 605's number is the true one.
// (2) The 3-store shape (0xE in each arm, the 0x5E store once AFTER the if) with the la form: 76.11% / 540 bytes / 135 insns - the same 56-76% family as the earlier single-store measurements. The 4-store shape is required.
// (3) gcc-2.6.0 -G0 ('try_flags.sh battle/main/misc16_r2 --all --gp -G0'): func_8009093C stays at 90.85 and every matched function stays 100.00 EXCEPT BattleDrawSlotNumberDigits (99.72), so -G0 is not this function's flag and the unit cannot be -G0.
// MECHANISM, now measured inside this function: cc1 DOES materialise the address into a register when the address constant has enough uses - the tail of THIS function emits 'la $17,g_BattlePrimStartIndex' before its four BattleSetPolyFT4Rect calls - while the arms' two uses per arm fall under that threshold and get the maspsx macro form ('lui v1 / lw v1'). Retail's arms use the SAME three registers (a2=idx address, a0=gw, a1=pal) in both arms, which is why its merge reaches through the whole second chain. So the named residual is unchanged: retail needs a per-arm materialised address that is still ONE pseudo across both arms - a shared pointer cse-hoists it (86.03), per-arm pointers break the merge (87.64/87.81).
// ROUND 662: re-measured 90.85% / 596 bytes / 149 insns (retail's exact size) on the parked body, then
// tried the REALISTIC typed spelling - the prim pool as POLY_FT4 subscripts, '((POLY_FT4 *)pPacketPrims)[prim].clut'
// for both arm stores and '&((POLY_FT4 *)pPacketPrims)[prim + 2/4/6]' for the four call bases (0x50/0xA0/0xF0
// are 2/4/6 x sizeof(POLY_FT4), and 0xE is POLY_FT4.clut, 0x5E is prim + 2): BYTE-IDENTICAL to the byte-pointer
// form, 90.85 / 596 / 149, so the typed spelling is kept below and the converted body can be pasted back verbatim.
// That extends round 605's typed-store result to the call bases, which that round left in the '(u8 *)cast + n * 0x28'
// form, and it confirms the residual is untouched by expression shape.
// The diff is 58 lines, all of them the one class: retail's arms materialise &g_BattlePrimStartIndex in a2
// ('lui a2,%hi / addiu a2,%lo / lw v0,0(a2)' ... 'lw v1,0(a2)') so the arm's {prim, product} pair lands in
// v0/v1 and the join's addu reads 'addu v1,v1,v0'; this body emits the maspsx macro pair 'lui v1 / lw v1'
// per index read, so the pair mirrors and the join reads 'addu v0,v0,v1' (offset-first). Same instruction
// count, same frame, same saved set: a pre-RA address-form tie, and every spelling that materialises the
// address (per-arm pointer 87.64, '*(&g[0])' 87.81, shared pointer 86.03) loses the post-RA arm merge.
// ROUND 682 re-measure: 90.85% / 596 bytes / 149 insns = retail's exact size, first run, body unchanged.
// NEW this round, the MATERIALISATION MECHANISM, measured three ways (the earlier notes call it a pre-RA
// address-form tie; these say what it is):
// (1) reading the index as `*(volatile s32 *)g_BattlePrimStartIndex` (a volatile cast of the array decay)
//     in ALL FOUR arm stores IS retail's address form - cc1 emits `la $4` then `lw $3,0($4)` TWICE per arm,
//     exactly retail's `lui a2,%hi / addiu a2,%lo / lw v0,0(a2)` ... `lw v1,0(a2)` - but the two arms then
//     allocate $4/$5 MIRRORED, so post-RA .jump2 can no longer merge their 0x5E chains and each arm keeps
//     its own: 87.81% / 620 / 155, BYTE-IDENTICAL to the per-arm pointer spelling, so the whole 87.64/87.81
//     family in the notes above is this one cause.
// (2) the same volatile cast on the FIRST (0xE) read only, plain subscript on the second: the address
//     materialises in $2 in BOTH arms (identical registers, merge fires) but the second read folds back to
//     the bare `lw $3,g_BattlePrimStartIndex` macro, one instruction per arm over retail:
//     90.76% / 604 / 151 - the closest body this park has had, and it is 4 bytes over.
// (3) moving `index -= 0x68;` to AFTER the two arm stores (they never read index) does NOT unmirror the
//     arms: 87.41% / 620 / 155. The mirror is caused by the volatile reference itself, not arm A's work.
// Also re-measured dead this round: a `do { } while (0);` barrier BETWEEN the two arm stores (byte-identical
// 90.85 / 596 / 149), and a second `extern volatile s32 g_BattlePrimStartIndexVol[] __asm__("g_BattlePrimStartIndex")`
// read as [0] in all four arm stores (byte-identical 90.85, confirming round 630).
// The wall, stated exactly: retail has the address in a register AND identical registers in both arms; the
// only reachable materialisation in this cc1 is a volatile reference, and that reference is what unbalances
// the two arms. Do not re-run the pointer family, volatile, or statement order.
// ROUND 717 re-measure: 90.85% again, 596 bytes / 149 insns = retail's EXACT size, body unchanged, unit gcc-2.6.0 -O2 -G8.
// NEW MEASURED THIS ROUND (one spelling, and it corrects round 630's mechanism): a FUNCTION-SCOPE 's32 *pIndex' assigned in BOTH arms (one pseudo, two defs, address taken by pointer decay so cc1 cannot fold it away) measures 87.64% / 580 bytes / 145 insns - BYTE-IDENTICAL to round 630's per-arm BLOCK-scope pointers, and the emitted arms still read 'lui v1,%hi / lw v1' with NO la, so cc1 folds pIndex[0] back to the bare symbolic mem either way. So round 630's reading ('the two arms' pointer objects differ, so the post-RA .jump2 tail merge no longer fires') is wrong about the cause: the arms never get the la at all, and the 4-instruction (16-byte) loss is the arms each keeping their own prims chain because the pointer def moved the chain boundary, not a merge failure from pointer identity.
// Wall restated with both halves measured: retail's arms have BOTH the la ('lui a2 / addiu a2 / lw v0,0(a2)' then a reload 'lw v1,0(a2)') AND a firing tail merge (its two arms are instruction-identical, a2/a0/a1 in both), and every reachable la form in this cc1 (taking the address by & in four arm stores 87.81 / 620 / 155, or a volatile cast 87.81) mirrors the address/GraphicsWork a-registers between the arms, which truncates the merge. The bare form (90.85) has the merge but the maspsx macro pair instead of the la. Round 640's use-count mechanism stands: our tail materialises 'la s1' at 5 uses, the arms' 2 uses per block stay macro.
// ROUND 771 re-measure: 90.85% / 596 bytes / 149 insns = retail's EXACT size, first run under the unit's gcc-2.6.0, body unchanged (the typed POLY_FT4 spelling). Residual unchanged and still one cause: retail's arms materialise &g_BattlePrimStartIndex in a2 ('lui a2,%hi / addiu a2,%lo / lw v0,0(a2)' + the reload 'lw v1,0(a2)') where this body emits the maspsx macro pair 'lui v1 / lw v1' per read (same 4 insns per arm, so the size is exact); the arm register mirror (v0/v1 in the sll/addu/sh chain) and the arm's palette-before-GraphicsWork load order follow from it. Do not re-run the pointer family, the volatile cast, statement order or -G0 (all measured below, best 90.85).
// NEW DEAD SPELLING THIS ROUND, the third volatile form: making the SHARED declaration
// 'extern volatile s32 g_BattlePrimStartIndex[];' (levers.md an-incomplete-array-symbol-is-what-materialises-a-scalar-symbols-address / round 500, where volatile is the load-bearing half) is 90.45% / 596 bytes / 149 insns - it does NOT materialise the arm addresses (the arms still emit 'lui v1 / lw v1' twice) and it costs the tail its 'lbu v0,0(s1)' (retail's, from the u8* cast) in favour of 'lw'. So volatile is dead in all three reachable forms here (cast of the decay 87.81 or 90.76 first-read-only, __asm__ array alias byte-identical to 90.85 round 630, shared declaration 90.45), and the note above which calls the cast 'retail's address form' stands: the materialisation is reachable, but only the cast form reaches it and it mirrors the two arms.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc16_r2", func_8009093C);
#else
void func_8009093C(s32 arg0) {
    s32 index;
    s32 vofs;
    u16 pal;

    index = arg0;
    vofs = 0;
    if (index >= 0x68) {
        index -= 0x68;
        vofs = 0x10;
        pal = g_SystemPalette2;
        ((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0]].clut = pal;
        ((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0] + 2].clut = pal;
    } else {
        pal = g_SystemPalette1;
        ((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0]].clut = pal;
        ((POLY_FT4 *)g_BattleGraphicsWork->pPacketPrims)[g_BattlePrimStartIndex[0] + 2].clut = pal;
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
    g_BattleDisplayState->cursorPrimStart = ((u8 *)g_BattlePrimStartIndex)[0];
    *(volatile u8 *)&g_BattleDisplayState->cursorPending = 1;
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
