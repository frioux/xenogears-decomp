#include "common.h"
#include "battle/actor.h"
#include "main/game.h"
#include "psyq/libgpu.h"

// The hp, mp and fuel amounts BattleFillSlotEffectAmounts fills, in that order
// (battle/main/misc19_r2.c): BattleBeginActorStatAnimation queues one action per
// non-zero entry.
#define BATTLE_EFFECT_AMOUNT_COUNT 3
// The queue's command key: BattleClearCommandSlots clears these bytes and
// BattleCheckCommandKeyStatusBit compares them against a command row's.
#define BATTLE_COMMAND_KEY_LENGTH 7
// Command byte of a slot that holds no command: BattleClearCommandSlots and
// BattleInitSlotRowsForActor store it, BattleCheckActorCommandAvailable refuses to
// index through it (queued commands are 0xF4-0xFD, see battle/main/misc4.c).
#define BATTLE_COMMAND_NONE 0xFF
// Command id that goes with a slot's action: BattleAdvanceCommandStep writes it into
// g_BattleCommandSlotIds beside the slot mask (battle/main/misc15.c names the same byte).
#define BATTLE_COMMAND_ID_SLOT 0xF3
// Bit of a command row's flags word (D_800CCD1C, read as BattleCommandRow below) that marks
// the row as already queued; BattleAdvanceCommandStep only records its command when set.
#define BATTLE_COMMAND_ROW_FLAG_QUEUED 0x800
// The command slot rows BattleCheckCommandKeyStatusBit walks (g_BattleCommandSlotRows):
// one per key a queued command can match, the found-row ladder below counting down
// from the last of them.
#define BATTLE_COMMAND_SLOT_COUNT 13
// The rows of the 0x48-byte command record table BattleInitSlotRowsForActor clears.
#define BATTLE_COMMAND_RECORD_COUNT 32
// Bytes of one command column's row text buffer: the size BattleAllocTextBuffer is asked for
// each of the three g_BattleSlotTextBuffers.
#define BATTLE_COMMAND_TEXT_BUFFER_SIZE 30
// The text buffers a command column draws through, and the rows each one holds:
// a drawn row picks its buffer with g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER].
#define BATTLE_COMMAND_TEXT_BUFFER_COUNT 3
#define BATTLE_TEXT_ROWS_PER_BUFFER 2
// The most steps a linear move takes in one frame: BattleSetupLinearMove rolls
// g_BattleLerpStepsPerFrame from 1 to it.
#define BATTLE_LERP_STEPS_PER_FRAME_MAX 8
// The last step index g_BattleCommandQueue's step counter walks through.
#define BATTLE_COMMAND_STEP_MAX 8
// The battle slots func_80085618 steps and how many of them are character slots
// (BattleReleaseCharSlot is called for the rest).
#define BATTLE_ACTIVE_SLOT_COUNT 11
#define BATTLE_CHAR_SLOT_COUNT 3
// The digit sprite ids func_80086C88 blits as a slot's value, and the id that means
// "this digit is blank".
#define BATTLE_VALUE_DIGIT_COUNT 4
#define BATTLE_VALUE_DIGIT_NONE 0xFF

extern u8 *g_BattleCommandQueue;
extern u8 *g_BattleCommandSlotRows[];
extern u8 *g_BattleCommandStatusBytes[];
extern u8 *g_BattleDisplayState;
extern u8 g_BattleSlotRecords[];
extern u8 g_BattleCharSlotUsage[];
extern u16 g_BattleStateFlags;
extern u8 g_BattleSlotEnabledFlags[];
extern u8 g_BattleSlotCurveRunning;
extern u16 g_BattleSlotFlag8000Mask;
extern u16 g_BattleSlotFlag8000MaskWord[] __asm__("g_BattleSlotFlag8000Mask");
extern u16 g_BattleActionSlotMask;
extern u16 g_BattleActionStateFlags;
extern u16 g_BattleActionParam;
extern u8 g_BattleActionActorSlot;
extern u8 g_BattleActionSlotIndex;
// One 0x48-byte row of the command record table at g_BattleCommandRecords: the
// queueing actor's slot at +0xD, the row's slot mask at +0 and the command byte at
// +0x31 (BATTLE_COMMAND_NONE while the row is empty).
typedef struct {
    /* 0x00 */ u16 slotMask;
    /* 0x02 */ u8 unk2[0xB];
    /* 0x0D */ u8 actorSlot;
    /* 0x0E */ u8 unkE[0x16];
    /* 0x24 */ u16 param; // the queued command's argument word, read per the command byte at +0x31
    /* 0x26 */ u8 unk26[0xB];
    /* 0x31 */ u8 command;
    /* 0x32 */ u8 unk32[0x16];
} BattleCommandRecord; // Size: 0x48

// The word at +0 of one 0x170-byte command row (D_800CCD1C): bit 0x800 marks a row
// whose action is already queued.
typedef struct {
    /* 0x000 */ u16 flags;
    /* 0x002 */ u8 unk2[0x16E];
} BattleCommandRow; // Size: 0x170

// The active/accessory pair of effect flag words: one row of the five the slot
// entry carries, each active word at +0 and the accessory-granted copy of the same
// bits at +0x2 (include/battle/actor.h, BattleTableEntry's activeEffectFlags).
typedef struct {
    /* 0x0 */ u16 active;
    /* 0x2 */ u16 accessory;
} BattleSlotEffectFlags; // Size: 0x4

// The 0x170-byte battle slot entry as the stat display reads it: the hp pair at +0
// and the five active-effect words from +0x30. The rest of the entry is
// BattleSlotEntry in src/battle/main/misc8.c.
typedef struct {
    /* 0x000 */ s16 hp;
    /* 0x002 */ u16 maxHp;
    /* 0x004 */ s16 unk4;
    /* 0x006 */ u16 unk6;
    /* 0x008 */ u8 unk8[0x28];
    /* 0x030 */ BattleSlotEffectFlags activeEffects[5];
    /* 0x044 */ u8 unk44[0x4C];
    /* 0x090 */ u16 unk90;
    /* 0x092 */ u16 unk92;
    /* 0x094 */ u8 unk94[0x24];
    /* 0x0B8 */ s32 unkB8;
    /* 0x0BC */ s32 unkBC;
    /* 0x0C0 */ u8 unkC0[0x14];
    /* 0x0D4 */ u16 unkD4;
    /* 0x0D6 */ u8 unkD6[0x9A];
} BattleSlotStatEntry; // Size: 0x170

extern BattleCommandRecord g_BattleCommandRecords[];
extern BattleSlotStatEntry g_BattleSlotEntriesBase[];
extern u8 g_BattleSoundEnabled;
extern u8 g_BattleSlotDisplayInitialized;
extern u8 g_BattleSlotFlags[];
extern u8 D_800C3EB5[];
extern u8 D_800D301D[];
extern u8 g_BattleSlotPositions[];
extern u8 D_800C3EC0[];
extern u8 *g_BattleSlotParamTable;

extern void BattleApplySlotCurve(u8);
extern void func_80085618(u8);
extern void BattleInitActiveSlotActions(u16);
extern u8 BattleRunCurrentActionRow(void);
extern s32 BattleSlotBitMask(u8);
extern void BattleDrawCommandRowSprites(void);
extern s32 func_800877E0(s32, s32);
extern s32 BattleFindMinValueOtherSlot(s32);
extern void BattleInitActorSlotAnimation(s32, s32, s32, s32);
extern u8 BattleSlotBitMaskInverted(u8);
extern s32 BattleFillSlotEffectAmounts(u8, s32 *);
extern s32 func_80086028(u8, s32, s32, u8, u32 **, u8);
extern void BattleClearSlotCurveEntry(void);
extern void BattleAttachActorAnimScripts(u8, s32, s32, s32);
extern u8 g_BattleActorCommandIds[];
extern u16 g_BattleCommandRows[];
extern u8 *g_BattleGraphicsWork;
extern u8 g_BattlePrimStartIndex[];
extern u8 *g_BattleSpriteColumnWork;
// Partial view of the sprite column draw buffer g_BattleSpriteColumnWork points at:
// 0x50 bytes of prim per package in each list's area, then the per-list package counts
// and the prim index each list was built at. (battle/main/misc2.c has the full view.)
typedef struct {
    /* 0x0000 */ u8 unk0[0x5640];
    /* 0x5640 */ u8 commandRowArea[0x640]; // prims of the lists a command row's sprites go in
    /* 0x5C80 */ u8 statusArea[0xF0];      // prims of the list the status digits go in
    /* 0x5D70 */ u8 packageCount[0x13];    // packages each list holds
    /* 0x5D83 */ u8 primStart[0x13];       // prim index each list was built at
    /* 0x5D96 */ u8 unk5D96[0xE];
} BattleSpriteColumnBuffer; // Size: 0x5DA4
// the same object as g_BattleSpriteColumnWork, seen as its lists
extern BattleSpriteColumnBuffer *g_BattleSpriteColumns __asm__("g_BattleSpriteColumnWork");
extern u8 g_BattleSlotSpriteColumnIds[];
extern void BattleSetPrimGrey80BlendAdd(u8 *);
extern void BattleSetPrimGrey80BlendSub(u8 *);
extern s32 GetStringEntryFromBank(s32, s32);
extern void func_80076D58(u8 *, u8, u8);
extern void BattleSetPolyFT4RectH13(POLY_FT4 *, u16, u16, u8, u8, u8);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern s32 BattleDrawSpritePackage(s32, s32, s16, s16);
extern u8 g_BattleSlotTextIndex[];
extern u8 g_BattleValueDigitSpriteIds[];
extern u8 *g_BattleDigitImageBuffers[];
extern void *GetStringEntryFromBank1C(s32, s32);
extern void BattleParseNumberToDigits(s32);
extern void BattleLoadImageAndSync(RECT *, u_long *);
extern u8 g_BattleCommandCharIndex[];
extern u8 g_BattleActorCharIds[];
extern u8 g_BattleCommandStatusMasks[];
extern s32 BattleMaskHasStatusBit(s32, u8);
extern s32 g_BattleLerpStartX;
extern s32 g_BattleLerpStartY;
extern s32 g_BattleLerpTargetX;
extern s32 g_BattleLerpTargetY;
extern s32 g_BattleLerpStepX;
extern s32 g_BattleLerpStepY;
extern u8 g_BattleLerpDirX;
extern u8 g_BattleLerpDirY;
extern s32 g_BattleLerpStepsPerFrame;
extern s32 g_BattleLerpFracX;
extern s32 g_BattleLerpFracY;
extern u8 g_BattleLerpDone;
extern u8 GameRandomByteRange(s32, u8);
extern s32 BattleMaskHasSlotBit(s32, u8);
extern u8 g_BattleCommandCodes[];
extern u8 g_BattleCommandSlotIds[];
extern u8 g_BattleCommandStepTable[][3];
extern BattleCommandRow D_800CCD1C[];
extern BattleTableEntry g_BattleWorkBlock[];
extern void func_80087EDC(u8, u8);
extern void func_800881B8(s32, s32);
extern void BattleSetSlotRegistersFromActor(u8, u8);
extern s32 BattleScriptScanForOpcode62(u8);
// The three text buffers one command column renders its rows through: allocated per
// draw, handed to func_80086028 in pairs, freed at the end.
extern u_long *g_BattleSlotTextBuffers[BATTLE_COMMAND_TEXT_BUFFER_COUNT];
extern u8 g_BattleSlotConditions[];
extern void *BattleAllocTextBuffer(s32);
extern s32 func_80086C88(u8, s32, s32, u8, u_long **);
extern void HeapFree(void *);
extern s32 BattleUpdateFrame(void);

