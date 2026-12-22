#include "common.h"
#include "field/actor.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "system/archive.h"

/*
 * This unit's retail object materialises absolute symbol addresses into allocated
 * registers (lui $v0 / $v1 / $s0 ...) for every access, and it was assembled with
 * li left unexpanded (the XenoBattleTail preset's --dont-expand-li). At -G8 our
 * assembler expands a one-shot absolute store's address through $at; at -G0 gcc
 * splits it itself, which is what retail does: BattleClearFlagD2FDC, BattleSetSpriteTemplate and
 * BattleFreeActorArchiveAndSoundSeds are 100.00% under gcc 2.7.2-cdk -G0 and 45/45/81.63% at -G8.
 */

// The battle's display region; the second of the two frame buffers starts one height down.
#define BATTLE_DISP_WIDTH 320
#define BATTLE_DISP_HEIGHT 224

// The per-battle actor table is 11 slots; the first three are not part of the
// group BattleInitFrameRenderState counts.
#define BATTLE_ACTOR_SLOT_COUNT 11
#define BATTLE_FIRST_ACTOR_SLOT 3

// Offset of the render/pad state inside the work block g_BattleStateWork starts.
#define BATTLE_RENDER_STATE_OFFSET 0x8000

// The fade this function starts is 40 frames long, and it then waits that many.
#define BATTLE_FADE_FRAME_COUNT 40

// Ordering-table tags per frame buffer: the 0x1000-lentry tag list at frame + 0x70.
#define BATTLE_OT_TAG_COUNT 0x1000

extern int ArchiveDataSync(void);
extern u8 D_800D2FDC;
extern u16 g_BattleStageFileIndex; // stage file index the next stage load uses; BattleLoadStageActor clears it
extern u8 g_BattleStageLoadQueued;  // set once the stage's archive reads are queued; BattleRequestStageLoad clears it
extern SpriteData *D_800C3E1C;
extern s32 g_NumFlaggedTimerWorkListEntries;
extern DISPENV D_800C4A7C;
extern void *g_BattleActorArchiveBuffer;
extern void func_800BE790(void);
extern void SpritePlayAnimation(void *, s32);
extern void SpriteSetCallback(void *, void *);
extern void ArchiveStopTransfer(s32);

/* The work-list entry a task block starts with: how WorkListEntry of
   include/system/animation.h lays out, repeated here, that header holding tentative
   definitions of main-exe globals an overlay unit cannot include. */
typedef struct {
    /* 0x00 */ void *pData; // the block the entry is added for (WorkListsAddTasks passes it)
    /* 0x04 */ void *unk4;
    /* 0x08 */ void *onTriggerCallback;
    /* 0x0C */ void *onFreeCallback;
    /* 0x10 */ u32 taskId; // taken from work_list.c's counter on every add
    /* 0x14 */ u32 unk14;
    /* 0x18 */ void *pNext;
} BattleTimerEntry; // Size: 0x1C

/* The work buffer carved out at battle init: the timer and work list entries the
   task lists hang the block on (misc28's BattleCreateWorkTask removes both again),
   then the frame counter and effect records of misc28's BattleEffectTable. */
typedef struct {
    /* 0x00000 */ BattleTimerEntry timerEntry; // the entry TimerWorkListRemoveTask takes
    /* 0x0001C */ BattleTimerEntry workEntry;  // the entry WorkListRemoveTask takes
    /* 0x00038 */ s32 frameCount;              // zeroed by func_800B7424, raised once per update pass
    /* 0x0003C */ u8 effectRecords[0x10F40];   // misc28's BattleEffect records, 0x7C bytes each
} BattleWorkBuffer; // Size: 0x10F7C

void BattleAllocWorkBuffer(void) {
    BattleWorkBuffer *pWork = HeapAlloc(sizeof(BattleWorkBuffer), 1);

    pWork->timerEntry.unk4 = pWork;
    pWork->workEntry.unk4 = pWork;
    func_800B7424(pWork);
}
// One spawned effect sprite of the block func_800B7424 fills: the two textures it
// draws (POLY_FT3s of the same tile), the 16.16 position the matrix pass measures,
// and the matrix-transformed offset ApplyMatrixLV leaves at 0x68.
typedef struct {
    /* 0x00 */ s16 x;
    /* 0x02 */ s16 y;
    /* 0x04 */ s16 z;
    /* 0x06 */ s16 unk6;
    /* 0x08 */ s16 unk8; // the random tint offsets added to the flat colour
    /* 0x0A */ s16 unkA;
    /* 0x0C */ s16 unkC;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ s32 unk10; // 16.16 position Square0 measures and ratan2 aims from
    /* 0x14 */ s32 unk14;
    /* 0x18 */ s32 unk18;
    /* 0x1C */ s32 unk1C;
    /* 0x20 */ s32 unk20;
    /* 0x24 */ POLY_FT3 polys[2];
    /* 0x64 */ s32 unk64;
    /* 0x68 */ s32 unk68[4];
    /* 0x78 */ s32 unk78;
} BattleEffectSprite; // Size: 0x7C

extern s32 g_BattleEffectSparkOffset[3]; // the offset ApplyMatrixLV rotates, its z jittered per sprite

