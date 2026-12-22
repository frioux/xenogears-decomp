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
    /* 0x000 */ u16 hp;
    /* 0x002 */ u16 maxHp;
    /* 0x004 */ u16 unk4;
    /* 0x006 */ u16 unk6;
    /* 0x008 */ u8 unk8[0x28];
    /* 0x030 */ BattleSlotEffectFlags activeEffects[5];
    /* 0x044 */ u8 unk44[0x4C];
    /* 0x090 */ u16 unk90;
    /* 0x092 */ u16 unk92;
    /* 0x094 */ u8 unk94[0x24];
    /* 0x0B8 */ u32 gearHp;
    /* 0x0BC */ u32 gearMaxHp;
    /* 0x0C0 */ u8 unkC0[0x14];
    /* 0x0D4 */ u16 unkD4;
    /* 0x0D6 */ u8 unkD6[0x9A];
} BattleSlotStatEntry; // Size: 0x170

extern BattleCommandRecord g_BattleCommandRecords[];
extern BattleSlotStatEntry g_BattleSlotEntriesBase[];
extern u8 g_BattleSoundEnabled;
extern u8 g_BattleSlotDisplayInitialized;
extern u8 g_BattleSlotFlags[];

extern void BattleApplySlotCurve(u8);
extern void func_80085618(u8);
extern void BattleInitActiveSlotActions(u16);
extern u8 BattleRunCurrentActionRow(void);
extern s32 BattleSlotBitMask(u8);
extern void BattleDrawCommandRowSprites(void);
extern s32 func_800877E0(u8, u8);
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
extern u_long *g_BattleDigitImageBuffers[];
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
extern void func_800881B8(u8, u8);
extern void BattleSetSlotRegistersFromActor(u8, u8);
extern s32 BattleScriptScanForOpcode62(u8);
// g_BattleCommandQueue as this unit reads it: a 0x40-byte row per slot, then the pick state.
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
    u8 unk2D7[3];
    u8 numRecords; // rows of g_BattleCommandRecords filled so far
    u8 unk2DB;
    u8 step;
    u8 unk2DD[7];
    u8 isRepeat;
    u8 unk2E5[2];
    u8 unk2E7;
    u8 unk2E8[3];
    u8 statChanged[BATTLE_ACTIVE_SLOT_COUNT]; // set for a slot whose hp or gauge func_80085618 changed
} BattleQueueView;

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
    /* 0x02 */ u8 unk2[2];
    /* 0x04 */ u8 isGear; // the slot's hp is the gear's (BattleSlotStatEntry.gearHp)
    /* 0x05 */ u8 unk5[5];
    /* 0x0A */ u16 x;
    /* 0x0C */ u16 z;
    /* 0x0E */ u8 unkE[0xE];
} BattleSlotPlace; // Size: 0x1C

typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
} BattlePoint; // Size: 0x4