// 98.09% by diff_func, 1184 bytes against retail's 1196 (that score counts symbol-name differences too:
// the matching body reads 99.16). Two probes match:
// (1) do {} while (0) around the three statements of the character-hp knock-out (hp = 0; slot = i;
// mask |=): without it `i` and `pRow` get other registers. Lead: a KNOCK_OUT macro or inline function
// shared by both arms.
// (2) *(volatile u16 *)pRow in case 10's store: retail loads *pRow again after the compare, cc1 reuses
// it (12 bytes). Lead: something that may alias pRow between the two reads.
// Ruled out: (u16)/s16 reads of pRow, *pMeter or compound store, a do {} while (0) in the second arm too,
// storing the mask before slot.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80085618);
#else
void func_80085618(u8 arg0) {
    s32 i;
    s16 *pRow;
    u16 v;
    u32 u;
    u16 *pRows;
    u16 *pMeter;
    u8 *pRec;
    u8 *pSlot;
    u8 slot;
    s32 ofs;
    u8 *pIds;

    i = 0;
    ofs = arg0 * 0x48;
    pRows = g_BattleCommandRows;
    pRow = (s16 *)((u8 *)pRows + ofs);
    pMeter = &g_BattleSlotEntriesBase[0].unk90;
    pRec = (u8 *)pRows - 0x130;
    pSlot = (u8 *)pRows - 0x138;
    for (; i < BATTLE_ACTIVE_SLOT_COUNT; pRow++, pMeter += 0xB8, i++) {
        if (g_BattleSlotEnabledFlags[i] == 0) {
            continue;
        }
        if (g_BattleSlotEntriesBase[i].activeEffects[0].active & 0x8000) {
            g_BattleSlotFlag8000MaskWord[0] |= BattleSlotBitMask(i);
            continue;
        }
        pIds = g_BattleActorCommandIds + ofs;
        switch (pIds[i]) {
        case 0:
        case 5:
        case 7:
        case 8:
            if (pRec[i * 0x1C] == 0) {
                if (g_BattleSlotEntriesBase[i].hp - *pRow > 0) {
                    g_BattleSlotEntriesBase[i].hp = g_BattleSlotEntriesBase[i].hp - *pRow;
                } else {
                    g_BattleSlotEntriesBase[i].hp = 0;
                    slot = i;
                    *(u16 *)((u8 *)pRows + 0x900) |= BattleSlotBitMask(slot);
                    g_BattleSlotEntriesBase[i].activeEffects[0].active |= 0x8000;
                    if (i >= BATTLE_CHAR_SLOT_COUNT) {
                        BattleReleaseCharSlot(slot);
                    }
                }
            } else {
                if (g_BattleSlotEntriesBase[i].unkB8 - *(u16 *)pRow > 0) {
                    g_BattleSlotEntriesBase[i].unkB8 = g_BattleSlotEntriesBase[i].unkB8 - *(u16 *)pRow;
                } else {
                    g_BattleSlotEntriesBase[i].unkB8 = 0;
                    slot = i;
                    *(u16 *)((u8 *)pRows + 0x900) |= BattleSlotBitMask(slot);
                    g_BattleSlotEntriesBase[i].unkD4 |= 0x8000;
                    g_BattleSlotEntriesBase[i].activeEffects[0].active |= 0x8000;
                    if (i >= BATTLE_CHAR_SLOT_COUNT) {
                        BattleReleaseCharSlot(slot);
                    }
                }
            }
            break;
        case 2:
            if ((pRec[i * 0x1C] != 0) && (g_BattleSlotCurveRunning == 0)) {
                u = *(u16 *)pRow + g_BattleSlotEntriesBase[i].unkB8;
                *(u32 *)(pSlot + i * 0x170 + 0x8F3C) = u;
                if ((u32)g_BattleSlotEntriesBase[i].unkBC < u) {
                    g_BattleSlotEntriesBase[i].unkB8 = g_BattleSlotEntriesBase[i].unkBC;
                }
            } else {
                v = *(u16 *)(pSlot + i * 0x170 + 0x8E84) = *(u16 *)&g_BattleSlotEntriesBase[i].hp + *(u16 *)pRow;
                if (g_BattleSlotEntriesBase[i].maxHp < v) {
                    g_BattleSlotEntriesBase[i].hp = g_BattleSlotEntriesBase[i].maxHp;
                }
            }
            break;
        case 1:
        case 9:
            if (g_BattleSlotEntriesBase[i].unk4 - *pRow > 0) {
                g_BattleSlotEntriesBase[i].unk4 = g_BattleSlotEntriesBase[i].unk4 - *pRow;
            } else {
                g_BattleSlotEntriesBase[i].unk4 = 0;
            }
            continue;
        case 3:
            if ((pRec[i * 0x1C] == 0) || (g_BattleSlotCurveRunning != 0)) {
                v = *(u16 *)(pSlot + i * 0x170 + 0x8E88) = *(u16 *)&g_BattleSlotEntriesBase[i].unk4 + *(u16 *)pRow;
                if (g_BattleSlotEntriesBase[i].unk6 < v) {
                    g_BattleSlotEntriesBase[i].unk4 = g_BattleSlotEntriesBase[i].unk6;
                }
            }
            continue;
        case 10:
            if (*pMeter - *(u16 *)pRow > 0) {
                g_BattleSlotEntriesBase[i].unk90 = *pMeter - *(u16 *)pRow;
            } else {
                g_BattleSlotEntriesBase[i].unk90 = 0;
            }
            break;
        case 11:
            v = *(u16 *)(pSlot + i * 0x170 + 0x8F14) = *pMeter + *(u16 *)pRow;
            if (g_BattleSlotEntriesBase[i].unk92 < v) {
                g_BattleSlotEntriesBase[i].unk90 = g_BattleSlotEntriesBase[i].unk92;
            }
            break;
        default:
            continue;
        }
        (g_BattleCommandQueue + i)[0x2EB] = 1;
    }
}
#endif

void BattleResetActorStatDisplay(s32 arg0) {
    s32 i = 2;
    BattleSlotEffectFlags *pFlags;

    g_BattleSlotEntriesBase[(u8)arg0].hp = g_BattleSlotEntriesBase[(u8)arg0].maxHp;

    pFlags = &g_BattleSlotEntriesBase[(u8)arg0].activeEffects[1];
    for (; i >= 0; i -= 2) {
        pFlags->active = 0;
        pFlags--;
    }

    i = 4;
    pFlags = &g_BattleSlotEntriesBase[(u8)arg0].activeEffects[4];
    for (; i >= 0; i -= 2) {
        pFlags->active = 0;
        pFlags--;
    }
}