// PARKED at 97.22% / 1100 bytes / 275 insns - retail's exact size and count, 38
// differing lines. Source-visible levers already measured, keep them in any retry:
//  a) rowNext (= rowCoord + 0x10) is ASSIGNED JUST BEFORE THE POLY LOOP, not at the
//     row head: assigned late it stays in a register and radius is spilled to the
//     0x48 slot, which is retail's arrangement (at the row head gcc strength-reduces
//     it into its own memory induction variable and radius stays in $fp).
//  b) both row-head pass arms write unk10, unk14, unk18 in that order (not
//     unk10/unk18/unk14): the 0x5C(sp) z-snapshot load then stops sitting next to
//     its own store, which removes a load-delay nop.
//  c) pSprite's address is 'pWork + blockOffset + (rowBytes + col * 0x7C)' on a u8
//     base: pWork+blockOffset must be the LEFT operand. Fully parenthesised measures
//     84.55 / 271 insns, plain left-assoc 80.08.
//  d) the angle jitters are folded into the variables and then copied to the SVECTOR
//     (angle += rand() % 1024 ... angles.vz = angle), angles.vy is written BEFORE
//     angles.vz, and angles.vx = 0 sits BETWEEN 'scale += rand() % 64' and
//     'angles.vz = angle': the vy store then lands before the RotMatrixZYX jal and
//     the vz store in its delay slot. One-expression spellings store vz early.
//  e) the angle jitter rand() comes BEFORE the dist group, and 'i = 0;' is its own
//     statement before 'colMask = colCoord & 0x3F;' (loop then 'for (; i != 2; i++)').
//  f) the pass == 0 poly arm writes u0, v0, u1, v1, u2, v2 (rounded this round):
//     retail emits sb u0, [lbu], sb u1, sb v0, [lbu], sb u2, sb v2, v1 in the j delay
//     slot. The pass != 0 arm keeps v0 SECOND (u0, v0, u1, v1, u2, v2). 95.72 -> 97.22.
//  g) 'dist = (dist << 11) / radius;' overwrites dist ITSELF (retail's mflo lands in
//     dist's own register), and 'texX = colCoord;' just before the poly loop is
//     retail's 0x60 tex-page copy (it is what makes the frame 0xA0).
// RESIDUAL, NAMED: retail's two sums 'addu s3,s0,v0' (angle + jitter) and
// 'addu s1,a0,v0' (scale + jitter) put the result in a register DIFFERENT from the
// input, while every body here ties 'x += y' in place. angle therefore holds $s0 in
// retail and the merged pseudo takes $s3 here, so dist lands in $s0 instead of $s1 and
// the whole SquareRoot0 / unk64 / %1024 block rotates (~22 lines, including one nop
// where retail fills the bgez slot with 'move s1,v0'). The other 2 lines are the
// pSprite 'addu' operand order (see c).
// Round 713 re-measured the park (97.22 / 1100 / 275, 38 lines) and added four dead
// variants: 'angles.vy = dist - 0x20 + (rand() % 64);' with 'angles.vz = angle + jitter;'
// is 92.79 / 1104 / 276; the vy rewrite ALONE 93.24 / 1104 / 276 (so the vy sum must stay
// an accumulator); dropping the pSprite parens to plain left-assoc 88.17 / 1076 / 269 (the
// note's (c) is right, keep them); and 'angles.vz = angle + 0x600 + jitter;' with
// 'angle = ratan2(...)' un-offset gives retail's two-instruction copy+add for the +0x600
// but 96.69 / 1104 / 276 - it buys that block and loses the register rotation (pSprite
// moves s2->s3). The +0x600 fold is the whole rotation: with it fused into the copy gcc
// ties the jitter sum in place, without it the sum gets a fresh register but the add
// escapes the delay slots.
// Measured dead THIS round: hoisting the jitter into 'jitter = rand() % 1024;' and
// applying 'angle += jitter;' after the div is BYTE-IDENTICAL - gcc folds the +0x600
// into the sum register across the div; and 'angles.vz = angle + jitter;' in place of
// the accumulator is 93.76 / 100 lines (the longer live range pushes the poly-loop
// byte offset off $s3).
// Measured dead earlier (do not redo): a separate 's32 drawAngle' local is coalesced
// (byte-identical); an empty do{}while(0) barrier does nothing; 'volatile s32 radius'
// 73.97 / 1080 / 270 with frame 0x98; swapping the dist/angle declaration order is
// byte-identical; rowNext at the row head 72.39; rowNext inline at both stores 71.49;
// three declaration permutations of the sixteen s32 locals 71.49; the permuter twice
// (best candidate was 276 insns / 1104 bytes, a size loss, and it asserts on
// R_MIPS_PC16 in this jtbl-owning unit - do not run it here); preset screened (gcc
// 2.6.0 gives 63.64 and breaks 20 of the unit's 22 matched functions, -O3 71.66 and
// breaks 7, so the cdk -G0 preset is right). Two bodies that sat here before round 454
// were WRONG CODE (two rand() calls where retail makes one, the pass constants
// swapped, the two row z snapshots swapped) and their percentages are not comparable.
// ROUND 737 closed 12 of those 38 lines (97.22 -> 97.36%, still 1100 / 275) with TWO
// edits, both predictably allocator-side, and they are the base to build on:
//  h) the vz sum must be a FRESH PSEUDO, not an accumulator: retail's 'addu s3,s0,v0'
//     writes a register other than angle's ($s0), so keep a variable for the sum -
//     'vzAngle = angle + jitter;' before the scale block and 'angles.vz = vzAngle;'
//     after it (the store then schedules into the RotMatrixZYX delay slot as retail's
//     does). 'angles.vz = angle + jitter;' in place of the accumulator measures
//     95.68 / 44 lines because the store lands right after the sum, and a bare
//     'angle += jitter;' ties in place (addu s3,s3,v0).
//  i) 'angle += 0x600;' as its own statement BEFORE 'jitter = rand() % 1024;' raises
//     angle's ref count across a floor_log2 step, which is what hands angle $s0 (retail)
//     instead of dist: with h) alone dist=$s0 / angle=$s1. Together h)+i) give retail's
//     exact map dist=$s1, angle=$s0, vzsum=$s3, pSprite=$s2, rowNext=$s4,
//     colMaskNext=$s5, i=$s6, colCoord=$s7 - the same lever as round 637/662's
//     'two statements on the same variable' and 664's fresh-pseudo rule.
// RESIDUAL NOW (26 lines, three constructs, all named):
//  1) the vy sum is still tied: retail 'addiu a0,s1,-32' + 'addu s1,a0,v0' (intermediate
//     in a caller-saved temp, result reusing dist's dead $s1), ours 'addiu s1,s1,-32' +
//     'addu s1,s1,v0'. Every fresh-pseudo spelling of it costs instructions:
//     'scale = dist - 0x20 + (rand() % 64);' 93.04 / 1108 / 277; 'scale = dist-0x20;' +
//     'vyScale = scale + rand()%64;' + 'angles.vy = vyScale;' 95.13 / 1100 / 34 lines.
//     The two-statement accumulator must stay.
//  2) ONE extra nop in the dist block. Retail loads radius into $v1 and puts
//     'move s1,v0' (the SquareRoot0 result) in the 'bgez v1' delay slot; every body here
//     copies into $s1 FIRST, loads radius into $v0, and leaves a nop in that slot (+1).
//     This is why the parked body is exactly 275 only with the +0x600 FUSED
//     ('addiu s0,v0,1536'): that fusion is one instruction short of retail's
//     'move s0,v0' + 'addiu s0,s0,1536' and pays for the nop. So closing 2) and
//     un-fusing the +0x600 are ONE job: splitting it ('angle = ratan2(...);' then
//     'jitter = rand() % 1024;' then 'angle += 0x600;') gives retail's two-instruction
//     copy+add and 98.29% / 33 lines but 276 insns - the structure is right and it is
//     one instruction long. Fix 2) on that body and it is 275 with ~10 lines left.
//  3) the pSprite 'addu' operand order (note c): typing the column index instead -
//     '(BattleEffectSprite *)((u8 *)pWork + blockOffset + rowBytes) + col' gives retail's
//     'addu v1,v1,t0' grouping but 88.32 / 1076 / 269, because gcc then strength-reduces
//     the col loop away (six instructions and the 0x9B0 row step differ). Do not.
// Measured dead this round besides those: a 'do { } while (0);' barrier between the
// SquareRoot0 call and the first unk64 store 97.42 / 1104 / 111 lines.
// ROUND 746 re-measured the UN-FUSED base and it is the better park: 98.29% / 1104
// bytes / 276 insns / 33 differing lines (the body below), against 97.36 / 1100 / 275 for the
// fused one this note used to carry. Un-fusing the +0x600 as 'angle = ratan2(...); jitter =
// rand() % 1024; angle += 0x600;' gives retail's TWO-instruction copy+add ('move s0,v0' then
// 'addiu s0,s0,1536'), so note item 2's job is half done by it; what is left of that block is
// position only, and it is sched2's: our addiu lands after 'mflo s1' and 'move a0,v1' takes
// the bgez delay slot, retail has 'move a0,v1' before the bgez and the addiu in its slot.
// SO THE WHOLE RESIDUAL IS ONE INSTRUCTION OF SIZE: the dist block, where ours costs six
// (copy s1<-v0 / lw radius / nop / bgez / nop / addiu) and retail five (lw radius / nop /
// bgez / copy in the slot / addiu). The copy must sit at the HEAD OF A SUCCESSOR block for
// reorg to steal it into the slot, i.e. sched1 has to sink the call-result copy past the
// radius load, and it emits it at the assignment instead - the same coin-flip as item 1's vy
// tie, and the reason both bodies are unlinkable (275 with the fused addiu, 276 without).
// Measured dead this round: 'pSprite->unk64 = (radius / 32 - (dist = SquareRoot0(...))) /
// 0x800;' (the c-embedded-assignment probe, 96.58 / 1108 / 277) and '(radius >> 5)' in place
// of '(radius / 32)' (96.78 / 1088 / 272 / 123 lines - the shift changes the div expansion's
// promotion). Not re-run: the permuter (it asserts on R_MIPS_PC16 in this jtbl-owning unit),
// pSprite's parens, the vy fresh-pseudo spellings, presets.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc29", func_800B7424);
#else
BattleWorkBuffer *func_800B7424(BattleWorkBuffer *pWork) {
    VECTOR vec;
    SVECTOR angles;
    MATRIX matrix;
    BattleEffectSprite *pSprite;
    POLY_FT3 *pPoly;
    s32 radius;
    s32 row;
    s32 pass;
    s32 rowCoord;
    s32 rowNext;
    s32 zRow0;
    s32 zRow1;
    s32 texX;
    s32 colCoord;
    s32 rowBytes;
    s32 zAcc1;
    s32 zAcc0;
    s32 blockOffset;
    s32 dist;
    s32 angle;
    s32 jitter;
    s32 vzAngle;
    s32 scale;
    s32 col;
    s32 i;
    s32 colMask;
    s32 colMaskNext;

    pWork->frameCount = 0;
    radius = SquareRoot0(0x9500) << 10;
    pass = 0;
    blockOffset = 0x3C;
    while (pass != 2) {
        row = 0;
        rowBytes = 0;
        zAcc1 = -0xCA0;
        zAcc0 = -0xD60;
        while (row != 0xE) {
            rowCoord = row << 4;
            col = 0;
            colCoord = col;
            zRow0 = zAcc0;
            zRow1 = zAcc1;
            while (col != 0x14) {
                pSprite = (BattleEffectSprite *)((u8 *)pWork + blockOffset + (rowBytes + col * 0x7C));
                pSprite->x = 0;
                pSprite->y = 0;
                pSprite->z = 0;
                if (pass == 0) {
                    pSprite->unk10 = (colCoord - 0x9B) << 5;
                    pSprite->unk14 = zRow0;
                    pSprite->unk18 = 0x4000;
                } else {
                    pSprite->unk10 = (colCoord - 0x95) << 5;
                    pSprite->unk14 = zRow1;
                    pSprite->unk18 = 0x4000;
                }
                g_BattleEffectSparkOffset[2] = -0x1F40000;
                g_BattleEffectSparkOffset[2] += -(rand() % 1000) << 16;
                Square0((VECTOR *)&pSprite->unk10, &vec);
                dist = SquareRoot0(vec.vx + vec.vy);
                pSprite->unk64 = (radius / 32 - dist) / 0x800;
                pSprite->unk64 = dist / 0x400;
                angle = ratan2(pSprite->unk14, pSprite->unk10);
                jitter = rand() % 1024;
                angle += 0x600;
                dist = (dist << 11) / radius;
                vzAngle = angle + jitter;
                scale = dist - 0x20;
                scale += rand() % 64;
                angles.vx = 0;
                angles.vy = scale;
                angles.vz = vzAngle;
                RotMatrixZYX(&angles, &matrix);
                ApplyMatrixLV(&matrix, (VECTOR *)g_BattleEffectSparkOffset, (VECTOR *)pSprite->unk68);
                pSprite->unk78 = 0x70800 - ((rand() % 1600) << 8);
                pSprite->unk8 = (rand() & 0xFF) - 0x7F;
                pSprite->unkA = (rand() & 0xFF) - 0x7F;
                pSprite->unkC = (rand() & 0x1FF) - 0xFF;
                i = 0;
                colMask = colCoord & 0x3F;
                colMaskNext = colMask + 0x10;
                rowNext = rowCoord + 0x10;
                texX = colCoord;
                for (; i != 2; i++) {
                    pPoly = &pSprite->polys[i];
                    SetPolyFT3(pPoly);
                    SetShadeTex(pPoly, 0);
                    pPoly->r0 = 0xFF;
                    pPoly->g0 = 0xFF;
                    pPoly->b0 = 0xFF;
                    pPoly->code = pPoly->code & 0xFD;
                    pPoly->tpage = GetTPage(2, 1, texX + 0x2C0, 0x100);
                    if (pass == 0) {
                        pPoly->u0 = colMask;
                        pPoly->v0 = rowCoord;
                        pPoly->u1 = colMaskNext;
                        pPoly->v1 = rowCoord;
                        pPoly->u2 = colMask;
                        pPoly->v2 = rowNext;
                    } else {
                        pPoly->u0 = colMaskNext;
                        pPoly->v0 = rowCoord;
                        pPoly->u1 = colMaskNext;
                        pPoly->v1 = rowNext;
                        pPoly->u2 = colMask;
                        pPoly->v2 = rowNext;
                    }
                }
                colCoord += 0x10;
                col++;
            }
            rowBytes += 0x9B0;
            zAcc1 += 0x200;
            zAcc0 += 0x200;
            row++;
        }
        blockOffset += 0x87A0;
        pass++;
    }
    return pWork;
}
#endif