// One tag's area: its path point, then the places its party and its enemy slots stand on.
typedef struct {
    /* 0x00 */ BattlePoint center;
    /* 0x04 */ BattlePoint party[3];
    /* 0x10 */ BattlePoint enemy[4];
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

// The paths that start from one tag: the tags they pass through, 0xFF ends a path.
typedef struct {
    u8 steps[8][8]; // [to tag][step]
} BattlePathSteps; // Size: 0x40

typedef struct {
    /* 0x000 */ BattleSpot spots[8];
    /* 0x100 */ BattleSlotHome home[8]; // indexed by tag
    /* 0x140 */ BattlePathSteps paths[8]; // indexed by the tag a path starts from
} BattleSlotLayout;

// What one queued command does to each slot: the amounts, and the kind of each amount.
typedef struct {
    /* 0x00 */ u16 amounts[12];
    /* 0x18 */ u8 kinds[11];
    /* 0x23 */ u8 unk23[0x25];
} BattleCommandEffect; // Size: 0x48

// The battle state block that starts at g_BattleStateWork. Its members have symbols of their own
// (named on the right), but the original reaches them through the one object: stores to one member
// force a reload of the others, and the effect rows are the base the slot entries are addressed from.
typedef struct {
    /* 0x0000 */ u8 *pStateWork;
    /* 0x0004 */ BattleSlotPlace places[BATTLE_ACTIVE_SLOT_COUNT]; // g_BattleSlotRecords
    /* 0x0138 */ BattleCommandEffect effects[BATTLE_COMMAND_RECORD_COUNT]; // g_BattleCommandRows
    /* 0x0A38 */ u16 deadSlotMask; // g_BattleSlotFlag8000Mask
    /* 0x0A3A */ u8 unkA3A[2];
    /* 0x0A3C */ BattlePathPoint path[9]; // D_800C48EC
    /* 0x0A72 */ u8 unkA72[0x8412];
    /* 0x8E84 */ BattleSlotStatEntry entries[BATTLE_ACTIVE_SLOT_COUNT]; // g_BattleSlotEntriesBase
} BattleStateBlock;

extern BattleStateBlock g_BattleState __asm__("g_BattleStateWork");
extern BattleSlotPlace g_BattleSlotPlaces[] __asm__("g_BattleSlotRecords");
extern BattleSlotLayout *g_BattleSlotLayout __asm__("g_BattleSlotParamTable");

// The three text buffers one command column renders its rows through: allocated per
// draw, handed to func_80086028 in pairs, freed at the end.
extern u_long *g_BattleSlotTextBuffers[BATTLE_COMMAND_TEXT_BUFFER_COUNT];
extern u8 g_BattleSlotConditions[];
extern void *BattleAllocTextBuffer(s32);
extern s32 func_80086C88(u8, s32, s32, u8, u_long **);
extern void HeapFree(void *);
extern s32 BattleUpdateFrame(void);

// Applies the amounts of queued command `row` to every slot: damage and healing of hp (the gear's when
// the slot is in one), of the entry's +4/+6 pair and of its +0x90/+0x92 pair. A slot whose hp runs out
// gets flag 0x8000 and its bit in the dead mask; a slot that already has the flag only gets the bit.
// PARKED only for the unit's compiler preset. This body is byte-exact under gcc 2.6.3 (preset XenoLibrary;
// try_flags.sh --gcc gcc-2.6.3-psx); under the current 2.7.2 it scores 95.77%, 1204 bytes against 1196:
// cc1 keeps a separate store for the gear hp subtraction and reads the amount once in case 10.
// Un-park when battle/main/misc13 moves to 2.6.3.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80085618);
#else
void func_80085618(u8 row) {
    s32 i;
    u8 slot;

    for (i = 0; i < BATTLE_ACTIVE_SLOT_COUNT; i++) {
        if (g_BattleSlotEnabledFlags[i] == 0) {
            continue;
        }
        if (g_BattleState.entries[i].activeEffects[0].active & 0x8000) {
            g_BattleState.deadSlotMask |= BattleSlotBitMask(i);
            continue;
        }
        switch (g_BattleState.effects[row].kinds[i]) {
        case 0:
        case 5:
        case 7:
        case 8:
            if (g_BattleState.places[i].isGear == 0) {
                if ((s16)g_BattleState.entries[i].hp - (s16)g_BattleState.effects[row].amounts[i] > 0) {
                    g_BattleState.entries[i].hp -= g_BattleState.effects[row].amounts[i];
                } else {
                    g_BattleState.entries[i].hp = 0;
                    slot = i;
                    g_BattleState.deadSlotMask |= BattleSlotBitMask(slot);
                    g_BattleState.entries[i].activeEffects[0].active |= 0x8000;
                    if (i >= BATTLE_CHAR_SLOT_COUNT) {
                        BattleReleaseCharSlot(slot);
                    }
                }
            } else {
                if ((s32)(g_BattleState.entries[i].gearHp - g_BattleState.effects[row].amounts[i]) > 0) {
                    g_BattleState.entries[i].gearHp -= g_BattleState.effects[row].amounts[i];
                } else {
                    g_BattleState.entries[i].gearHp = 0;
                    slot = i;
                    g_BattleState.deadSlotMask |= BattleSlotBitMask(slot);
                    g_BattleState.entries[i].unkD4 |= 0x8000;
                    g_BattleState.entries[i].activeEffects[0].active |= 0x8000;
                    if (i >= BATTLE_CHAR_SLOT_COUNT) {
                        BattleReleaseCharSlot(slot);
                    }
                }
            }
            ((BattleQueueView *)g_BattleCommandQueue)->statChanged[i] = 1;
            break;
        case 2:
            if (g_BattleState.places[i].isGear != 0 && g_BattleSlotCurveRunning == 0) {
                if ((g_BattleState.entries[i].gearHp += g_BattleState.effects[row].amounts[i]) > g_BattleState.entries[i].gearMaxHp) {
                    g_BattleState.entries[i].gearHp = g_BattleState.entries[i].gearMaxHp;
                }
            } else {
                if ((g_BattleState.entries[i].hp += g_BattleState.effects[row].amounts[i]) > g_BattleState.entries[i].maxHp) {
                    g_BattleState.entries[i].hp = g_BattleState.entries[i].maxHp;
                }
            }
            ((BattleQueueView *)g_BattleCommandQueue)->statChanged[i] = 1;
            break;
        case 1:
        case 9:
            if ((s16)g_BattleState.entries[i].unk4 - (s16)g_BattleState.effects[row].amounts[i] > 0) {
                g_BattleState.entries[i].unk4 -= g_BattleState.effects[row].amounts[i];
            } else {
                g_BattleState.entries[i].unk4 = 0;
            }
            break;
        case 3:
            if (g_BattleState.places[i].isGear == 0 || g_BattleSlotCurveRunning != 0) {
                if ((g_BattleState.entries[i].unk4 += g_BattleState.effects[row].amounts[i]) > g_BattleState.entries[i].unk6) {
                    g_BattleState.entries[i].unk4 = g_BattleState.entries[i].unk6;
                }
            }
            break;
        case 10:
            if (g_BattleState.entries[i].unk90 - g_BattleState.effects[row].amounts[i] > 0) {
                g_BattleState.entries[i].unk90 -= g_BattleState.effects[row].amounts[i];
            } else {
                g_BattleState.entries[i].unk90 = 0;
            }
            ((BattleQueueView *)g_BattleCommandQueue)->statChanged[i] = 1;
            break;
        case 11:
            if ((g_BattleState.entries[i].unk90 += g_BattleState.effects[row].amounts[i]) > g_BattleState.entries[i].unk92) {
                g_BattleState.entries[i].unk90 = g_BattleState.entries[i].unk92;
            }
            ((BattleQueueView *)g_BattleCommandQueue)->statChanged[i] = 1;
            break;
        }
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

void BattleBeginActorStatAnimation(u8 arg0) {
    s32 buf[BATTLE_EFFECT_AMOUNT_COUNT];
    s32 i;
    u16 v;
    u8 *p;

    buf[0] = buf[1] = buf[2] = 0;
    if (BattleFillSlotEffectAmounts(arg0, buf) != 0) {
        for (i = 0; i < BATTLE_EFFECT_AMOUNT_COUNT; i++) {
            if (buf[i] != 0) {
                g_BattleCommandQueue[0x2DA] = 0;
                BattleClearSlotCurveEntry();
                g_BattleActorCommandIds[arg0] = i + 8;
                v = buf[i];
                p = g_BattleCommandQueue;
                g_BattleCommandRows[arg0] = v;
                func_80085618(p[0x2DA]);
            }
        }
        BattleAttachActorAnimScripts(arg0, buf[0], buf[1], buf[2]);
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
        ((BattleQueueView *)g_BattleCommandQueue)->keys[i] = BATTLE_COMMAND_NONE;
    }
    ((BattleQueueView *)g_BattleCommandQueue)->numKeys = 0;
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
            if (((BattleQueueView *)g_BattleCommandQueue)->keys[j] != pRow[j]) {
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
            if (((BattleQueueView *)g_BattleCommandQueue)->rows[arg1].costs[2] == 0) {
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
            if (((BattleQueueView *)g_BattleCommandQueue)->rows[arg1].costs[0] == 0) {
                if (((BattleQueueView *)g_BattleCommandQueue)->rows[arg1].costs[2] == 0) {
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
            if (((BattleQueueView *)g_BattleCommandQueue)->rows[arg1].costs[1] == 0) {
                if (((BattleQueueView *)g_BattleCommandQueue)->rows[arg1].costs[2] == 0) {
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
// PARKED only for the unit's compiler preset. This body is byte-exact under gcc 2.6.3 (preset XenoLibrary;
// try_flags.sh --gcc gcc-2.6.3-psx); under the current 2.7.2 it scores 91.11%, 776 bytes against 784:
// cc1 reduces the digit rect address and hoists differently in the digit loop.
// Un-park when battle/main/misc13 moves to 2.6.3.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80086C88);
#else
s32 func_80086C88(u8 arg0, s32 arg1, s32 arg2, u8 arg3, u_long **arg4) {
    RECT rect;
    RECT digitRects[BATTLE_VALUE_DIGIT_COUNT];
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
    s32 i;
    u_long **ppImage;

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
    rect.x = q * 0x1E + 0x3C0;
    rect.y = 0x1A;
    rect.w = 0x1E;
    rect.h = 0xD;
    LoadImage(&rect, *arg4);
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
    for (i = 0; i < BATTLE_VALUE_DIGIT_COUNT; i++) {
        if (g_BattleValueDigitSpriteIds[i] != BATTLE_VALUE_DIGIT_NONE) {
            setRECT(&digitRects[count], x + count * 2, 0, 6, 0xD);
            ppImage = &g_BattleDigitImageBuffers[g_BattleValueDigitSpriteIds[i]];
            BattleLoadImageAndSync(&digitRects[count], *ppImage);
            count++;
        }
    }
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

// PARKED only for the unit's compiler preset. This body is byte-exact under gcc 2.6.3 (preset XenoLibrary;
// try_flags.sh --gcc gcc-2.6.3-psx); under the current 2.7.2 it scores 99.70%, 2124 bytes against 2120:
// cc1 leaves the delay slot after 'beqz' on isRepeat empty and puts 'i = 0' at the loop entry.
// Un-park when battle/main/misc13 moves to 2.6.3.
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
            if (arg0 == BATTLE_COMMAND_NONE) {
                idx = 0xC;
            } else {
                idx = arg0 + 0xC;
            }
        }
        maskIdx = idx;
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].gearCommandMask,
                                        g_BattleCommandStatusMasks[maskIdx]) != 0) {
            if (((BattleQueueView *)g_BattleCommandQueue)->isRepeat == 0) {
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
                row = func_80086C88(arg1, row, i - 1, maskIdx,
                                    &g_BattleSlotTextBuffers[row / 2]);
            }
            result = 1;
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

// Fills the movement path with the points a slot passes through on its way to another slot's area.
// Returns 1 for character 4.
// PARKED only for the unit's compiler preset. This body is byte-exact under gcc 2.6.3 (preset XenoLibrary;
// try_flags.sh --gcc gcc-2.6.3-psx); under the current 2.7.2 it scores 94.03%, 444 bytes against 456:
// cc1 reuses the first load of the path byte.
// Un-park when battle/main/misc13 moves to 2.6.3.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_800877E0);
#else
s32 func_800877E0(u8 from, u8 to) {
    s32 i;
    s32 res;

    res = 0;
    for (i = 0; i < 9; i++) {
        g_BattleState.path[i].x = 0xFFFF;
        g_BattleState.path[i].z = 0xFFFF;
    }
    g_BattleState.path[0].x = g_BattleState.places[from].x;
    g_BattleState.path[0].z = g_BattleState.places[from].z;
    g_BattleState.path[0].isLast = 0;
    for (i = 1; i < 8; i++) {
        if (g_BattleSlotLayout->paths[g_BattleState.places[from].tag].steps[g_BattleState.places[to].tag][i] == 0xFF) {
            break;
        }
        g_BattleState.path[i].x = g_BattleSlotLayout->spots[g_BattleSlotLayout->paths[g_BattleState.places[from].tag].steps[g_BattleState.places[to].tag][i] & 7].center.x;
        g_BattleState.path[i].z = g_BattleSlotLayout->spots[g_BattleSlotLayout->paths[g_BattleState.places[from].tag].steps[g_BattleState.places[to].tag][i] & 7].center.z;
        g_BattleState.path[i].isLast = g_BattleSlotLayout->paths[g_BattleState.places[from].tag].steps[g_BattleState.places[to].tag][i] & 0x80;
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
// One step of the actor's command pick: advances the queue's step and records the action.
// The two volatile reads are probes: gcc 2.7.2 reuses the first load of each byte. Under 2.6.3 (see the
// parks above) the function matches without them.
s32 BattleAdvanceCommandStep(u8 arg0, u8 arg1) {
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
                            func_80087EDC((u8)arg0, ((BattleQueueView *)g_BattleCommandQueue)->rows[(u8)arg0].target);
            }
        } else {
            func_800881B8((u8)arg0, ((BattleQueueView *)g_BattleCommandQueue)->rows[(u8)arg0].target);
        }
        g_BattleSlotDisplayInitialized = 1;
    }
    BattleClearSlotCurveEntry();
    if (g_BattleSlotFlags[(u8)arg0 * BATTLE_SLOT_FLAGS_STRIDE] == 0) {
        if (((BattleQueueView *)g_BattleCommandQueue)->step < BATTLE_COMMAND_STEP_MAX) {
            commandNo = arg1 & 0xFF;
            ((BattleQueueView *)g_BattleCommandQueue)->step = g_BattleCommandStepTable[((BattleQueueView *)g_BattleCommandQueue)->step][commandNo];
        } else {
            rawStep = *(volatile u8 *)&((BattleQueueView *)g_BattleCommandQueue)->step;
            step = rawStep - BATTLE_COMMAND_STEP_MAX;
            if ((u16)BattleMaskHasStatusBit(
                           *(u16 *)((u8 *)&g_GameState + 0x16C0 + g_BattleActorCharIds[(u8)arg0] * 0x20),
                           step) != 0) {
                done = 1;
            } else {
                ((BattleQueueView *)g_BattleCommandQueue)->step = BATTLE_COMMAND_STEP_MAX - 1;
            }
        }
    } else {
        ((BattleQueueView *)g_BattleCommandQueue)->step = ((BattleQueueView *)g_BattleCommandQueue)->step + 1;
    }
    slot = (u8)arg0;
    if (D_800CCD1C[((BattleQueueView *)g_BattleCommandQueue)->rows[slot].target].flags & BATTLE_COMMAND_ROW_FLAG_QUEUED) {
        g_BattleCommandCodes[((BattleQueueView *)g_BattleCommandQueue)->numRecords * sizeof(BattleCommandRecord)] = arg0;
        g_BattleCommandSlotIds[((BattleQueueView *)g_BattleCommandQueue)->numRecords * sizeof(BattleCommandRecord)] = BATTLE_COMMAND_ID_SLOT;
        g_BattleCommandRecords[((BattleQueueView *)g_BattleCommandQueue)->numRecords].param =
            BattleSlotBitMask(((BattleQueueView *)g_BattleCommandQueue)->rows[slot].target);
        ((BattleQueueView *)g_BattleCommandQueue)->numRecords = ((BattleQueueView *)g_BattleCommandQueue)->numRecords + 1;
    }
    BattleBeginActorAction(slot, (u16)BattleSlotBitMask(((BattleQueueView *)g_BattleCommandQueue)->rows[slot].target),
                           ((BattleQueueView *)g_BattleCommandQueue)->step - 1);
    count = *(volatile u8 *)&((BattleQueueView *)g_BattleCommandQueue)->numRecords;
    g_BattleCommandCodes[((BattleQueueView *)g_BattleCommandQueue)->numRecords * sizeof(BattleCommandRecord)] = arg0;
    g_BattleCommandRecords[((BattleQueueView *)g_BattleCommandQueue)->numRecords].slotMask = g_BattleActionSlotMask;
    g_BattleCommandSlotIds[((BattleQueueView *)g_BattleCommandQueue)->numRecords * sizeof(BattleCommandRecord)] = *(u8 *)&g_BattleActionParam;
    ((BattleQueueView *)g_BattleCommandQueue)->numRecords = ((BattleQueueView *)g_BattleCommandQueue)->numRecords + 1;
    BattleSetSlotRegistersFromActor(slot, ((BattleQueueView *)g_BattleCommandQueue)->rows[slot].target);
    if (((BattleQueueView *)g_BattleCommandQueue)->rows[slot].target >= BATTLE_CHAR_SLOT_COUNT) {
        stepNo = (u8)BattleScriptScanForOpcode62(((BattleQueueView *)g_BattleCommandQueue)->rows[slot].target);
        if (stepNo != 0) {
            done = 1;
        }
    }
    BattleApplySlotCurveAndStep(count);
    return done;
}
// Moves a slot into the target slot's area, onto the first of its four spots that is free. The +8 half of
// g_BattleCharSlots is only used for an enemy in a party slot's area.
// PARKED only for the unit's compiler preset. This body is byte-exact under gcc 2.6.3 (preset XenoLibrary;
// try_flags.sh --gcc gcc-2.6.3-psx); under the current 2.7.2 it scores 96.45%, 720 bytes against 732:
// cc1 reuses i for the spot reload (3 instructions short).
// Un-park when battle/main/misc13 moves to 2.6.3.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80087EDC);
#else
void func_80087EDC(u8 slot, u8 target) {
    u8 sel;
    u8 side;
    s32 i;

    if (g_BattleState.places[slot].tag == g_BattleState.places[target].tag) {
        return;
    }
    side = (slot >= BATTLE_CHAR_SLOT_COUNT) * 8;
    sel = (target < BATTLE_CHAR_SLOT_COUNT) * side;
    if (g_BattleCharSlots[g_BattleState.places[target].tag + sel].users >= 4) {
        return;
    }
    BattleReleaseCharSlot(slot);
    g_BattleCharSlots[g_BattleState.places[target].tag + sel].users++;
    for (i = 0; i < 4; i++) {
        if ((u16)BattleMaskHasSlotBit(g_BattleCharSlots[g_BattleState.places[target].tag + sel].spots, i) == 0) {
            break;
        }
    }
    g_BattleState.places[slot].tag = g_BattleState.places[target].tag;
    g_BattleState.places[slot].spot = i;
    g_BattleCharSlots[g_BattleState.places[slot].tag + sel].spots |= BattleSlotBitMask(g_BattleState.places[slot].spot);
    if (slot < BATTLE_CHAR_SLOT_COUNT) {
        g_BattleState.places[slot].x = g_BattleSlotLayout->spots[g_BattleState.places[slot].tag].party[g_BattleState.places[slot].spot].x;
        g_BattleState.places[slot].z = g_BattleSlotLayout->spots[g_BattleState.places[slot].tag].party[g_BattleState.places[slot].spot].z;
    } else {
        g_BattleState.places[slot].x = g_BattleSlotLayout->spots[g_BattleState.places[slot].tag].enemy[g_BattleState.places[slot].spot].x;
        g_BattleState.places[slot].z = g_BattleSlotLayout->spots[g_BattleState.places[slot].tag].enemy[g_BattleState.places[slot].spot].z;
    }
}
#endif

// The same move for a slot that needs a whole area (BattleAdvanceCommandStep calls it for the slots
// whose g_BattleSlotFlags byte is set): only into an area nobody of its kind is in.
void func_800881B8(u8 slot, u8 target) {
    u8 sel;
    s32 isParty;

    if (g_BattleState.places[slot].tag == g_BattleState.places[target].tag) {
        return;
    }
    isParty = slot < BATTLE_CHAR_SLOT_COUNT;
    if (target < BATTLE_CHAR_SLOT_COUNT) {
        sel = isParty ? 0x10 : 0x18;
    } else {
        sel = 0x10;
    }
    if (g_BattleCharSlots[g_BattleState.places[target].tag + sel].users != 0) {
        return;
    }
    BattleReleaseCharSlot(slot);
    g_BattleState.places[slot].tag = g_BattleState.places[target].tag;
    g_BattleState.places[slot].spot = 0;
    g_BattleCharSlots[g_BattleState.places[slot].tag + sel].users = 1;
    g_BattleCharSlots[g_BattleState.places[slot].tag + sel].spots = 1;
    if (slot < BATTLE_CHAR_SLOT_COUNT) {
        g_BattleState.places[slot].x = g_BattleSlotLayout->home[g_BattleState.places[slot].tag].x;
        g_BattleState.places[slot].z = g_BattleSlotLayout->home[g_BattleState.places[slot].tag].z;
    } else {
        g_BattleState.places[slot].x = g_BattleSlotLayout->home[g_BattleState.places[slot].tag].enemyX;
        g_BattleState.places[slot].z = g_BattleSlotLayout->home[g_BattleState.places[slot].tag].enemyZ;
    }
}

void BattleReleaseCharSlot(u8 arg0) {
    u8 sel;

    sel = (arg0 >= BATTLE_CHAR_SLOT_COUNT) * 8;
    if (g_BattleSlotFlags[arg0 * BATTLE_SLOT_FLAGS_STRIDE] != 0) {
        sel |= 0x10;
    }
    g_BattleCharSlots[g_BattleSlotPlaces[arg0].tag + sel].users--;
    g_BattleCharSlots[g_BattleSlotPlaces[arg0].tag + sel].spots &= BattleSlotBitMaskInverted(g_BattleSlotPlaces[arg0].spot);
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

    rec = g_BattleSlotPlaces[arg0].tag;
    if (g_BattleCharSlots[rec + 0x10].users == 0) {
        sel = rec;
    } else {
        for (i = 0; i < 8; i++) {
            if (g_BattleCharSlots[i + 0x10].users == 0) {
                sel = i;
                break;
            }
        }
    }
    g_BattleSlotPlaces[arg0].tag = sel;
    g_BattleSlotPlaces[arg0].spot = 0;
    g_BattleCharSlots[g_BattleSlotPlaces[arg0].tag + 0x10].spots = 1;
    g_BattleCharSlots[g_BattleSlotPlaces[arg0].tag + 0x10].users = 1;
    g_BattleSlotPlaces[arg0].x = g_BattleSlotLayout->home[g_BattleSlotPlaces[arg0].tag].x;
    g_BattleSlotPlaces[arg0].z = g_BattleSlotLayout->home[g_BattleSlotPlaces[arg0].tag].z;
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