void BattleBeginActorStatAnimation(s32 arg0) {
    s32 buf[BATTLE_EFFECT_AMOUNT_COUNT];
    s32 i;
    u16 v;
    u8 *p;

    buf[0] = buf[1] = buf[2] = 0;
    if (BattleFillSlotEffectAmounts((u8)arg0, buf) != 0) {
        for (i = 0; i < BATTLE_EFFECT_AMOUNT_COUNT; i++) {
            if (buf[i] != 0) {
                g_BattleCommandQueue[0x2DA] = 0;
                BattleClearSlotCurveEntry();
                g_BattleActorCommandIds[(u8)arg0] = i + 8;
                v = buf[i];
                p = g_BattleCommandQueue;
                g_BattleCommandRows[(u8)arg0] = v;
                func_80085618(p[0x2DA]);
            }
        }
        BattleAttachActorAnimScripts((u8)arg0, buf[0], buf[1], buf[2]);
    }
}
void BattleBeginAction(s32 arg0, u16 arg1, u16 arg2) {
    u16 v = g_BattleStateFlags;

    g_BattleSlotFlag8000Mask = 0;
    g_BattleActionSlotMask = arg1;
    g_BattleActionStateFlags = v;
    BattleInitActiveSlotActions(arg2);
}
void BattleApplySlotCurveAndStep(u8 arg0) {
    u8 v = arg0;

    BattleApplySlotCurve(v);
    func_80085618(v);
    g_BattleDisplayState[0xAD] = 0;
}
void BattleBeginActorAction(u8 arg0, u16 arg1, u16 arg2) {
    u8 *p = g_BattleCommandQueue;
    u16 v = g_BattleStateFlags;
    u8 c;

    g_BattleSlotFlag8000Mask = 0;
    g_BattleActionActorSlot = arg0;
    c = p[0x2DC];
    g_BattleActionSlotMask = arg1;
    g_BattleActionParam = arg2;
    g_BattleActionStateFlags = v;
    g_BattleActionSlotIndex = c + 0xFF;
    BattleRunCurrentActionRow();
}
// The base's assignment has to sit inside the `0x9C8 +` sum: as a separate local
// gcc reassociates the constant onto the base register and the delay-slot addu
// comes out base-first (70.44%).
void BattleDrawCommandRowSprites(void) {
    s32 v;
    u8 *pWork;
    u8 *pWork2;
    u8 *pWork3;
    volatile u8 *pState;

    g_BattleDisplayState[0x7B] = 0;
    v = BattleDrawSpritePackage(g_BattleCommandQueue[0x2D4] + 0xF, (s32)((g_BattleDisplayState[0x7B] * 0x50) + (0x9C8 + (s32)(pWork = g_BattleGraphicsWork))), 0x2A, 0xD0);
    g_BattleDisplayState[0x7B] += v;
    v = BattleDrawSpritePackage(0x19, (s32)((g_BattleDisplayState[0x7B] * 0x50) + (0x9C8 + (s32)(pWork2 = g_BattleGraphicsWork))), 0x32, 0xD0);
    g_BattleDisplayState[0x7B] += v;
    v = BattleDrawSpritePackage(g_BattleCommandQueue[0x2D5] + 0xF, (s32)((g_BattleDisplayState[0x7B] * 0x50) + (0x9C8 + (s32)(pWork3 = g_BattleGraphicsWork))), 0x3A, 0xD0);
    g_BattleDisplayState[0x7B] += v;
    pState = g_BattleDisplayState;
    pState[0xA4] = g_BattlePrimStartIndex[0];
}
void BattleClearCommandSlots(void) {
    s32 i;

    for (i = 0; i < BATTLE_COMMAND_KEY_LENGTH; i++) {
        u8 *p = g_BattleCommandQueue + i;

        p[0x2CC] = BATTLE_COMMAND_NONE;
    }
    g_BattleCommandQueue[0x2D6] = 0;
}
/* PARKNOTE 99.30%, 372 bytes (= retail): the instruction stream is retail's except the
   register that holds the switch index. Retail copies the row counter into a
   CALLER-SAVED temp (`addu v1,a3` in the delay slot of `bnez matched`) and uses
   that temp for both `sltiu v0,v1,13` and `sll v0,v1,2`; every plain local we
   write is copy-propagated into a3 (368 bytes, 97.74%, one instruction short --
   that size can never link). Reusing `result` as the switch scrutinee does
   reproduce the copy and the 372-byte size (this body) but it is NOT the real
   source: it clobbers the return value so the default path returns i, and the
   copy lands in s0 because result crosses the jal. `matched = i; switch
   (matched)` puts the copy in v1 (retail's register) but gcc still folds the
   scrutinee back to a3 and drops the inner loop's per-iteration `j = 0` reset
   (98.92%, 372 bytes). So the open lever is one variable that is a distinct
   pseudo at the switch (a plain copy is coalesced) and is dead across the jal;
   a permuter run from the plain `switch (i)` body (base=326) found only the
   `result = i` edit (best=37).
   Also note the ladder: gcc 2.7.2 emits the 12 increment arms in source order
   with the fall-through arm first-listed, so cases 0..11 must be listed with
   `j++` and no break, case 12 holds the body.
   `i = 0` is assigned before `pSlots = pQueue` (retail's order: a3=0 then
   t1=a2); the second copy of the queue pointer is what produces `move t1,a2`
   in the preheader. The status-row index is `g_BattleWorkBlock[arg1].characterId`
   (retail relocs g_BattleSlotBank14TextRows, the same address with the +0x56 addend in the load
   displacement instead; the linked bytes are identical, verified with check_bin).
*/
// Walks the 13 command slots looking for the row whose 7-byte key matches the
// queue's; the arm ladder below counts the found row DOWN from 12 into j, which
// is why each case falls through into the next.
s32 BattleCheckCommandKeyStatusBit(u8 arg0, u8 arg1) {
    s32 i;
    s32 j;
    s32 result = 0;
    s32 matched;
    u8 *pQueue = g_BattleCommandQueue;
    u8 *pSlots;
    u8 *pRow;
    u8 *pKey;
    u8 *pEntry;

    if (pQueue[0x2D6] == 0) {
        goto done;
    }
    if (arg0 != 4) {
        goto done;
    }
    i = 0;
    pSlots = pQueue;
    for (; i < BATTLE_COMMAND_SLOT_COUNT; i++) {
        pRow = g_BattleCommandSlotRows[i];
        for (j = 0; j < BATTLE_COMMAND_KEY_LENGTH; j++) {
            pKey = pSlots + j;
            if (pKey[0x2CC] != pRow[j]) {
                matched = 0;
                break;
            }
            matched = 1;
        }
        j = 0;
        if (matched) {
            break;
        }
    }
    matched = i;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 2:
        j++;
    case 3:
        j++;
    case 4:
        j++;
    case 5:
        j++;
    case 6:
        j++;
    case 7:
        j++;
    case 8:
        j++;
    case 9:
        j++;
    case 10:
        j++;
    case 11:
        j++;
    case BATTLE_COMMAND_SLOT_COUNT - 1:
        pEntry = g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId];
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].commandMask,
                                        pEntry[0xC - j]) != 0) {
            result = 1;
        }
    }
done:
    return result;
}
s32 func_80086028(u8 arg0, s32 arg1, s32 arg2, u8 arg3, u32 **arg4, u8 arg5) {
    s32 y;
    s32 q;
    s32 r;
    s32 len;
    s32 rows;
    u16 x;
    u8 w;
    u32 yMasked;
    RECT rect;

    q = arg1 / 2;
    r = arg1 % 2;
    func_80076D58((u8 *)(s32)(arg1 * 0x50 + (0x5550 + (s32)g_BattleSpriteColumnWork)), r, 3);
    len = SystemRenderStringEntry((u8 *)GetStringEntryFromBank(g_BattleActorCharIds[arg0], arg3), *arg4, 0x1B, r);
    rect.x = q * 0x1E + 0x3C0;
    rect.y = 0x1A;
    rect.w = 0x1E;
    rect.h = 0xD;
    LoadImage(&rect, *arg4);
    rows = arg5 + 1;
    arg2 = arg2 + rows;
    y = arg2 * 0x10 + 0x50;
    y = y + arg1 * 4;
    yMasked = y & 0xFFFC;
    x = (0xC8 - arg1 * 0x10) & 0xFFF8;
    w = (q * 0x78) & 0xF8;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(s32)((arg1 * 2 + ((s32 *)g_BattlePrimStartIndex)[0]) * 0x28 + (0x5550 + (s32)g_BattleSpriteColumnWork)),
                  yMasked,
                  x,
                  w,
                  0x1A,
                  len);
    g_BattleSpriteColumnWork[0x5D80]++;
    arg1++;
    return arg1;
}

// 2488 bytes / 622 insns = retail's exact size and instruction count;
// tools/scripts/check_bin.sh battle prints OK, so every byte is retail's.
// objdiff reads 99.86 only through two folds it cannot do: the two jtbl_
// operands (.rodata + table-relative lw offset) and `lbu 86(at)` for the typed
// g_BattleWorkBlock[arg1] access (the original names g_BattleSlotBank14TextRows). The last
// displaced pair closed by writing `drawn = 1;` AFTER the func_80086028 call:
// written before it, sched1 hoists `li s7,1` to the head of the join block and
// the `move a1,s5` argument copy sinks below the arg1 * 0x170 chain (99.41).
void BattleDrawCommandSlotRows(u8 arg0, u8 arg1) {
    s32 i;
    s32 j;
    s32 matched;
    s32 o;
    s32 row;
    s32 drawn;
    u8 spriteId;
    u8 *pRow;
    u8 *pKey;

    row = 0;
    drawn = 0;
    // a byte-offset walk of the three pointers: retail's counter steps by 4 and stops at 12
    for (o = 0; o < BATTLE_COMMAND_TEXT_BUFFER_COUNT * 4; o += 4) {
        *(u_long **)((u8 *)g_BattleSlotTextBuffers + o) = BattleAllocTextBuffer(BATTLE_COMMAND_TEXT_BUFFER_SIZE);
    }
    (g_BattleCommandQueue + g_BattleCommandQueue[0x2D6])[0x2CC] = arg0 + 0xFC;
    g_BattleCommandQueue[0x2D6] = g_BattleCommandQueue[0x2D6] + 1;
    if (g_BattleCommandQueue[0x2E4] != 0) {
        (g_BattleCommandQueue + g_BattleCommandQueue[0x2D6])[0x2CB] = BATTLE_COMMAND_NONE;
    }
    for (i = 0; i < BATTLE_COMMAND_SLOT_COUNT; i++) {
        pRow = g_BattleCommandSlotRows[i];
        for (j = 0; j < BATTLE_COMMAND_KEY_LENGTH; j++) {
            pKey = g_BattleCommandQueue + j;
            if (pKey[0x2CC] != pRow[j]) {
                matched = 0;
                break;
            }
            matched = 1;
        }
        if (matched) {
            break;
        }
    }
    matched = i;
    if (g_BattleCommandQueue[0x2E4] != 0) {
        (g_BattleCommandQueue + g_BattleCommandQueue[0x2D6])[0x2CB] = arg0 + 0xFC;
    }
    g_BattleSpriteColumns->packageCount[0x11] = 0;
    g_BattleSpriteColumns->packageCount[0x10] = 0;
    for (i = 0; i < g_BattleCommandQueue[0x2D6]; i++) {
        switch ((g_BattleCommandQueue + i)[0x2CC]) {
        case 0:
            spriteId = 0x5D;
            break;
        case 2:
            spriteId = 0x5E;
            break;
        case 3:
            spriteId = 0x5F;
            break;
        }
        g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(spriteId,
                                    (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                          (s32)g_BattleSpriteColumns->commandRowArea),
                                    i * 0x10 + 0x50, 0xD0 - row * 0x10);
    }
    j = 0;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 2:
        j++;
    case 3:
        j++;
    case 4:
        j++;
    case 5:
        j++;
    case 6:
        j++;
    case 7:
        j++;
    case 8:
        j++;
    case 9:
        j++;
    case 10:
        j++;
    case 11:
        j++;
    case BATTLE_COMMAND_SLOT_COUNT - 1:
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].commandMask,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0xC - j]) != 0) {
            if (*(u16 *)((g_BattleCommandQueue - -(arg1 * 0x40)) + 0x20) == 0) {
                if (g_BattleCommandQueue[0x2E4] == 0) {
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(7,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowArea),
                                                i * 0x10 + 0x50, 0xD0 - row * 0x10);
                } else {
                    i -= 1;
                }
                row = func_80086028(arg1, row, i,
                                    g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0xC - j],
                                    &g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER], 0);
                drawn = 1;
            }
        }
        break;
    }
    if (g_BattleCommandQueue[0x2E4] != 0 && drawn != 0) {
        g_BattleSpriteColumns->primStart[0xD] = g_BattlePrimStartIndex[0];
        g_BattleCommandQueue[0x2DC] = g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0xC - j] + 8;
        g_BattleSpriteColumns->primStart[0xC] = g_BattlePrimStartIndex[0];
        g_BattleDisplayState[0xA8] = 1;
        BattleUpdateFrame();
        for (o = 0; o < BATTLE_COMMAND_TEXT_BUFFER_COUNT * 4; o += 4) {
            HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + o));
        }
        return;
    }
    j = 0;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 2:
        j++;
    case 3:
        j++;
    case 4:
        j++;
    case 5:
        j++;
    case 8:
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].commandMask,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0x13 - j]) != 0) {
            if (*(u16 *)((g_BattleCommandQueue - -(arg1 * 0x40)) + 0x1C) == 0) {
                if (*(u16 *)((g_BattleCommandQueue - -(arg1 * 0x40)) + 0x20) == 0) {
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(8,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowArea),
                                                i * 0x10 + 0x54, 0xD0 - row * 0x10);
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(7,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowArea),
                                                (i + 1) * 0x10 + 0x54, 0xD0 - row * 0x10);
                    row = func_80086028(arg1, row, i,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0x13 - j],
                                        &g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER], 1);
                }
            }
        }
        break;
    }
    j = 0;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 3:
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].commandMask,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0x16 - j]) != 0) {
            if (*(u16 *)((g_BattleCommandQueue - -(arg1 * 0x40)) + 0x1E) == 0) {
                if (*(u16 *)((g_BattleCommandQueue - -(arg1 * 0x40)) + 0x20) == 0) {
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(9,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowArea),
                                                i * 0x10 + 0x58, 0xD0 - row * 0x10);
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(7,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowArea),
                                                (i + 1) * 0x10 + 0x58, 0xD0 - row * 0x10);
                    func_80086028(arg1, row, i,
                                  g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0x16 - j],
                                  &g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER], 1);
                }
            }
        }
        break;
    }
    g_BattleSpriteColumns->primStart[0xD] = g_BattlePrimStartIndex[0];
    g_BattleSpriteColumns->primStart[0xC] = g_BattlePrimStartIndex[0];
    g_BattleDisplayState[0xA8] = 1;
    BattleUpdateFrame();
    for (o = 0; o < BATTLE_COMMAND_TEXT_BUFFER_COUNT * 4; o += 4) {
        HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + o));
    }
}