// The double-buffered frame block: the two buffers at g_BattleStateWork + 0xB70 and the
// state at + 0x8000 that flips between them.
typedef struct {
    /* 0x00 */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long ot[BATTLE_OT_TAG_COUNT];
} BattleFrameBuffer; // Size: 0x4070
typedef struct {
    /* 0x000 */ u8 unk0[0xB70];
    /* 0xB70 */ BattleFrameBuffer buffers[2];
} BattleFrameBuffers;
typedef struct {
    /* 0x000 */ u8 unk0[0xC50];
    /* 0xC50 */ BattleFrameBuffer *pBuffer;
    /* 0xC54 */ u_long *pOt;
    /* 0xC58 */ u8 unkC58[0x2C];
    /* 0xC84 */ s32 bufferIndex;
} BattleFrameState;

/* One 0x1C-byte slot of the battle actor table at g_BattleStateWork. */
typedef struct {
    /* 0x00 */ u8 unk0[0x6];
    /* 0x06 */ u8 unk6;
    /* 0x07 */ u8 flags; // only masked and tested: bit 7 by BattleActorSlotHasFlag80, 0 means idle
    /* 0x08 */ u8 inUse; // set to 1 when the slot is claimed; every reader tests it against 0
    /* 0x09 */ u8 unk9[0x5];
    /* 0x0E */ u16 x;
    /* 0x10 */ u16 z;
    /* 0x12 */ u8 unk12[0xA];
} BattleActorSlot; // Size: 0x1C

extern BattleActorSlot g_BattleStateWork[];

// best 99.45%, 952 bytes, same size as retail. The scratchpad stack switch comes out as
// retail's words through SetTempStack. Open: in the first buffer flip retail keeps
// g_BattleStateWork in s0 and the +0x8000 state in s1 (this body swaps them) and copies
// &buffers[0] into s4 before the compare.
// Also blocking: the switch's jump table is jtbl_800709FC, carved out as plain rodata in
// config/battle.yaml because with func_800B8098's table at +0x14 cc1's .align 3 cannot
// place both from C (see the note there).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc29", func_800B7870);
#else
#include "system/temp_stack.h"
extern u_long *g_BattleSavedGfxOT;
void func_800B7870(void) {
    RECT rect;
    u8 *pStateBase;
    BattleFrameState *pState;
    BattleFrameState *pFrame;
    BattleFrameState *pFade;
    u8 *pFrameBase;
    BattleFrameBuffer *pBuffer;
    BattleFrameBuffer *pFirst;
    BattleFrameBuffers *pBuffers;
    BattleWorkBuffer *pWork;
    u16 *pImage;
    u16 *pPixel;
    s32 frames;
    s32 step;
    s32 file;
    s32 i;

    frames = 0x56;
    WorkListsReset();
    step = 1;
    file = 0;
    pImage = HeapAlloc(0x30000, step);
    pPixel = pImage;
    rect.x = 0;
    rect.y = 0;
    rect.w = 0x140;
    rect.h = 0xE0;
    StoreImage(&rect, (u_long *)pImage);
    DrawSync(file);
    for (i = file; i != 0x14000; i++) {
        *pPixel++ |= 0x8000;
    }
    rect.x = 0x2C0;
    rect.y = 0x100;
    rect.w = 0x140;
    rect.h = 0xE0;
    LoadImage(&rect, (u_long *)pImage);
    DrawSync(0);
    HeapFree(pImage);

    pStateBase = (u8 *)g_BattleStateWork;
    pFirst = (BattleFrameBuffer *)(pStateBase + 0xB70);
    pState = (BattleFrameState *)(pStateBase + 0x8000);
    pBuffer = pFirst;
    if (pState->pBuffer == pFirst) {
        pBuffer = (BattleFrameBuffer *)(pStateBase + 0x4BE0);
    }
    pState->pBuffer = pBuffer;
    pState->pOt = pBuffer->ot;
    ClearOTagR(pBuffer->ot, BATTLE_OT_TAG_COUNT);
    pState->bufferIndex = 0;
    pState->pBuffer = pFirst;
    pBuffers = (BattleFrameBuffers *)pStateBase;
    pBuffers->buffers[0].drawEnv.isbg = 1;
    pBuffers->buffers[1].drawEnv.isbg = 1;
    pBuffers->buffers[0].drawEnv.r0 = 0xFF;
    pBuffers->buffers[1].drawEnv.r0 = 0xFF;
    pBuffers->buffers[0].drawEnv.g0 = 0xFF;
    pBuffers->buffers[1].drawEnv.g0 = 0xFF;
    pBuffers->buffers[0].drawEnv.b0 = 0xFF;
    pBuffers->buffers[1].drawEnv.b0 = 0xFF;
    pWork = ((BattleWorkBuffer *(*)(void))BattleAllocWorkBuffer)();

    while (frames != 0 || step != 5) {
        if (frames > 0) {
            frames--;
        }
        pFrameBase = (u8 *)g_BattleStateWork;
        pFrame = (BattleFrameState *)(pFrameBase + 0x8000);
        pBuffer = (BattleFrameBuffer *)(pFrameBase + 0xB70);
        if (pFrame->pBuffer == pBuffer) {
            pBuffer = (BattleFrameBuffer *)(pFrameBase + 0x4BE0);
        }
        pFrame->pBuffer = pBuffer;
        pFrame->pOt = pBuffer->ot;
        ClearOTagR(pBuffer->ot, BATTLE_OT_TAG_COUNT);
        pFrame->bufferIndex = 1 - pFrame->bufferIndex;
        g_BattleSavedGfxOT = pFrame->pOt;
        if (ArchiveDataSync() == 0) {
            switch (step) {
            case 2:
                step++;
                ArchiveLoadStreamedFilePair();
                break;
            case 1:
            case 3:
            case 4:
                func_801E5840(file);
                file++;
                step++;
                break;
            case 0:
                break;
            }
        }
        GameCheckAndHandleSoftReset();
        SetTempStack(SCRATCH_STACK_TOP);
        BattleUpdateEffectTable(pWork);
        BattleDrawEffectTable(pWork);
        ResetTempStack();
        DrawSync(0);
        Vsync(2);
        pBuffers = (BattleFrameBuffers *)g_BattleStateWork;
        pFade = (BattleFrameState *)((u8 *)pBuffers + 0x8000);
        pBuffers->buffers[pFade->bufferIndex].drawEnv.r0 =
            SpriteColorAddClamp(pBuffers->buffers[pFade->bufferIndex].drawEnv.r0, -0xC);
        pBuffers->buffers[pFade->bufferIndex].drawEnv.g0 =
            SpriteColorAddClamp(pBuffers->buffers[pFade->bufferIndex].drawEnv.g0, -0xC);
        pBuffers->buffers[pFade->bufferIndex].drawEnv.b0 =
            SpriteColorAddClamp(pBuffers->buffers[pFade->bufferIndex].drawEnv.b0, -0xC);
        PutDispEnv(&pFade->pBuffer->dispEnv);
        PutDrawEnv(&pFade->pBuffer->drawEnv);
        DrawOTag(&pFade->pBuffer->ot[BATTLE_OT_TAG_COUNT - 1]);
    }
    BattleDrawSyncAndFree(pWork);
    SetDispMask(0);
    ArchiveCdDataSync(0);
    func_801E5840(3);
}
#endif
void BattleClearFlagD2FDC(void) {
    D_800D2FDC = 0;
}
void BattleLoadStageActorArchive(s32 stage);
s32 BattleStartStageActorAnimation(void);

