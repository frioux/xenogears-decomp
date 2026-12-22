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