u8 BattleCheckActorCommandAvailable(s32 arg0, u8 arg1) {
    s32 ok = 1;
    s32 idx;

    idx = arg0 + (g_BattleCommandQueue[0x2CC] + 1) * 3;
    if (g_BattleCommandQueue[0x2D6] != 0) {
        if (g_BattleCommandCharIndex[0] == 4) {
            idx = arg0 + 0xC;
        }
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].gearCommandMask,
                               g_BattleCommandStatusMasks[idx & 0xFF]) != 0) {
            if (g_BattleCommandQueue[0x2CC] != BATTLE_COMMAND_NONE && g_BattleCommandCharIndex[0] != 4 && g_BattleCommandCharIndex[0] < g_BattleCommandQueue[0x2CC] + 1) {
                ok = 0;
            }
        } else {
            ok = 0;
        }
    }
    return ok;
}
/* 87.15%, 784 bytes (= retail). Structure and instruction multiset are retail's:
   same call set and order, 0x78 frame, the same ten saved registers, `count`
   spilled to 0x48 and the incoming stack parameter arg4 kept in s6.
   Two measured levers, both worth several points and both real source: the first
   two parameters are `u8` (declaring arg0 s32 is 80.99%, arg3 s32 84.69% - retail
   masks each once, in place, and reuses the masked value, which only happens when
   the parameter itself is narrow).
   The header rect must be its own `RECT rect;` beside `RECT rects[4]`: with a single
   `RECT rects[5]` and rects[count + 1] indexing gcc CSEs the array base with the
   LoadImage argument, hoists it above the first call, spills it and rematerialises
   arg4 (796 bytes, 81.88%); splitting the declaration frees the register that keeps
   arg4 in s6. `arg3` needs the (u8) spelling at its second use
   (g_BattlePrimStartIndex + arg3 * 2) or gcc masks twice and s4/s5 swap.
   Residual, all measured:
   1. Two register pairs are swapped: retail has arg1 in s7 and the
      g_BattleValueDigitSpriteIds base in fp, this build the other way round.
   2. The digit loop. Retail reloads `count` from 0x48 and re-forms both bases every
      iteration (`addiu a0,sp,0x20`, `addiu v0,sp,0x18`, `sll`, two `addu`, stores at
      8/0xA/0xC/0xE off the rect base); this build keeps a bumped pointer in s0 and
      stores at 0/2/4/6. That pointer costs the register retail keeps
      `g_BattleValueDigitSpriteIds + 4` in, so the loop bound here is re-formed with
      lui/addiu each iteration, and x lands in s1 instead of s0.
   3. `g_BattleDigitImageBuffers[id]` comes out la + addu + lw where retail has the
      lui $at / addu $at / lw %lo form (the array-extern and cast spellings were
      measured dead in round 311; misc16_r2's BattleBuildCommandGridText reports the same form).
   Permuter from this body: 1548 iterations base=3486 best=2661 (found u8 arg0),
   1251 iterations base=2466 best=1991 (found u8 arg3).
   ROUND 313, the residual is now ONE register choice, and it is a swap of which
   loop invariant gcc hoists: retail keeps the loop BOUND in $s1 (`addiu s1,fp,4`
   in the BattleParseNumberToDigits delay slot, `slt v0,fp,s1`) and re-forms the
   rect base inside the loop (`addiu v0,sp,0x18` + `addu`), while this build keeps
   a bumped rect pointer in $s0 (`addiu s0,s0,8`, stores at 0/2/4/6, the callee's
   argument passed from it) and rematerialises the bound with lui/addiu every
   iteration. Same three loop registers (ids base, x, one more), chosen differently.
   Measured this round, all worse than the 784-byte body above: one `RECT rects[5]`
   with `rects[0]` as the header and `rects[count + 1]` for the digits (796, 81.88 -
   gcc keeps `&rects[0]` live across the four calls and spills it into the 0x48 slot,
   which then promotes count into $s6 and makes the index `(count + 1) * 8`); the same
   array with the four stores written as `*(s16 *)((u8 *)rects + count * 8 + k)` (800,
   80.14); a `RECT *pRect = &rects[count]` local for the stores with `&rects[count]` at
   the call (788, 84.40 - gcc still strength-reduces, and pRect costs the register s1);
   `volatile s32 count` (852, 70.82 - the reloads come back but so does a 68-byte body).
   cc1_probe on a self-contained replica of the loop shows the same hoisting on a
   nearly empty function, so this is loop.c's move_movables preferring the 2-use base
   over the 1-use bound, not a register limit: no source spelling found that makes it
   hoist the bound instead.
   ROUND 328: the real residual is that loop.c creates a strength-reduced BIV for
   `rects[count]` (5 uses in the taken path) and that BIV's base takes the register
   retail spends on `g_BattleValueDigitSpriteIds + 4`; retail has no BIV at all, it
   re-forms `&rects[0]` and `&rect` from $sp every iteration (one `addiu` each) and
   keeps only the ids pointer, x and the bound. Measured this round, all at retail's
   784 bytes and all still IV-ing: a source pointer walk (add `u8 *pDigit` /
   `u8 *pDigitEnd` locals and `for (pDigit = ids; pDigit < pDigitEnd; pDigit++)`)
   makes gcc duplicate the exit test (`sltu`+`beqz` guard on top of the rotated loop)
   and keep the element pointer, 79.19%; `volatile RECT rects[4]` keeps the IV too and
   loses retail's store order, 85.47%; writing the four stores in retail's own order
   (w, x, y, h instead of x, y, w, h) changes nothing, 87.15 - gcc reorders them to
   x, 6, 0, 0xD in both spellings where retail emits 6, x, 0, 0xD. Presets screened:
   gcc-2.7.2-cdk 79.01, -G0 87.15, gcc-2.6.0 91.87 (PRESET_260 reported; the unit
   cannot switch - 2.6.0 drops BattleResetActorStatDisplay to 99.19,
   BattleCheckCommandKeyStatusBit to 99.78 and BattleInitSlotRowsForActor to 99.44).
   ROUND 400: un-parked and re-measured unchanged (87.15%, 784 bytes, 196 insns =
   retail's). m2c_draft decodes the digit loop to the same shape this body has (an
   ids pointer walked to g_BattleValueDigitSpriteIds + 4, the four stores sharing one
   count*8 off the rect base), so there is no structural port left: the residual is
   the BIV/mirror, not a body.
   ROUND 426: un-parked and re-measured unchanged, 87.15% / 784 bytes / 196 insns
   (retail 784 / 196), so byte and instruction counts are already exact. Read whole,
   the diff is ONE shift: retail has s7 = arg1 and s8 = the g_BattleValueDigitSpriteIds
   cursor with its bound (ids + 4) in s1; this body has s8 = arg1 and s7 = the cursor
   with the bound rematerialised (lui/addiu) every iteration and s1 holding the loop's
   exit test. Everything else that differs follows from that: this body keeps the
   strength-reduced rects[count] base in s0 and bumps it by 8, retail has no BIV and
   re-forms sp+24+count*8 each iteration, so the saved-register order is a symptom of
   the BIV rather than a second bug. Nothing new was tried this round.
   ROUND 597 (redo lane, re-measured 87.15 / 784 / 196 = retail's size first, three
   new bodies, all worse):
   - `RECT rects[5]` with the header at rects[0] and the digits at rects[count + 1] -
     the spelling retail's own store base implies (its stores sit at 8/0xA/0xC/0xE off
     sp+0x18+count*8, i.e. &rects[1]) - still 81.88 / 796 / 199: `&rects[0]` spills to
     0x48 (retail's count slot) and count promotes into s6.
   - goto-latch digit loop (`if (i < 4) { digit: ...; i++; if (i < 4) goto digit; }`,
     no NOTE_INSN_LOOP_BEG): 84.04 / 772 / 193. It does give retail's $at form at both
     g_BattleDigitImageBuffers sites and at the ids load, but with nothing hoisted count
     loses its 0x48 home (frame 0x70 against retail's 0x78) and the cursor/bound go too.
   - named byte offset (`s32 rectOfs = count * 8;` then `*(s16 *)((u8 *)rects +
     rectOfs + k)` at the four stores and `(RECT *)((u8 *)rects + rectOfs)` at the
     call, the round-575 straight-line lever): 80.17 / 800 / 200 - four separate
     `addiu v0,sp,0x1E; addu v0,v0,a1` per iteration instead of one shared base, so the
     lever does NOT transfer to a stack array indexed by a live giv. */