// The three actor spawn positions the stage loader blits into the framebuffer; the
// same table the slot allocator hands out.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
} BattleActorSlotPos; // Size: 0x4

/* The actor stage archive as this unit reads it: the word at +4 is an offset from the
   buffer start to the file's chunk header, whose first u16 carries the stage variant
   in bits 12-13. */
typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ u32 chunkOffset;
} BattleActorArchiveFile;

extern BattleActorSlotPos g_BattleActorSlotSpawnPos[3];
extern u16 g_BattleActorSlotUsedMask;
extern u8 g_BattleActorSlotMode;
extern u8 g_BattleActorArchiveLoading;
extern BattleActorArchiveFile *g_BattleStageActorArchive;
extern int *g_BattleStageStreamFile;
extern void BattleClearFinishedSlotSprites(s32 arg0);
extern int ArchiveReadFileToBuffer(s32 fileIndex, void *pBuffer, u32 arg2, u32 arg3);
extern int ArchiveDecodeAlignedSize(s32 fileIndex);
extern void BattleUnloadActorArchive(void);
extern int *ArchiveAllocStreamFile(int numEntries, int allocMode);
extern void func_80029EB0(int, int *, int, int, short, short, short, short, short, short);

void BattleLoadStageActorArchive(s32 stage) {
    RECT rect;
    BattleActorSlotPos *pSpawnPos;
    BattleActorArchiveFile *pFile;
    SpriteData *pSprite;
    void *pBuffer;
    s32 mode;
    s32 fileIndex;
    s32 streamIndex;
    s32 slotIndexLow;

    if (stage == 0xE3) {
        pSpawnPos = g_BattleActorSlotSpawnPos;
        rect.x = pSpawnPos[0].x;
        rect.y = pSpawnPos[0].y;
        rect.w = 0x40;
        rect.h = 0x100;
        MoveImage(&rect, 0x280, 0x100);
        rect.x = pSpawnPos[1].x;
        rect.y = pSpawnPos[1].y;
        rect.w = 0x40;
        rect.h = 0x100;
        MoveImage(&rect, 0x240, 0x100);
        rect.x = pSpawnPos[2].x;
        rect.y = pSpawnPos[2].y;
        rect.w = 0x40;
        rect.h = 0x100;
        MoveImage(&rect, 0x200, 0x100);
        DrawSync(0);
    }
    BattleUnloadActorArchive();
    ArchiveSetIndex(0xC, 2);
    g_BattleActorArchiveLoading = 1;
    D_800D2FDC = 1;
    fileIndex = stage * 2 + 0x22;
    streamIndex = stage * 2 + 0x23;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(fileIndex), 0);
    g_BattleStageActorArchive = pBuffer;
    ArchiveReadFileToBuffer(fileIndex, pBuffer, 0, 0x80);
    BattleWaitArchiveSync();
    pFile = g_BattleStageActorArchive;
    mode = (*(u16 *)(pFile->chunkOffset + (s32)pFile) >> 12) & 3;
    if (mode != 0) {
        pSprite = D_800C3E1C;
        g_BattleActorSlotMode = mode;
        BattleBeginAnimTask(0);
        if (mode == 1) {
            BattleClearFinishedSlotSprites(-1);
            g_BattleActorSlotUsedMask = 0;
        } else {
            g_BattleActorSlotUsedMask &=
                ~(1 << ((((u32)pSprite->flags_0xAC.flags & 3) << 2) | ((u32)pSprite->flags_0xA8 >> 30)));
            slotIndexLow = (u32)pSprite->flags_0xA8 >> 30;
            BattleClearFinishedSlotSprites((((u32)pSprite->flags_0xAC.flags & 3) << 2) | slotIndexLow);
        }
    }
    g_BattleStageStreamFile = ArchiveAllocStreamFile(8, 0);
    if (ArchiveDecodeAlignedSize(streamIndex) >= 0x11) {
        func_80029EB0(streamIndex, g_BattleStageStreamFile, 0, 0, 0, 0, 0, 0, 0, 0);
    }
    BattleWaitArchiveSync();
    DrawSync(0);
    g_BattleActorArchiveBuffer = g_BattleStageActorArchive;
    HeapFree(g_BattleStageStreamFile);
}

extern u8 g_BattleAnimScriptHalted;
extern s16 g_BattleActorAnimationIndex;
extern u8 g_BattleAudioFadeStarted;
extern s32 *g_BattleAudioManager;
extern void SoundSetAudioManagerVolumeWithFade(s32 *pManager, s32 arg1, s32 arg2);
extern SpriteAnimPackage g_SpriteAnimPackageDirs6;
extern u32 func_800C0FAC(void *pBuffer);
extern s32 SpriteAnimPackageTestFlag8000(void *pFrames);
extern void SpriteSetupAnimPackage(SpriteAnimPackage *pAnimPackage, void *pAnimPackageFile, SVEC2 tex, SVEC2 clut,
                                   u32 field_0x3C_1);
extern void SpriteSetSpecialAnimFile(void *pSprite, void *pAnimFile);
extern SpriteData *func_80023B84(SpriteData *pSprite, u8 *pAnimation, SpriteAnimPackage *pPackage);
extern void BattleReloadStageFile(void);
extern void TimerWorkListAddTask(void *pData, BattleTimerEntry *pEntry);
extern void TimerWorkListRemoveTask(BattleTimerEntry *pEntry);
extern u8 g_BattleSedsLoaded;