// ROUND 637 redo lane: un-parked and re-measured 87.15% / 784 bytes / 196 insns (retail 784 / 196,
//    so size and count are already exact); no new body. m2c_draft's decode is the same structure as this
//    body (ids pointer walked to +4, the four stores sharing count*8 off the rect base), so there is no
//    fresh port to try, and the two spellings the note above did not have - the digit loop as an explicit
//    pDigit/pDigitEnd walk (79.19) and the single RECT rects[5] / rects[count+1] array (81.88) - are
//    already measured dead here. The residual is still (1) the strength-reduced rects[count] base, which
//    costs the register retail keeps the ids bound (fp+4) in, and (2) the s7/fp swap that follows from it.
// ROUND 662 redo lane: re-measured the body below at 87.15% / 784 bytes / 196 insns (retail
//    784 / 196 - size and instruction count already exact). Three more spellings measured, all worse,
//    and one compiler screen; no new best.
//    THE RESIDUAL, named: retail hoists the digit loop's BOUND (s1 = g_BattleValueDigitSpriteIds + 4,
//    `addiu s1,s8,4` computed once before the loop, compared every iteration with `slt v0,s8,s1`) into
//    a callee-saved register, and does NOT strength-reduce the rect store base - it re-forms
//    `lw t0,count / sll v1,t0,3 / addiu v0,sp,24 / addu v1,v1,v0` each iteration. This body is the
//    mirror image: the rect base IS strength-reduced (s0 += 8) and the bound is REMATERIALISED per
//    iteration (`lui t0,%hi / addiu t0,t0,4`). Both compile to exactly 9 callee-saved registers, so the
//    allocator is choosing which of the two gets the 9th: retail gives it to the bound, this body to the
//    rect base. Every spelling that removes the rect BIV makes gcc spend the freed register on
//    something else instead (count promoted out of its 0x48 home, the g_BattleDigitImageBuffers base
//    hoisted into s4) and drops the score by 6-8 points. The s7/fp swap (retail arg1=s7, ids cursor=fp;
//    here arg1=s8/fp, ids cursor=s7) is downstream of that: the pre-loop code is instruction-identical
//    modulo those two names.
//    Measured dead this round (each was a full un-park + diff):
//    - explicit pDigit/pDigitEnd pointer walk, rects[count] stores: 79.19% / 784 / 196, frame 112 vs
//      retail 120. Reproduces round 597's number exactly and shows WHY it cannot work: a source-level
//      pointer loop makes gcc emit `sltu` (unsigned pointer compare) where retail has the SIGNED
//      `slt` of an int index, it promotes count into a register (retail keeps it at 0x48) and hoists
//      the digit-buffer base into s4 (retail reaches it through $at). Retail s8 is gcc's OWN BIV for
//      `g_BattleValueDigitSpriteIds[i]`, so retail's source is the indexed loop, not a pointer walk.
//    - back to the indexed loop, the `rects[5]`/`rects[count + 1]` array: 81.88 (round 597, re-read,
//      not retried), `s32 rectOfs = count * 8` byte offset: 80.17 (round 597, not retried).
//    PRESET SCREEN, do not repeat: this function scores 91.87% under gcc-2.6.0-psx (vs 87.15 here), so
//    the shape is an optimizer difference (2.6.0 does not strength-reduce the conditionally-incremented
//    index). The unit CANNOT switch: under 2.6.0 the matched neighbours drop (BattleResetActorStatDisplay
//    99.19, BattleClearCommandSlots 99.33) and under 2.7.2-cdk BattleResetActorStatDisplay drops to
//    71.76. Report PRESET_260 only; no unit change is justified by a 91.87 non-match.
// ROUND 671 lane: re-measured the body below at 87.15% / 784 bytes / 196 insns (retail 784 / 196 - size
//    and instruction count exact). Three more spellings measured, all worse; no new best. What they prove:
//    - the SINGLE-ARRAY spelling (RECT rects[BATTLE_VALUE_DIGIT_COUNT + 1], header at rects[0] passed to
//      LoadImage by ARRAY DECAY, digits at rects[count + 1]) re-confirms round 597's 81.88% / 796 / 199:
//      cc1 CSEs the array address across the LoadImage call and the loop and SPILLS it to 0x48 (retail's
//      count slot), then promotes count into s6. The same number comes out with "&rects[0]" as the argument,
//      so the spill is not the argument's spelling. Note the frame cannot settle this shape either way:
//      rect at 0x18 + rects[4] at 0x20 and one rects[5] at 0x18 both end at 0x40 (the arg2 spill).
//    - NEW, and the closest of the three: with the same 5-rect array but the digit rect taken as a POINTER
//      LOCAL inside the if (RECT *pRect = &rects[count + 1]; pRect->x = x; ...) the store base comes out
//      "addiu a0,sp,24" + "addu a0,a0,s1" - retail's sp+0x18 ANCHOR at last - with the four stores at disp
//      0/2/4/6 instead of retail's 8/0xA/0xC/0xE. 86.68% / 788 bytes / 197 insns. The giv is (count + 1) * 8
//      ("li s1,0x8" in the preheader, "addiu s1,s1,8" in the if), i.e. the +1 lands in the ACCUMULATOR
//      instead of the displacement, and the loop BOUND is still rematerialised every iteration. So all three
//      spellings of the rect access (subscript, named byte offset, pointer local) get the
//      conditional-increment BIV and the free callee-saved register goes to it, never to the bound - that
//      is the tie, now measured from three different constructs rather than assumed.
//    - a named loop-bound local (s32 digitCount = BATTLE_VALUE_DIGIT_COUNT; for (i = 0; i < digitCount; i++))
//      is BYTE-IDENTICAL to the literal (784 / 196 / 87.15): cc1 folds it, so the bound cannot be made a
//      non-constant value from the source.
//    Nothing else new: the s7/fp mirror and the "lui at / addu at,at,v0 / lw a1,lo(at)" form at
//    g_BattleDigitImageBuffers are downstream of the missing bound register (with the rect BIV in a
//    callee-saved register there is no spare register at the id load). Do not re-brief without a mechanism
//    for making cc1 skip the rect biv; the preset screen is dead already (gcc-2.6.0 91.87 and the unit
//    cannot switch).
// ROUND 683 lane: 87.15 -> 91.41% / 784 bytes / 196 insns (= retail's exact .size; the old body was
//    also 784/196, so the size was never the problem). THE RECT BIV IS GONE.
//    What closed it: the digit scan written as a GOTO back edge (no NOTE_INSN_LOOP_BEG, so loop.c
//    never strength-reduces rects[count] into a callee-saved accumulator) plus the ids walk and its
//    bound as SOURCE pointer locals (pDigit/pDigitEnd), which buys back everything loop.c provided -
//    `addiu s1,s8,4` in the preheader and the walked cursor s8 both come out exactly; the one thing
//    it cannot buy is retail's signed `slt v0,s8,s1` (a source pointer compare is `sltu`).
//    The loop now reproduces retail exactly at: the per-iteration `$at` form at
//    g_BattleDigitImageBuffers, count reloaded from 0x48 every iteration, `addiu t0,t0,1` with
//    `sw t0,72(sp)` in the jal delay slot, and - with the digit rects declared as members of the
//    BattleValueDigitRects struct below (header RECT at 0x0, digits at 0x8, frame still 0x78) -
//    retail's STORE addressing: anchor `addiu a1,sp,24` (= &header) + giv count*8, four stores at
//    disp 8/0xA/0xC/0xE.
//    Residual (26 differing lines), named:
//    1. gcc folds the digit rect's +8 into the CALL's base (`addiu a0,a0,8; addu a0,a1,a0`) where
//       retail folds it into the ARRAY base (`addiu a0,sp,32` in the beq delay slot, then
//       `addu a0,a0,v1`).
//    2. `sltu` where retail has `slt` - retail's loop IS loop.c-derived, so a goto spelling cannot
//       produce it.
//    3. the pre-loop block's scheduling (`andi s1,s1,0xff` / `lw t0,64(sp)` / `lui s0` order, and
//       retail's `lw v1,0(s0)` last).
//    The OTHER spelling measured this round: the same goto loop with the old declarations
//    (`RECT rect; RECT rects[4]`) gets residual 1 RIGHT (`addiu a0,sp,32` in the delay slot, matching)
//    but then gcc collapses both anchors onto sp+0x20, the store disp becomes 0..6 and the body is
//    one instruction SHORT: 93.52% / 780 / 195. So both halves of retail's two-base split are
//    reachable, just not in one compile - retail's source had two bases 8 apart.
//    Dead, do not retry: the rects[5] / rects[count+1] single array with this goto loop
//    (91.36% / 788 / 197 - the +1 goes into the GIV as (count+1)*8, two instructions over), and
//    `rects.digits + count` as the call argument (byte-identical to the subscript).
// The rects func_80086C88 hands to LoadImage and BattleLoadImageAndSync for the value
// digits: the sprite header it copies at 0x0 and one rect per blitted digit at 0x8.
typedef struct {
    /* 0x0 */ RECT header;
    /* 0x8 */ RECT digits[BATTLE_VALUE_DIGIT_COUNT];
} BattleValueDigitRects; // Size: 0x28

// PARKED 97.41%, 784 bytes / 196 insns (retail 784 / 196), no probe. Only the digit rect block
// differs: retail keeps two anchors (stores at sp+0x18 + count*8 + 8, BattleLoadImageAndSync
// argument at sp+0x20 + count*8). Lead: a single do/while (0) around four rects.digits[count]
// member stores in place of setRECT gives 98.46. A for loop instead of the goto loop scores 81-88.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80086C88);
#else
s32 func_80086C88(u8 arg0, s32 arg1, s32 arg2, u8 arg3, u_long **arg4) {
    BattleValueDigitRects rects;
    s32 count;
    s32 q;
    s32 r;
    s32 quad;
    s32 ofs;
    s32 x;
    s32 len;
    s32 y;
    u32 yMasked;
    u16 xArg;
    s32 y2;
    u32 y2Masked;
    u16 xArg2;
    u8 *pDigit;
    u8 *pDigitEnd;

    count = 0;
    q = arg1 / 2;
    r = arg1 % 2;
    quad = arg1 * 4;
    ofs = arg1 * 0x50;
    func_80076D58((u8 *)(s32)(ofs + (0x5550 + (s32)g_BattleSpriteColumnWork)), r, 3);
    len = SystemRenderStringEntry(
        (u8 *)GetStringEntryFromBank1C(g_BattleSlotTextIndex[(u8)arg0 * 0x170],
                                       g_BattleCommandStatusMasks[(u8)arg3]),
        *arg4, 0x1B, r);
    rects.header.x = q * 0x1E + 0x3C0;
    rects.header.y = 0x1A;
    rects.header.w = 0x1E;
    rects.header.h = 0xD;
    LoadImage(&rects.header, *arg4);
    y = quad + (arg2 + 1) * 0x10;
    y = y + 0x86;
    yMasked = y & 0xFFFE;
    xArg = (0xC8 - arg1 * 0x10) & 0xFFF8;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(s32)((arg1 * 2  + ((s32 *)g_BattlePrimStartIndex)[0]) * 0x28 +
                                              (0x5550 + (s32)g_BattleSpriteColumnWork)),
                            yMasked, xArg, (q * 0x78) & 0xF8, 0x1A, len & 0xFF);
    func_80076D58((u8 *)(s32)(ofs + (0x5C80 + (s32)g_BattleSpriteColumnWork)), 0, 3);
    BattleParseNumberToDigits(*(u16 *)((u8 *)g_BattlePrimStartIndex + (u8)arg3 * 2 + 0x60D8));
    x = arg1 * 8 + 0x3DE;
    pDigit = g_BattleValueDigitSpriteIds;
    pDigitEnd = g_BattleValueDigitSpriteIds + BATTLE_VALUE_DIGIT_COUNT;
digit:
    if (*pDigit != BATTLE_VALUE_DIGIT_NONE) {
        setRECT(&rects.digits[count], x, 0, 6, 0xD);
        x += 2;
        BattleLoadImageAndSync(&rects.header + count + 1, g_BattleDigitImageBuffers[*pDigit]);
        count++;
    }
    pDigit++;
    if ((s32)pDigit < (s32)pDigitEnd) goto digit;
    y2 = arg1 * 4 + (arg2 + 1) * 0x10;
    y2 = y2 + 0xEA;
    y2Masked = y2 & 0xFFFE;
    xArg2 = (0xC8 - arg1 * 0x10) & 0xFFF8;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(s32)((arg1 * 2  + ((s32 *)g_BattlePrimStartIndex)[0]) * 0x28 +
                                              (0x5C80 + (s32)g_BattleSpriteColumnWork)),
                            y2Masked, xArg2, (arg1 * 0x20 + 0x78) & 0xF8, 0, (count * 8) & 0xFF);
    g_BattleSpriteColumnWork[0x5D80]++;
    g_BattleSpriteColumnWork[0x5D82]++;
    arg1++;
    return arg1;
}
#endif