// Swaps the stage's actor animation in: rebuilds the shared animation package from the
// archive BattleLoadStageActorArchive just loaded, then either starts the animation the current
// actor's package selects (variant 0) or attaches the special animation file (1), and
// hands the same frame environment to the outgoing sprite.
s32 BattleStartStageActorAnimation(void) {
    SVEC2 tex;
    SVEC2 clut;
    BattleTimerEntry timerEntry;
    SpriteAnimPackage packageCopy;
    SpriteAnimPackage *pPackage;
    SpriteData *pSprite;
    SpriteData *pOldSprite;
    u16 *pAnims;
    u32 pSedsFile;
    s32 offset;
    s32 result;

    pPackage = &g_SpriteAnimPackageDirs6;
    pOldSprite = D_800C3E1C;
    TimerWorkListAddTask(NULL, &timerEntry);
    timerEntry.onTriggerCallback = NULL;
    BattleWaitArchiveSync();
    tex.x = 0x380;
    tex.y = 0x100;
    clut.x = 0;
    clut.y = 0x1F4;
    g_BattleAnimScriptHalted = 0;
    SpriteSetupAnimPackage(pPackage, g_BattleStageActorArchive, tex, clut, 0);
    BattleReloadStageFile();
    result = 0;
    if (SpriteAnimPackageTestFlag8000(pPackage->pFrames) != 0) {
        packageCopy = *(SpriteAnimPackage *)D_800C3E1C->pVramData;
        pAnims = pPackage->pAnimations;
        offset = pAnims[g_BattleActorAnimationIndex + 1];
        pSprite = func_80023B84(D_800C3E1C, (u8 *)(offset + (s32)pAnims), pPackage);
    } else {
        result = 1;
        pSprite = D_800C3E1C;
        SpriteSetSpecialAnimFile(pSprite, g_BattleStageActorArchive);
        SpritePlayAnimation(pSprite, -1);
    }
    pSedsFile = func_800C0FAC(g_BattleStageActorArchive);
    pSprite->field_0x50 = pSedsFile;
    pOldSprite->field_0x50 = pSedsFile;
    g_BattleSedsLoaded = 1;
    g_BattleAudioFadeStarted = 1;
    SoundSetAudioManagerVolumeWithFade(g_BattleAudioManager, 0x60, 0x78);
    TimerWorkListRemoveTask(&timerEntry);
    return result;
}
void BattleSetSpriteTemplate(void *pArg) {
    D_800C3E1C = pArg;
}
void BattleRequestStageLoad(s16 stage) {
    g_BattleStageFileIndex = stage;
    g_BattleStageLoadQueued = 0;
}

void BattleLoadStageActor(s32 stage) {
    BattleLoadStageActorArchive(stage);
    BattleStartStageActorAnimation();
    g_BattleStageLoadQueued = 1;
}
/* The streamed stage data behind g_BattleStageData: the two origins BattleInitStageDisplay
   publishes as the anim group and slot vector state. */
typedef struct {
    /* 0x000 */ u8 unk0[0x47C];
    /* 0x47C */ SVEC unk47C;
    /* 0x482 */ SVEC unk482;
} BattleStageData; // Size: 0x488

extern void func_800B7870(void);
extern void SoundLoadAndPlaySedsBank(void);
extern void func_801E8588(void);
extern void func_801E91E8(void);
extern void func_801E9594(void);
extern void func_801E893C(void);
extern void BattleInitializeStage(void);
extern u8 func_801E7210(void *pData, void *pFileBuffer, void *pStreamBuffer, void *pTileSource,
                        void *pTileSourceTail, void *pColorSources);
extern void BattleSetColorSources(void *pColorSources, void *pDestination);
extern u8 g_BattleStageIndex;
extern s32 g_SystemStreamedFileData;
extern void *D_80059520;
extern void *g_SystemStreamedFileBuffer;
extern u8 D_800CCB94[];
extern u8 D_800C4A39[];

void BattleLoadStage(s32 stage) {
    u8 *pBase;
    u8 colorFlag;

    g_BattleStageIndex = stage;
    BattleInitDispEnvAndDrawEnv();
    SoundLoadAndPlaySedsBank();
    switch (stage) {
    case 0:
        func_800B7870();
        break;
    case 1:
        ArchiveCdDataSync(0);
        func_801E8588();
        break;
    case 2:
        ArchiveCdDataSync(0);
        func_801E91E8();
        break;
    case 3:
        ArchiveCdDataSync(0);
        func_801E9594();
        break;
    case 4:
        ArchiveCdDataSync(0);
        func_801E893C();
        break;
    case 5:
        func_800B7870();
        break;
    default:
        func_800B7870();
        break;
    }
    ArchiveCdDataSync(0);
    BattleInitializeStage();
    colorFlag = func_801E7210(&g_SystemStreamedFileData, D_80059520, g_SystemStreamedFileBuffer, D_800CCB94,
                              D_800CCB94 + 0x20, D_800C4A39);
    pBase = (u8 *)g_BattleStateWork;
    pBase[0xB88] = colorFlag;
    BattleSetColorSources(D_800C4A39, pBase + 0x4BF9);
}


/* The stage origins BattleInitStageDisplay publishes: g_BattleSlotVectors is the origin
   pair 8 bytes behind g_BattleSlotVectorsB, so both globals are two of these. */
typedef struct {
    /* 0x0 */ SVEC vec;
    /* 0x6 */ u16 unk6;
} BattleStageOrigin; // Size: 0x8

extern BattleStageData *g_BattleStageData;
extern BattleStageOrigin g_BattleAnimGroupStates[2];
extern BattleStageOrigin g_BattleSlotVectors[2];
extern SVEC g_BattleSlotVectorsB;
extern s32 g_GameWdsEntrySlot3;
extern void func_801E62E0(s32 arg0);
extern void BattleInitFrameRenderState(void);
extern void BattleInitStateWorkBuffers(void);

void BattleInitStageDisplay(s32 arg0) {
    BattleInitFrameRenderState();
    BattleInitStateWorkBuffers();
    func_801E62E0(arg0);
    SoundFreeWdsEntry((void *)g_GameWdsEntrySlot3);

    SpriteSetSVec(&g_BattleAnimGroupStates[0].vec, g_BattleStageData->unk482.x, g_BattleStageData->unk482.y,
                  g_BattleStageData->unk482.z);
    SpriteSetSVec(&g_BattleSlotVectors[0].vec, g_BattleStageData->unk482.x, g_BattleStageData->unk482.y,
                  g_BattleStageData->unk482.z);
    SpriteSetSVec(&g_BattleAnimGroupStates[1].vec, g_BattleStageData->unk47C.x, g_BattleStageData->unk47C.y,
                  g_BattleStageData->unk47C.z);
    SpriteSetSVec(&g_BattleSlotVectorsB, g_BattleStageData->unk47C.x, g_BattleStageData->unk47C.y,
                  g_BattleStageData->unk47C.z);
    SetDispMask(1);
}

/* One of the battle's two frame environments: the DRAWENV a frame draws with,
   that frame's DISPENV 0x5C bytes later, then the frame's ordering table (the 0x1000
   tags BattleInitFrameRenderState clears with ClearOTagR at DRAWENV + 0x70). */
typedef struct {
    /* 0x0000 */ DRAWENV draw;
    /* 0x005C */ DISPENV disp;
    /* 0x0070 */ u8 otBuffer[0x4000];
} BattleFrameEnv; // Size: 0x4070

/* The battle work block at g_BattleStateWork seen from its frame environments on. The
   0xB70 bytes before them are the actor table and the rest of the block. */
typedef struct {
    /* 0x0000 */ u8 unk0[0xB70];
    /* 0x0B70 */ BattleFrameEnv frames[2];
} BattleEnvBlock; // Size: 0x8C50