// g_BattleCommandQueue as func_80086F98 reads it: a 0x40-byte row per slot, then the pick state.
typedef struct {
    u8 unk0[0x1C];
    u16 costs[3];
    u8 unk22[0x1A];
    u8 target;
    u8 unk3D[3];
} BattleQueueRow; // Size: 0x40

typedef struct {
    BattleQueueRow rows[11];
    u8 unk2C0[0xC];
    u8 keys[10];
    u8 numKeys;
    u8 unk2D7[5];
    u8 step;
    u8 unk2DD[7];
    u8 isRepeat;
    u8 unk2E5[2];
    u8 unk2E7;
} BattleQueueView;

// PARKED 99.40%, 2128 bytes / 532 insns (retail 2120 / 530), no probe (the queue is a typed view,
// which replaces the '- -' offsets). Two empty delay slots retail fills: 'i = 0' under the 'beqz'
// on isRepeat (ours sinks it to the loop entry test), and 'result = 1' under the merged 'jal
// func_80086C88' (ours schedules it at the head of the arm). Ruled out: i = 0 as its own statement
// before the column resets, before the isRepeat test or before the text-buffer loop; result = 1
// after the calls.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80086F98);
#else
s32 func_80086F98(u8 arg0, u8 arg1) {
    s32 i;
    u8 maskIdx;
    u8 spriteId;
    s32 o;
    s32 row;
    s32 result;
    u8 idx;
    s32 off;
    s32 v;

    idx = (arg0 + 1) * 3;
    row = 0;
    result = 0;
    off = ((BattleQueueView *)g_BattleCommandQueue)->rows[arg1].target * 0x170;
    if ((*(u8 *)(off + (u32)g_BattleSlotConditions) & 0x80) == 0 && g_BattleCommandCharIndex[0] != 4) {
        ((BattleQueueView *)g_BattleCommandQueue)->step = g_BattleCommandStatusMasks[arg0];
        return 1;
    }
    if ((g_BattleCommandCharIndex[0] != 0 && g_BattleCommandCharIndex[0] - 1 >= arg0) ||
        ((BattleQueueView *)g_BattleCommandQueue)->unk2E7 != 0) {
        for (o = 0; o < 12; o += 4) {
            *(u_long **)((u8 *)g_BattleSlotTextBuffers + o) = BattleAllocTextBuffer(0x1E);
        }
        ((BattleQueueView *)g_BattleCommandQueue)->keys[((BattleQueueView *)g_BattleCommandQueue)->numKeys] = arg0;
        ((BattleQueueView *)g_BattleCommandQueue)->numKeys = ((BattleQueueView *)g_BattleCommandQueue)->numKeys + 1;
        if (((BattleQueueView *)g_BattleCommandQueue)->isRepeat != 0) {
            ((BattleQueueView *)g_BattleCommandQueue)->keys[((BattleQueueView *)g_BattleCommandQueue)->numKeys - 1] = BATTLE_COMMAND_NONE;
            ((BattleQueueView *)g_BattleCommandQueue)->keys[((BattleQueueView *)g_BattleCommandQueue)->numKeys - 1] = arg0;
            idx = arg0 + (((BattleQueueView *)g_BattleCommandQueue)->keys[0] + 1) * 3;
        }
        g_BattleSpriteColumnWork[0x5D81] = 0;
        g_BattleSpriteColumnWork[0x5D80] = 0;
        g_BattleSpriteColumnWork[0x5D82] = 0;
        for (i = 0; i < ((BattleQueueView *)g_BattleCommandQueue)->numKeys; i++) {
            if (((BattleQueueView *)g_BattleCommandQueue)->keys[i] == BATTLE_COMMAND_NONE) {
                continue;
            }
            switch (((BattleQueueView *)g_BattleCommandQueue)->keys[i]) {
            case 0:
                spriteId = 0x5E;
                break;
            case 1:
                spriteId = 0x5F;
                break;
            case 2:
                spriteId = 0x5D;
                break;
            }
            v = BattleDrawSpritePackage(spriteId,
                                        (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                             (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                        i * 0x10 + 0x80, 0xD0 - row * 0x10);
            g_BattleSpriteColumnWork[0x5D81] += v;
        }
        if (g_BattleCommandCharIndex[0] == 4) {
            idx = arg0 + 0xC;
            if ((arg0 & 0xFF) == BATTLE_COMMAND_NONE) {
                idx = 0xC;
            }
        }
        maskIdx = idx;
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].gearCommandMask,
                                        g_BattleCommandStatusMasks[maskIdx]) != 0) {
            if (((BattleQueueView *)g_BattleCommandQueue)->isRepeat == 0) {
                result = 1;
                if (((BattleQueueView *)g_BattleCommandQueue)->rows[arg1].costs[0] == 0) {
                    v = BattleDrawSpritePackage(8,
                                                (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                                     (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                                i * 0x10 + 0x80, 0xD0 - row * 0x10);
                    g_BattleSpriteColumnWork[0x5D81] += v;
                    row = func_80086C88(arg1, row, i - 1, maskIdx,
                                        &g_BattleSlotTextBuffers[row / 2]);
                }
            } else {
                result = 1;
                row = func_80086C88(arg1, row, i - 1, maskIdx,
                                    &g_BattleSlotTextBuffers[row / 2]);
            }
        }
        if (((BattleQueueView *)g_BattleCommandQueue)->isRepeat != 0 && result != 0) {
            result = 0;
            if (((BattleQueueView *)g_BattleCommandQueue)->keys[0] == BATTLE_COMMAND_NONE) {
                idx = arg0 + 0xC;
            }
            g_BattleSpriteColumnWork[0x5D90] = g_BattlePrimStartIndex[0];
            ((BattleQueueView *)g_BattleCommandQueue)->step = g_BattleCommandStatusMasks[idx];
            g_BattleSpriteColumnWork[0x5D8F] = g_BattlePrimStartIndex[0];
            g_BattleSpriteColumnWork[0x5D91] = g_BattlePrimStartIndex[0];
            g_BattleDisplayState[0xA8] = 1;
            BattleUpdateFrame();
            for (o = 0; o < 12; o += 4) {
                HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + o));
            }
            return result;
        }
        ((BattleQueueView *)g_BattleCommandQueue)->step = arg0;
        if (g_BattleCommandCharIndex[0] != 4) {
            maskIdx = (arg0 + 1) * 3 + 1;
        } else {
            maskIdx = 0xD;
        }
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].gearCommandMask,
                                        g_BattleCommandStatusMasks[maskIdx]) != 0 &&
            ((BattleQueueView *)g_BattleCommandQueue)->rows[arg1].costs[1] == 0) {
            v = BattleDrawSpritePackage(9,
                                        (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                             (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                        i * 0x10 + 0x84, 0xD0 - row * 0x10);
            result = 1;
            g_BattleSpriteColumnWork[0x5D81] += v;
            row = func_80086C88(arg1, row, i, maskIdx, &g_BattleSlotTextBuffers[row / 2]);
        }
        if (g_BattleCommandCharIndex[0] != 4) {
            maskIdx = (arg0 + 1) * 3 + 2;
        } else {
            maskIdx = 0xE;
        }
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].gearCommandMask,
                                        g_BattleCommandStatusMasks[maskIdx]) != 0 &&
            ((BattleQueueView *)g_BattleCommandQueue)->rows[arg1].costs[2] == 0) {
            v = BattleDrawSpritePackage(7,
                                        (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                             (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                        i * 0x10 + 0x88, 0xD0 - row * 0x10);
            result = 1;
            g_BattleSpriteColumnWork[0x5D81] += v;
            func_80086C88(arg1, row, i, maskIdx, &g_BattleSlotTextBuffers[row / 2]);
        }
        g_BattleSpriteColumnWork[0x5D90] = g_BattlePrimStartIndex[0];
        g_BattleSpriteColumnWork[0x5D8F] = g_BattlePrimStartIndex[0];
        g_BattleSpriteColumnWork[0x5D91] = g_BattlePrimStartIndex[0];
        g_BattleDisplayState[0xA8] = 1;
        BattleUpdateFrame();
        for (o = 0; o < 12; o += 4) {
            HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + o));
        }
    } else {
        ((BattleQueueView *)g_BattleCommandQueue)->step = arg0;
        result = 1;
    }
    return result;
}
#endif

// One point of the movement path in D_800C48EC.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
    /* 0x4 */ u8 isLast;
    /* 0x5 */ u8 pad5;
} BattlePathPoint; // Size: 0x6

// One of the 0x1C-byte per-slot records at g_BattleSlotRecords.
typedef struct {
    /* 0x00 */ u8 tag;
    /* 0x01 */ u8 spot;
    /* 0x02 */ u8 unk2[8];
    /* 0x0A */ u16 x;
    /* 0x0C */ u16 z;
    /* 0x0E */ u8 unkE[0xE];
} BattleSlotPlace; // Size: 0x1C

typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 z;
    /* 0x04 */ u8 unk4[0x1C];
} BattleSpot; // Size: 0x20

// Where a tag's slot stands, on the party side and on the enemy side.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
    /* 0x4 */ u16 enemyX;
    /* 0x6 */ u16 enemyZ;
} BattleSlotHome; // Size: 0x8

// g_BattleCharSlotUsage, one record per (tag + side offset).
typedef struct {
    /* 0x0 */ u8 users;
    /* 0x1 */ u8 spots; // mask of taken spots
    /* 0x2 */ u8 unk2[2];
} BattleCharSlot; // Size: 0x4

extern BattleCharSlot g_BattleCharSlots[] __asm__("g_BattleCharSlotUsage");

typedef struct {
    /* 0x000 */ BattleSpot spots[8];
    /* 0x100 */ BattleSlotHome home[8]; // indexed by tag
    /* 0x140 */ u8 paths[8][8][8]; // [from tag][to tag][step], 0xFF ends a path
} BattleSlotLayout;

extern BattlePathPoint D_800C48EC[];
extern BattleSlotPlace g_BattleSlotPlaces[] __asm__("g_BattleSlotRecords");

static inline u8 *BattleSlotPath(u8 a, u8 b) {
    return g_BattleSlotParamTable + a * 0x40 + b * 8 + 0x140;
}

// PARKED 89.99%, 448 bytes / 112 insns (retail 456 / 114), no volatile. Typed per-slot records and
// path points give retail's reloads of the two tags. Missing: retail loads the path byte twice
// ('lbu v1,0(a0)' for the 0xFF test, 'lbu v0,0(a0); nop' for '& 7'), cc1 reuses the first load.
// Ruled out: 3D array member, pointer sum spellings, bitfield step, do/while(0) around the three
// stores.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_800877E0);
#else
s32 func_800877E0(s32 arg0, s32 arg1) {
    BattleSlotLayout *pLayout;
    s32 i;
    u8 from;
    u8 to;
    u8 *pStep;
    s32 res;

    res = 0;
    for (i = 0; i < 9; i++) {
        D_800C48EC[i].x = 0xFFFF;
        D_800C48EC[i].z = 0xFFFF;
    }
    from = arg0;
    to = arg1;
    D_800C48EC[0].x = g_BattleSlotPlaces[from].x;
    D_800C48EC[0].z = g_BattleSlotPlaces[from].z;
    D_800C48EC[0].isLast = 0;
    for (i = 1; i < 8; i++) {
        pLayout = (BattleSlotLayout *)g_BattleSlotParamTable;
        pStep = &BattleSlotPath(g_BattleSlotPlaces[from].tag, g_BattleSlotPlaces[to].tag)[i];
        if (*pStep == 0xFF) {
            break;
        }
        D_800C48EC[i].x = pLayout->spots[*pStep & 7].x;
        D_800C48EC[i].z = pLayout->spots[BattleSlotPath(g_BattleSlotPlaces[from].tag, g_BattleSlotPlaces[to].tag)[i] & 7].z;
        D_800C48EC[i].isLast = BattleSlotPath(g_BattleSlotPlaces[from].tag, g_BattleSlotPlaces[to].tag)[i] & 0x80;
    }
    if (g_BattleActorCharIds[from] == 4) {
        res = 1;
    }
    return res;
}
#endif
















void BattleInitSlotRowsForActor(s32 arg0, s32 arg1) {
    s32 i;

    for (i = 0; i < BATTLE_COMMAND_RECORD_COUNT; i++) {
        g_BattleCommandRecords[i].command = BATTLE_COMMAND_NONE;
        g_BattleCommandRecords[i].actorSlot = arg0;
        g_BattleCommandRecords[i].slotMask = BattleSlotBitMask(arg1);
    }
}

void BattleSetupActorSlotDisplay(u8 arg0) {
    s32 idx;
    s32 r;

    BattleDrawCommandRowSprites();
    idx = arg0 * 0x40;
    BattleInitSlotRowsForActor(arg0, (g_BattleCommandQueue + idx)[0x3C]);
    g_BattleSoundEnabled = 0;
    r = func_800877E0(arg0, (g_BattleCommandQueue + idx)[0x3C]);
    BattleInitActorSlotAnimation(r, arg0, (g_BattleCommandQueue + idx)[0x3C], BattleFindMinValueOtherSlot(arg0));
    g_BattleSoundEnabled = 1;
    g_BattleSlotDisplayInitialized = 0;
}
/* 99.96%, 1004 bytes / 251 insns (= retail); `check_bin.sh battle` prints OK, so the
   linked bytes are identical. The only objdiff row left is the spelling of the
   g_BattleCommandRecords store: the typed `[idx].param` folds the +0x24 addend into the
   instruction (`sh $v0,36($at)` off %hi(g_BattleCommandRecords)) where retail relocs
   g_BattleCommandSlotMasks with displacement 0; both link to the same word, and the
   `extern u8 g_BattleCommandSlotMasks[]` spelling costs a queue-pointer reload
   (1016 bytes, 96.89), so the typed one stays.
   Round 427 closed the three register mirrors with two levers:
   - the negated offset (`g_BattleCommandQueue - -(slot * 0x40))[0x3C]`) at the two
     first-block sites and at D_800CCD1C; it is what makes cc1 put the loaded queue in
     $v0 and the scaled slot in $v1, base first (99.60 -> 99.68 -> 99.76 -> 99.80).
   - `u16 step;` (not s32) for the `>= 8` arm's step byte; its own variable, so the arm
     no longer shares a pseudo with the BattleScriptScanForOpcode62 result, and u16 is
     what makes gcc keep it in $a1 and mask in place (99.80 -> 99.96). Found by the
     permuter (base=130 best=10).
   Load-bearing (each measured at 1004 bytes): the u8 parameters; `s32 commandNo;`
   holding `arg1 & 0xFF`; the five later queue reads as an EMBEDDED ASSIGNMENT
   `(pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C]`; `(u16)BattleMaskHasStatusBit`;
   `*(u8 *)&g_BattleActionParam`; `BattleSlotBitMask` returning s32;
   `count = *(volatile u8 *)&g_BattleCommandQueue[0x2DA]`; the two record stores as
   plain u8 arrays `g_BattleCommandSlotIds[... * 0x48]`.
   Dead spellings: `*(g_BattleCommandQueue + i + K)`, `(s32)g_BattleCommandQueue[0x2DC] < 8`,
   the non-volatile step read (1000 bytes), `*arg0`-style base locals, the embedded
   assignment at D_800CCD1C (97.37), `charId`/`commandNo` locals at the arm (identical),
   gcc-2.6.0 (99.96 identical) and gcc-2.7.2-cdk (compile-failed). */
s32 BattleAdvanceCommandStep(u8 arg0, u8 arg1) {
    u8 *pQueueRow;
    u8 slot;
    u8 count;
    s32 commandNo;
    s32 stepNo;
    u16 step; // u16, not s32: keeps the step byte in $a1 and masks it in place
    u8 rawStep;
    s32 done;

    done = 0;
    if (g_BattleSlotDisplayInitialized == 0) {
        if (g_BattleSlotFlags[(u8)arg0 * BATTLE_SLOT_FLAGS_STRIDE] == 0) {
            if (g_BattleActorCharIds[(u8)arg0] != 4) {
                // The negated offset is what makes retail's addu put the queue base first.
                func_80087EDC((u8)arg0, (g_BattleCommandQueue - -((u8)arg0 * 0x40))[0x3C]);
            }
        } else {
            func_800881B8((u8)arg0, (g_BattleCommandQueue - -((u8)arg0 * 0x40))[0x3C]);
        }
        g_BattleSlotDisplayInitialized = 1;
    }
    BattleClearSlotCurveEntry();
    if (g_BattleSlotFlags[(u8)arg0 * BATTLE_SLOT_FLAGS_STRIDE] == 0) {
        if (g_BattleCommandQueue[0x2DC] < BATTLE_COMMAND_STEP_MAX) {
            commandNo = arg1 & 0xFF;
            g_BattleCommandQueue[0x2DC] = g_BattleCommandStepTable[g_BattleCommandQueue[0x2DC]][commandNo];
        } else {
            rawStep = *(volatile u8 *)&g_BattleCommandQueue[0x2DC];
            step = rawStep - BATTLE_COMMAND_STEP_MAX;
            if ((u16)BattleMaskHasStatusBit(
                           *(u16 *)((u8 *)&g_GameState + 0x16C0 + g_BattleActorCharIds[(u8)arg0] * 0x20),
                           step) != 0) {
                done = 1;
            } else {
                g_BattleCommandQueue[0x2DC] = BATTLE_COMMAND_STEP_MAX - 1;
            }
        }
    } else {
        g_BattleCommandQueue[0x2DC] = g_BattleCommandQueue[0x2DC] + 1;
    }
    slot = (u8)arg0;
    // Same negated offset: retail's addu is base-first at this site too.
    if (D_800CCD1C[(g_BattleCommandQueue - -(slot * 0x40))[0x3C]].flags & BATTLE_COMMAND_ROW_FLAG_QUEUED) {
        g_BattleCommandCodes[g_BattleCommandQueue[0x2DA] * sizeof(BattleCommandRecord)] = arg0;
        g_BattleCommandSlotIds[g_BattleCommandQueue[0x2DA] * sizeof(BattleCommandRecord)] = BATTLE_COMMAND_ID_SLOT;
        g_BattleCommandRecords[g_BattleCommandQueue[0x2DA]].param =
            BattleSlotBitMask((pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C]);
        g_BattleCommandQueue[0x2DA] = g_BattleCommandQueue[0x2DA] + 1;
    }
    BattleBeginActorAction(slot, (u16)BattleSlotBitMask((pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C]),
                           g_BattleCommandQueue[0x2DC] - 1);
    count = *(volatile u8 *)&g_BattleCommandQueue[0x2DA];
    g_BattleCommandCodes[g_BattleCommandQueue[0x2DA] * sizeof(BattleCommandRecord)] = arg0;
    g_BattleCommandRecords[g_BattleCommandQueue[0x2DA]].slotMask = g_BattleActionSlotMask;
    g_BattleCommandSlotIds[g_BattleCommandQueue[0x2DA] * sizeof(BattleCommandRecord)] = *(u8 *)&g_BattleActionParam;
    g_BattleCommandQueue[0x2DA] = g_BattleCommandQueue[0x2DA] + 1;
    BattleSetSlotRegistersFromActor(slot, (pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C]);
    if ((pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C] >= BATTLE_CHAR_SLOT_COUNT) {
        stepNo = (u8)BattleScriptScanForOpcode62((pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C]);
        if (stepNo != 0) {
            done = 1;
        }
    }
    BattleApplySlotCurveAndStep(count);
    return done;
}
// The record byte at the head of one character-slot record. The inlined copy is what
// keeps each of the two compare loads a single use of the table address.
static inline u8 BattleSlotRecordByte(u8 slot) {
    return g_BattleSlotRecords[slot * BATTLE_ACTOR_SLOT_STRIDE];
}
// Byte offset of one character-slot record. The inlined copy keeps each site's
// offset in its own RTL tree so the two never share a callee-saved register.
static inline s32 SlotRecordOffset(s32 slot) {
    return (u8)slot * BATTLE_ACTOR_SLOT_STRIDE;
}