// This unit is a cdk unit (XenoBattleTailCdk, per-file): retail rebases the tail
// once (addiu $s0,$s0,-0xBCC off the DISPENV base = g_BattleStateWork) and then does eight
// sh off that register, where plain 2.7.2 folds base+offset into one absolute
// address per store and maspsx expands each through $at (16 insns instead of 11).
// The pBase assignment must stay after the SetGeomOffset call: that is what puts
// the three prologue saves in retail's order.
void BattleInitDispEnvAndDrawEnv(void) {
    u8 *pBase;
    BattleEnvBlock *pEnv;

    SetGeomOffset(0xA0, 0xA4);
    pBase = (u8 *)&D_800C4A7C;
    SetDefDispEnv((DISPENV *)pBase, 0, BATTLE_DISP_HEIGHT, BATTLE_DISP_WIDTH, BATTLE_DISP_HEIGHT);
    SetDefDispEnv((DISPENV *)(pBase + 0x4070), 0, 0, BATTLE_DISP_WIDTH, BATTLE_DISP_HEIGHT);
    SetDefDrawEnv((DRAWENV *)(pBase - 0x5C), 0, 0, BATTLE_DISP_WIDTH, BATTLE_DISP_HEIGHT);
    SetDefDrawEnv((DRAWENV *)(pBase + 0x4014), 0, BATTLE_DISP_HEIGHT, BATTLE_DISP_WIDTH, BATTLE_DISP_HEIGHT);

    pEnv = (BattleEnvBlock *)(pBase - 0xBCC);
    pEnv->frames[1].disp.screen.y = 10;
    pEnv->frames[0].disp.screen.y = 10;
    pEnv->frames[1].disp.screen.w = 256;
    pEnv->frames[0].disp.screen.w = 256;
    pEnv->frames[1].disp.screen.x = 0;
    pEnv->frames[0].disp.screen.x = 0;
    pEnv->frames[1].disp.screen.h = 216;
    pEnv->frames[0].disp.screen.h = 216;
}
void BattleWaitArchiveSync(void) {
    while (ArchiveDataSync() != 0) {
        func_800BE790();
    }
}

/* Archive entry table at g_BattleSoundEffectArchiveEntries: the archive file index to load at +0 (it is what
   ArchiveDecodeAlignedSize and ArchiveStartStreamQueue take) and the base sound id at +2. */
typedef struct {
    /* 0x0 */ u16 fileIndex;
    /* 0x2 */ s16 soundId;
} BattleArchiveEntry; // Size: 0x4

/* Archive read request filled in on the stack and handed to ArchiveStartStreamQueue: the archive
   file index to load and the buffer it is decoded into, twice, then the third entry
   zeroed because ArchiveStartStreamQueue walks 8-byte entries until one's fileIndex is 0. */
typedef struct {
    /* 0x0  */ u16 fileIndex1;
    /* 0x2  */ u16 pad2;
    /* 0x4  */ void *pBuffer1;
    /* 0x8  */ u16 fileIndex2;
    /* 0xA  */ u16 padA;
    /* 0xC  */ void *pBuffer2;
    /* 0x10 */ u16 fileIndex3; // zero: ends the entry list ArchiveStartStreamQueue walks
    /* 0x12 */ u16 pad12;
    /* 0x14 */ s32 buffer3;
    /* 0x18 */ u16 unk18;
    /* 0x1A */ u16 pad1A;
    /* 0x1C */ s32 unk1C;
} BattleArchiveRequest; // Size: 0x20

extern BattleArchiveEntry g_BattleSoundEffectArchiveEntries[];
extern void BattleFreeWdsEntry(void);
extern void ArchiveStartStreamQueue(void *pRequest, s32 arg1, s32 arg2);
extern void SoundAddSedsEntry(void *pEntry);
extern void *SoundLoadWdsFile(void *pBuffer, s32 arg1);
extern void SoundFreeWdsEntry(void *pWds);
extern void SoundRemoveSedsEntry(void *pBuffer);
extern void SoundPlaySoundEffectOnFreePair(s32 arg0);
extern s32 SoundGetActiveElementMask(s32 arg0);
extern s16 SoundGetPendingSpuCommandType(s32 arg0);

void BattleLoadSoundEffectFilesAndPlay(s32 arg0, s32 arg1) {
    BattleArchiveRequest request;
    BattleArchiveEntry *pEntry;
    BattleArchiveEntry *pTable;
    void *pBuffer1;
    void *pBuffer2;
    void *pWds;
    s32 fileIndex;
    s32 id;

    BattleFreeWdsEntry();
    BattleWaitArchiveSync();
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_SOUND, 1);

    // the table needs its own pointer local; spelling every site as g_BattleSoundEffectArchiveEntries[i] moves a register.
    pTable = g_BattleSoundEffectArchiveEntries;
    pEntry = &pTable[arg0];
    request.fileIndex1 = pEntry->fileIndex;
    pBuffer1 = HeapAlloc(ArchiveDecodeAlignedSize(request.fileIndex1), 0);
    request.pBuffer1 = pBuffer1;
    if (arg0 == 8) {
        request.fileIndex2 = pTable[8].fileIndex + 1;
    } else {
        fileIndex = pEntry->fileIndex + 1;
        request.fileIndex2 = fileIndex + arg1;
    }
    pBuffer2 = HeapAlloc(ArchiveDecodeAlignedSize(request.fileIndex2), 0);
    request.pBuffer2 = pBuffer2;
    request.buffer3 = 0;
    request.fileIndex3 = 0;
    ArchiveStartStreamQueue(&request, 0, 0);

    BattleWaitArchiveSync();
    SoundAddSedsEntry(pBuffer1);
    pWds = SoundLoadWdsFile(pBuffer2, 0);
    while (SoundGetPendingSpuCommandType(0) != 0) {
        func_800BE790();
    }
    id = g_BattleSoundEffectArchiveEntries[arg0].soundId + arg1 + (*(u16 *)((u8 *)pBuffer1 + 0x14) << 16);
    SoundPlaySoundEffectOnFreePair(id);
    while (SoundGetActiveElementMask(id) != 0) {
        func_800BE790();
    }
    SoundRemoveSedsEntry(pBuffer1);
    SoundFreeWdsEntry(pWds);
    HeapFree(pBuffer2);
    HeapFree(pBuffer1);
}

/* The battle work block that g_BattleStateWork + 0x8000 starts: the render and
   pad state. Only the fields this unit touches are typed here. */
typedef struct {
    /* 0x000 */ u8 unk0[0xC50];
    /* 0xC50 */ u8 *pRenderEnv; // one of the two double-buffered frame env blocks
    /* 0xC54 */ u_long *pCurrentOT; // that block's ordering table at +0x70
    /* 0xC58 */ u8 unkC58[0x2C];
    /* 0xC84 */ s32 colorSetIndex; // selects the effect colour set; cleared at stage load, 1 after a change
    /* 0xC88 */ u8 unkC88[0x120];
    /* 0xDA8 */ u8 unkDA8;
    /* 0xDA9 */ u8 unkDA9[0x3];
    /* 0xDAC */ s32 waitFrameCountdown; // the frame wait func_800BE790 keeps in g_BattleWaitFrameCountdown
    /* 0xDB0 */ u8 unkDB0[0x4D0];
} BattleRenderState; // Size: 0x1280

/* The work block at g_BattleStateWork seen from its sprite pointers: the eleven
   sprites this function clears the 0x40 flag of on the way out. */
typedef struct {
    /* 0x0000 */ u8 unk0[0x8C8C];
    /* 0x8C8C */ SpriteData *pOwnedSprites[BATTLE_ACTOR_SLOT_COUNT];
} BattleOwnedSprites; // Size: 0x8CB8

extern void BattleReleaseActorSlot(s32 index);
extern void GfxFreeWorkBuffers(void);
extern void WorkListsFreeAllEntries(void);
extern void BattleFreeAllModelSlots(void);
extern void BattleFreeSceneResources(void);
extern void *g_BattleSoundBankMain;
extern void *g_BattleSceneResources;
extern u8 g_IsBattle;
extern void BattleStartScreenFade(s32 frames, s32 abr, u8 r, u8 g, u8 b);
extern void func_800A9FF0(s32 arg0);
extern void BattleFindAnimationTask(SpriteData *pSprite, s32 arg1, s32 arg2);
extern void *D_800D39C8;

void BattleStopSpritesAndReleaseActors(s32 mode) {
    BattleRenderState *pWork;
    SpriteData *pFadeSprite;
    SpriteData *pSprite;
    void *pBuffer;
    u8 *pBase;
    s32 i;
    s32 j;

    switch (mode) {
    case 1:
        break;
    case 0:
        BattleBeginAnimTask(-1);
        for (j = 0; j != 3; j++) {
            pSprite = ((BattleOwnedSprites *)g_BattleStateWork)->pOwnedSprites[j];
            if (pSprite != NULL && (s8)pSprite->flags_0xAC.bytes[3] != 0x15) {
                BattleFindAnimationTask(pSprite, 0, 2);
                SpritePlayAnimation(pSprite, 0x18);
            }
        }
        break;
    case 2:
        BattleBeginAnimTask(0);
        BattleStartScreenFade(BATTLE_FADE_FRAME_COUNT, 2, 0xFF, 0xFF, 0xFF);
        for (i = 0; i != 3; i++) {
            pFadeSprite = ((BattleOwnedSprites *)g_BattleStateWork)->pOwnedSprites[i];
            if (pFadeSprite != NULL && (s8)pFadeSprite->flags_0xAC.bytes[3] != 0x15) {
                SpritePlayAnimation(pFadeSprite, 5);
            }
        }
        for (i = BATTLE_FADE_FRAME_COUNT; i > 0; i--) {
            func_800BE790();
        }
        break;
    }
    for (i = BATTLE_FIRST_ACTOR_SLOT; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        func_800A9FF0(i);
        BattleReleaseActorSlot(i);
    }
    BattleFreeWdsEntry();
    BattleWaitArchiveSync();
    ArchiveSetIndex(0x2C, 0);
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(5), 1);
    ArchiveReadFileToBuffer(5, pBuffer, 0, 0x80);
    BattleWaitArchiveSync();
    g_GameWdsEntrySlot3 = SoundLoadWdsFile(pBuffer, 0);
    while (SoundGetPendingSpuCommandType(0) != 0) {
        func_800BE790();
    }
    HeapFree(pBuffer);
    HeapFree(D_800D39C8);
    pBase = (u8 *)g_BattleStateWork;
    pWork = (BattleRenderState *)(pBase + BATTLE_RENDER_STATE_OFFSET);
    pWork->unkDA8 = 0;
}


void BattleFreeBattleResources(void) {
    u8 *pStateBase;
    BattleRenderState *pState;
    s32 i;

    pStateBase = (u8 *)g_BattleStateWork;
    pState = (BattleRenderState *)(pStateBase + 0x8000);
    if (pState->colorSetIndex == 0) {
        func_800BE790();
    }
    DrawSync(0);
    for (i = 0; i != 0xB; i++) {
        BattleReleaseActorSlot(i);
    }
    GfxFreeWorkBuffers();
    WorkListsFreeAllEntries();
    SoundRemoveSedsEntry(g_BattleSoundBankMain);
    HeapFree(g_BattleSoundBankMain);
    g_IsBattle = 0;
    DrawSync(0);
    BattleFreeAllModelSlots();
    BattleFreeSceneResources();
    HeapFree(g_BattleSceneResources);
}

/* Battle state pointed to by g_BattleState; the fields its state machine and this unit
   read (the whole layout is misc33's BattleMisc33State). */
typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ SpriteData *pSprite;
    /* 0x08 */ void (*pUpdate)(); // the state machine's body; the frame loop calls through it
    /* 0x0C */ u8 unkC[0x10];
    /* 0x1C */ s32 stateStep; // the step BattleApplyStateStep copies into pendingStep
    /* 0x20 */ s32 initialActorIndex; // the actor index the init hands to BattleSetCurrentActorSprite
    /* 0x24 */ s32 actorIndex;
    /* 0x28 */ u32 partKey; // the actor's slot key: ((sprite->flags_0xAC & 3) << 2) | (flags_0xA8 >> 30)
    /* 0x2C */ s32 pathIndex; // cursor into the target-position path at g_BattleStateWork + 0xA3C
    /* 0x30 */ s32 unk30;
    /* 0x34 */ s32 timer; // what is left of the current step's wait
    /* 0x38 */ u8 unk38[0x8];
    /* 0x40 */ void *savedActorSlot; // an index, not a pointer: BattleTearDownState passes it to BattleLoadActorSlotAnimation
} BattleUnitState; // Size: 0x44

extern BattleUnitState *g_BattleState;
extern void BattleActorUpdateGroundHeightAndTriangle(SpriteData *pSprite);

extern u8 g_IsBattle;
extern u8 g_FlagTimerWorkListAdds;
extern s32 g_GfxWorkListCapacity;
extern s32 g_ModelRenderTestFlags;
extern void BattleResetStateGlobals(void);
extern void BattleResetTimerTaskGlobals(void);
extern void WorkListsReset(void);
extern void BattleResetAnimState(void);
extern void GfxAllocateWorkBuffers(s32 workBufferSize, s32 allocFlag);
extern void BattleClearActorMask(void);
extern void BattleEmptyHook(void);

void BattleInitStateWorkBuffers(void) {
    g_IsBattle = 1;
    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 0;
    g_GfxWorkListCapacity = 0x2000;
    BattleResetStateGlobals();
    BattleResetTimerTaskGlobals();
    WorkListsReset();
    BattleResetAnimState();
    GfxAllocateWorkBuffers(0x5000, 0);
    BattleClearActorMask();
    BattleClearFlagD2FDC();
    BattleEmptyHook();
    g_ModelRenderTestFlags = 0;
}

extern s32 g_BattleLiveSlotCount;
extern s32 g_AnimScriptExtraTicks;
extern s32 g_GfxOTDepthShift;

void BattleInitFrameRenderState(void) {
    BattleActorSlot *pSlot;
    BattleEnvBlock *pEnv;
    BattleRenderState *pWork;
    u8 *pBase;
    BattleFrameEnv *pFrame;
    u8 *pOldOT;
    s32 extraTicks;
    s32 i = BATTLE_FIRST_ACTOR_SLOT;

    g_BattleLiveSlotCount = 0;
    pSlot = (BattleActorSlot *)g_BattleStateWork;
    for (; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (pSlot[i].unk6 < 0x11 && pSlot[i].inUse != 0) {
            g_BattleLiveSlotCount++;
        }
    }
    g_AnimScriptExtraTicks = g_BattleLiveSlotCount / 2 - 1;
    if (g_AnimScriptExtraTicks < 0) {
        g_AnimScriptExtraTicks = 0;
    }
    pBase = (u8 *)g_BattleStateWork;
    pEnv = (BattleEnvBlock *)pBase;
    pWork = (BattleRenderState *)(pBase + BATTLE_RENDER_STATE_OFFSET);
    extraTicks = g_AnimScriptExtraTicks;
    g_AnimScriptExtraTicks = 0;
    pFrame = &pEnv->frames[0];
    pOldOT = pWork->pRenderEnv;
    g_GfxOTDepthShift = 2;
    pWork->waitFrameCountdown = extraTicks;
    if (pOldOT == (u8 *)pFrame) {
        pFrame = &pEnv->frames[1];
    }
    pWork->pRenderEnv = (u8 *)pFrame;
    pWork->pCurrentOT = (u_long *)pFrame->otBuffer;
    ClearOTagR((u_long *)pWork->pCurrentOT, BATTLE_OT_TAG_COUNT);
    pWork->colorSetIndex = 1;
    pEnv->frames[1].draw.isbg = pEnv->frames[0].draw.isbg;
    pEnv->frames[1].draw.r0 = pEnv->frames[0].draw.r0;
    pEnv->frames[1].draw.g0 = pEnv->frames[0].draw.g0;
    pEnv->frames[1].draw.b0 = pEnv->frames[0].draw.b0;
    pWork->pRenderEnv = (u8 *)&pEnv->frames[1];
    pWork->unkDA8 = 0;
}

void BattleEmptyHook(void) {
}

extern u8 g_BattleSoundArchiveLoaded;
extern u8 g_BattleActorArchiveReady; // the stage actor archive's stream file is loaded
extern void *g_BattleWdsEntry;
extern u32 g_BattleActorArchivePartKey;
extern u16 g_BattleActorSlotDoneMask; // one bit per actor slot, cleared for the slot the init claims
extern s32 g_BattleCommandRowIndex;
extern void BattleLoadSoundWdsFile(void);
extern void BattleSetStateStep(s32 arg0);
extern void BattleApplyStateStep(void);
extern void BattleSetActorTargetFromPathPosition(SpriteData *pSprite);
extern void BattleLoadActorArchiveFile(SpriteData *pSprite);
extern void BattleCollectRowActorsAndLinkTarget(SpriteData *pSprite);
extern BattleUnitState *BattleCreateState(void);
extern SpriteData *BattleSetCurrentActorSprite(s32 actorIndex);