// PARKED 98.88%, 732 bytes / 183 insns (retail 732 / 183), no probe. Two residuals: retail keeps
// the record offset in s1 and i in s2 (ours swapped), and the sel ladder is 'beqz v0,L; move
// a0,zero; move a0,v1' (ours bnez). Lead: a do/while (0) around the two position stores of the
// party arm gives s1/s2 (99.62), so the offset needs more references / a deeper loop; maybe a store
// macro. Typed struct fields lose retail's reload of spot before the tag store (cse sees constant
// offsets as disjoint): the original indexes separate arrays.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80087EDC);
#else
static inline u8 SlotPageOffset(u8 target, u8 page) {
    if (target < 3) {
        return page;
    }
    return 0;
}
void func_80087EDC(u8 arg0, u8 arg1) {
    s32 ofs;
    u8 sel;
    s32 i;
    u8 rec;

    if (g_BattleSlotRecords[SlotRecordOffset(arg0)] == g_BattleSlotRecords[SlotRecordOffset(arg1)]) {
        return;
    }
    sel = SlotPageOffset(arg1, (arg0 >= 3) * 8);
    ofs = arg1 * 0x1C;
    if (g_BattleCharSlotUsage[(g_BattleSlotRecords[ofs] + sel) << 2] >= 4) {
        return;
    }
    BattleReleaseCharSlot(arg0);
    g_BattleCharSlotUsage[(g_BattleSlotRecords[ofs] + sel) << 2]++;
    for (i = 0; i < 4; i++) {
        if ((u16)BattleMaskHasSlotBit(D_800D301D[(g_BattleSlotRecords[ofs] + sel) << 2], i) == 0) {
            break;
        }
    }
    rec = g_BattleSlotRecords[ofs];
    ofs = arg0 * 0x1C;
    D_800C3EB5[ofs] = i;
    g_BattleSlotRecords[ofs] = rec;
    D_800D301D[(g_BattleSlotRecords[ofs] + sel) << 2] |= BattleSlotBitMask(D_800C3EB5[ofs]);
    if (arg0 < 3) {
        *(u16 *)(g_BattleSlotPositions + ofs) = *(u16 *)(g_BattleSlotParamTable + (g_BattleSlotRecords[ofs] * 0x20 + D_800C3EB5[ofs] * 4) + 4);
        *(u16 *)(D_800C3EC0 + ofs) = *(u16 *)(g_BattleSlotParamTable + (g_BattleSlotRecords[ofs] * 0x20 + D_800C3EB5[ofs] * 4) + 6);
    } else {
        *(u16 *)(g_BattleSlotPositions + ofs) = *(u16 *)(g_BattleSlotParamTable + (g_BattleSlotRecords[ofs] * 0x20 + D_800C3EB5[ofs] * 4) + 0x10);
        *(u16 *)(D_800C3EC0 + ofs) = *(u16 *)(g_BattleSlotParamTable + (g_BattleSlotRecords[ofs] * 0x20 + D_800C3EB5[ofs] * 4) + 0x12);
    }
}
#endif

// PARKED 88.8%, 500 bytes / 125 insns (retail 500 / 125), no probe. Typed slot, character-slot and
// layout views give retail's size. Residual: retail stores 'users' before it reloads the tag for
// 'spots' (ours hoists the reload above the store), and the ladder's second test is in v1 (ours
// v0). A do/while (0) between the two stores fixes the order.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_800881B8);
#else
void func_800881B8(s32 arg0, s32 arg1) {
    u8 sel;
    u8 slot;
    u8 other;
    u8 to;

    slot = arg0;
    other = arg1;
    if (g_BattleSlotPlaces[slot].tag == g_BattleSlotPlaces[other].tag) {
        return;
    }
    if (other < 3) {
        sel = 0x18;
        if (slot < 3) {
            sel = 0x10;
        }
    } else {
        sel = 0x10;
    }
    if (g_BattleCharSlots[g_BattleSlotPlaces[other].tag + sel].users != 0) {
        return;
    }
    BattleReleaseCharSlot(slot);
    g_BattleSlotPlaces[slot].tag = g_BattleSlotPlaces[other].tag;
    g_BattleSlotPlaces[slot].spot = 0;
    g_BattleCharSlots[g_BattleSlotPlaces[slot].tag + sel].users = 1;
    g_BattleCharSlots[g_BattleSlotPlaces[slot].tag + sel].spots = 1;
    if (slot < 3) {
        g_BattleSlotPlaces[slot].x = ((BattleSlotLayout *)g_BattleSlotParamTable)->home[g_BattleSlotPlaces[slot].tag].x;
        g_BattleSlotPlaces[slot].z = ((BattleSlotLayout *)g_BattleSlotParamTable)->home[g_BattleSlotPlaces[slot].tag].z;
    } else {
        g_BattleSlotPlaces[slot].x = ((BattleSlotLayout *)g_BattleSlotParamTable)->home[g_BattleSlotPlaces[slot].tag].enemyX;
        g_BattleSlotPlaces[slot].z = ((BattleSlotLayout *)g_BattleSlotParamTable)->home[g_BattleSlotPlaces[slot].tag].enemyZ;
    }
}
#endif


void BattleReleaseCharSlot(u8 arg0) {
    s32 ofs;
    u8 sel;
    u8 invMask;

    sel = (arg0 >= BATTLE_CHAR_SLOT_COUNT) * 8;
    if (g_BattleSlotFlags[arg0 * BATTLE_SLOT_FLAGS_STRIDE] != 0) {
        sel |= 0x10;
    }
    ofs = arg0 * BATTLE_ACTOR_SLOT_STRIDE;
    g_BattleCharSlotUsage[(g_BattleSlotRecords[ofs] + sel) << 2]--;
    /* The do/while keeps gcc from hoisting the mask argument above the store. */
    do {
        invMask = BattleSlotBitMaskInverted(D_800C3EB5[ofs]);
    } while (0);
    D_800D301D[(g_BattleSlotRecords[ofs] + sel) << 2] &= invMask;
}

/* The body below reproduces retail's TRAMPOLINE, which plain spellings miss: the
   skip path is `j .Lstore` with `addu a2,v1` in its delay slot, placed BEFORE the
   find loop, and the loop's break branches back into it (cross-jumping of
   `sel = rec` from the else arm with `sel = i` from the break). It needs `sel` as
   a SEPARATE variable from `rec` that is NOT initialised before the if: on the
   loop-exhausted path the original leaves it undefined (retail's `sb $a2` there
   reads the same unset register), so this is the one body shape that matches - a
   well-defined `rec = i; break;` spelling has no second assignment for cse to
   merge and puts the loop straight after the test. */
void BattleAllocCharSlot(u8 arg0) {
    u8 rec;
    u8 sel;
    s32 i;
    s32 ofs;
    s32 stride;

    rec = g_BattleSlotRecords[(u8)arg0 * BATTLE_ACTOR_SLOT_STRIDE];
    if (g_BattleCharSlotUsage[(rec + 0x10) << 2] == 0) {
        sel = rec;
    } else {
        for (i = 0; i < 8; i++) {
            if (g_BattleCharSlotUsage[(i + 0x10) << 2] == 0) {
                sel = i;
                break;
            }
        }
    }
    ofs = (u8)arg0 * BATTLE_ACTOR_SLOT_STRIDE;
    g_BattleSlotRecords[ofs] = sel;
    D_800C3EB5[ofs] = 0;
    D_800D301D[(g_BattleSlotRecords[ofs] + 0x10) << 2] = 1;
    // retail runs the two usage chains one at a time; the empty loop notes keep
    // gcc's scheduler from hoisting the next record reload above the previous store
    do {
    } while (0);
    g_BattleCharSlotUsage[(g_BattleSlotRecords[ofs] + 0x10) << 2] = 1;
    // the param table holds one 8-byte row per character slot
    stride = 8;
    *(u16 *)(g_BattleSlotPositions + ofs) = *(u16 *)(g_BattleSlotParamTable + g_BattleSlotRecords[ofs] * stride + 0x100);
    *(u16 *)(D_800C3EC0 + ofs) = *(u16 *)(g_BattleSlotParamTable + g_BattleSlotRecords[ofs] * stride + 0x102);
}


u8 BattleIsCharSlot18InUse(u8 arg0) {
    return g_BattleCharSlotUsage[(g_BattleSlotRecords[arg0 * BATTLE_ACTOR_SLOT_STRIDE] + 0x18) << 2];
}
// Draws the two sprite-column halves of the slot display: two package draws per half
// followed by the blend pass over the prims each one appended. pPrimStart keeps the
// prim counter's address in a register across the middle draw, as retail does.
void BattleDrawSlotSpriteColumns(void) {
    s32 i;
    u8 *pPrimStart;

    for (i = 0; i < 2; i++) {
        g_BattleSpriteColumnWork[0x5D74] += BattleDrawSpritePackage(g_BattleSlotSpriteColumnIds[i], (s32)(g_BattleSpriteColumnWork[0x5D74] * 0x50 + (0x1720 + (s32)g_BattleSpriteColumnWork)), 0xA0, 0x64);
    }
    pPrimStart = g_BattlePrimStartIndex;
    g_BattleSpriteColumnWork[0x5D83] = *pPrimStart;
    g_BattleSpriteColumnWork[0x5D70] = BattleDrawSpritePackage(0xA8, (s32)(g_BattleSpriteColumnWork[0x5D70] * 0x50 + (s32)g_BattleSpriteColumnWork), 0xA0, 0x64);
    g_BattleSpriteColumnWork[0x5D92] = *pPrimStart;
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D74]; i++) {
        BattleSetPrimGrey80BlendAdd((u8 *)((i * 2 + g_BattleSpriteColumnWork[0x5D83]) * 0x28 + (0x1720 + (s32)g_BattleSpriteColumnWork)));
    }
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D70]; i++) {
        BattleSetPrimGrey80BlendAdd((u8 *)((i * 2 + g_BattleSpriteColumnWork[0x5D92]) * 0x28 + (s32)g_BattleSpriteColumnWork));
    }
    for (i = 2; i < 4; i++) {
        g_BattleSpriteColumnWork[0x5D7E] += BattleDrawSpritePackage(g_BattleSlotSpriteColumnIds[i], (s32)(g_BattleSpriteColumnWork[0x5D7E] * 0x50 + (0x2530 + (s32)g_BattleSpriteColumnWork)), 0xA0, 0x64);
    }
    g_BattleSpriteColumnWork[0x5D8D] = g_BattlePrimStartIndex[0];
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D7E]; i++) {
        BattleSetPrimGrey80BlendSub((u8 *)((i * 2 + g_BattleSpriteColumnWork[0x5D8D]) * 0x28 + (0x2530 + (s32)g_BattleSpriteColumnWork)));
    }
}
void BattleSetupLinearMove(s32 arg0, s32 arg1, s32 arg2, s32 arg3) {
    s32 dx;
    s32 dy;

    g_BattleLerpStartX = arg0;
    g_BattleLerpStartY = arg1;
    g_BattleLerpTargetX = arg2;
    g_BattleLerpTargetY = arg3;
    if (arg2 == arg0 || arg3 == arg1) {
        return;
    }
    if (arg2 < arg0) {
        dx = arg0 - arg2;
        g_BattleLerpDirX = 1;
    } else {
        dx = arg2 - arg0;
        g_BattleLerpDirX = 0;
    }
    if (arg3 < arg1) {
        dy = arg1 - arg3;
        g_BattleLerpDirY = 1;
    } else {
        dy = arg3 - arg1;
        g_BattleLerpDirY = 0;
    }
    if (dy <= dx) {
        g_BattleLerpStepX = 0x100;
        g_BattleLerpStepY = (dy << 8) / dx;
    } else {
        g_BattleLerpStepY = 0x100;
        g_BattleLerpStepX = (dx << 8) / dy;
    }
    g_BattleLerpFracX = 0;
    g_BattleLerpFracY = 0;
    g_BattleLerpStepsPerFrame = GameRandomByteRange(1, BATTLE_LERP_STEPS_PER_FRAME_MAX);
    g_BattleLerpDone = 0;
}