/* The command row table g_BattleStateWork + 0x108 starts: 0x48-byte rows, this unit
   only reading the row's u16 at 0x14E (misc32 declares the whole row). */
typedef struct {
    /* 0x000 */ u8 unk0[0x14E];
    /* 0x14E */ u16 slotMask; // the actor mask the row's queued command gets (g_BattleCommandActorMask)
} BattleCommandRow; // Size: 0x150

void BattleInitActorSlotAnimation(s32 arg0, s32 slot, s32 arg2, s32 arg3) {
    BattleUnitState *pState;
    SpriteData *pSprite;
    void *pBuffer;
    u32 direction; // flags_0xA8 bits 30-31, one half of the archive part key
    u32 part;      // flags_0xAC bits 0-1, the other half
    s32 step;

    BattleSetAnimTaskDoneState(0);
    if (g_BattleState != NULL) {
        while (1) {
            asm("break 0x400");
        }
    }
    func_800BE790();
    func_800BE790();
    g_BattleAnimScriptHalted = 0;
    g_BattleActorSlotDoneMask &= ~(1 << slot);
    pState = BattleCreateState();
    g_BattleState = pState;
    pState->savedActorSlot = arg3;
    pState->initialActorIndex = slot;
    BattleCollectRowActorsAndLinkTarget(BattleSetCurrentActorSprite(slot));
    g_BattleActorAnimationIndex = 0;
    pSprite = g_BattleState->pSprite;
    if (((BattleActorSlot *)g_BattleStateWork)[slot].inUse == 0) {
        BattleFreeWdsEntry();
        g_BattleSoundArchiveLoaded = 0;
        BattleSetAnimTaskShort(0xC0);
        if (SpriteAnimPackageTestFlag8000(((SpriteAnimPackage *)pSprite->pVramData)->pFrames) == 0) {
            g_BattleActorArchiveReady = 0;
            if (g_BattleActorArchiveBuffer != NULL) {
                direction = (u32)pSprite->flags_0xA8 >> 30;
                part = (u32)pSprite->flags_0xAC.flags & 3;
                if (((part << 2) | direction) == g_BattleActorArchivePartKey) {
                    goto done;
                }
            }
            BattleLoadActorArchiveFile(pSprite);
        } else {
            if (g_BattleActorArchiveReady == 0) {
                BattleWaitArchiveSync();
                ArchiveSetIndex(0x2C, 0);
                pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(7), 0);
                ArchiveReadFileToBuffer(7, pBuffer, 0, 0x80);
                BattleWaitArchiveSync();
                BattleFreeWdsEntry();
                g_BattleWdsEntry = SoundLoadWdsFile(pBuffer, 0);
                while (SoundGetPendingSpuCommandType(0) != 0) {
                    func_800BE790();
                }
                HeapFree(pBuffer);
            }
            g_BattleActorArchiveReady = 1;
        }
    } else {
        BattleFreeActorArchiveAndSoundSeds();
        BattleLoadSoundWdsFile();
        BattleSetStateStep(8);
        func_800BEE2C(slot, arg2, 0x1A);
        BattleSetAnimTaskShort(0xC0);
    }
done:
    if (arg0 == 0) {
        if (((BattleActorSlot *)g_BattleStateWork)[slot].inUse != 0) {
            func_800BEE2C(slot, ((BattleCommandRow *)((u8 *)g_BattleStateWork + g_BattleCommandRowIndex * 0x48))->slotMask, 2);
        } else {
            SpriteSetCallback(pSprite, BattleApplyStateStep);
            BattleSetActorTargetFromPathPosition(pSprite);
        }
    } else {
        step = 4;
        if (((BattleActorSlot *)g_BattleStateWork)[slot].inUse != 0) {
            step = 9;
        }
        BattleSetStateStep(step);
    }
}
void BattleFreeActorArchiveAndSoundSeds(void) {
    BattleWaitArchiveSync();
    BattleLoadArchiveEntryFile();
    while (g_NumFlaggedTimerWorkListEntries != BattleIsTimerTaskActive()) {
        func_800BE790();
    }
    BattleFreeSoundSeds();
    if (g_BattleActorArchiveBuffer != NULL) {
        HeapFree(g_BattleActorArchiveBuffer);
        g_BattleActorArchiveBuffer = NULL;
    }
}

void BattleUnloadActorArchive(void) {
    ArchiveStopTransfer(0);
    BattleFreeActorArchiveAndSoundSeds();
}

extern void BattleDestroyState(void);
extern void func_800BEE2C(u16 arg0, u16 arg1, s32 arg2);

void BattleActorInitSpriteFromSlot(void) {
    BattleActorSlot *pTable;
    SpriteData *pSprite;
    u32 slotHigh;
    s32 index;

    if (g_BattleState == NULL) {
        return;
    }
    BattleSetCurrentActorSprite(g_BattleState->initialActorIndex);
    pTable = g_BattleStateWork;
    pSprite = g_BattleState->pSprite;
    slotHigh = (u32)pSprite->flags_0xA8 >> 30;
    index = ((pSprite->flags_0xAC.flags & 3) << 2) | slotHigh;
    if (pTable[index].inUse != 0) {
        func_800BEE2C(index, 0, 0x1F);
    } else {
        pSprite->position.x = pTable[g_BattleState->actorIndex].x << 16;
        pSprite->position.z = pTable[g_BattleState->actorIndex].z << 16;
        BattleActorUpdateGroundHeightAndTriangle(pSprite);
        pSprite->position.y = pSprite->groundY << 16;
        SpritePlayAnimation(pSprite, (s8)pSprite->flags_0xB0.bytes[0]);
        SpriteSetCallback(pSprite, NULL);
    }
    BattleDestroyState();
}


extern u8 D_800C3688;
extern void BattleSetFlag2DBAndReleaseAssets(void);
extern void func_800C0314(void);
extern void func_800C0564(void);
extern void BattleSetAnimTaskDoneState(s32 value);
extern void BattleFreeTimerTaskIfActive(void);
extern void BattleReleaseAllActorSlots(void);
extern void BattleSetAnimTaskShort(s16 value);
extern void BattleLoadActorSlotAnimation(s32 index);

void BattleTearDownState(void) {
    SpriteData *pSprite;
    SpriteData *pOwnedSprite;
    BattleOwnedSprites *pSprites;
    s32 slot;
    s32 i;

    // retail loads the sprite before testing the pointer, which is what keeps
    // g_BattleState's address in $s1 across the calls below.
    pSprite = g_BattleState->pSprite;
    if (g_BattleState == NULL) {
        return;
    }
    g_BattleAnimScriptHalted = 0;
    g_BattleActorAnimationIndex = 0;
    g_BattleActorArchiveReady = 0;
    BattleSetFlag2DBAndReleaseAssets();
    DrawSync(0);
    slot = g_BattleState->savedActorSlot;
    SpriteSetCallback(pSprite, NULL);
    func_800C0314();
    while (g_NumFlaggedTimerWorkListEntries != BattleIsTimerTaskActive()) {
        func_800BE790();
    }
    func_800C0564();
    BattleUnloadActorArchive();
    BattleSetAnimTaskDoneState(1);
    BattleFreeTimerTaskIfActive();
    BattleLoadArchiveEntryFile();
    BattleReleaseAllActorSlots();
    D_800C3688 = 0;
    BattleSetAnimTaskShort(0xC0);
    BattleDestroyState();
    BattleLoadActorSlotAnimation(slot);
    if (g_BattleAudioFadeStarted != 0) {
        SoundSetAudioManagerVolumeWithFade(g_BattleAudioManager, 0x7F, 0x50);
    }
    g_BattleAudioFadeStarted = 0;
    pSprites = (BattleOwnedSprites *)g_BattleStateWork;
    for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        pOwnedSprite = pSprites->pOwnedSprites[i];
        if (pOwnedSprite != NULL) {
            pOwnedSprite->flags_0xAC.flags &= ~0x40;
        }
    }
}

void BattleSpritePlayStoredAnimation(SpriteData *pSprite) {
    SpritePlayAnimation(pSprite, (s8)pSprite->flags_0xB0.bytes[0]);
    SpriteSetCallback(pSprite, NULL);
}
