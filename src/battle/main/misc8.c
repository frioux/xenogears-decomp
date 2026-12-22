#include "common.h"
#include "main/game.h"
#include "battle/state.h"

// The battle script command these functions are handed (the pointer
// BattleExecScriptOpcode switched on): the opcode at +0, then the slot to store
// into the actor's row at +1 and the tag to match at +2.
typedef struct {
    /* 0x0 */ u8 opcode;
    /* 0x1 */ u8 slot;
    /* 0x2 */ u8 tag;
} BattleSlotArgs; // Size: 0x3

// A slot's battle register file seen from its dword registers (g_BattleSlotRows is
// g_BattleSlotRegs + 0x10): the dwords, words and bytes the script's ops store into,
// indexed by the operand byte.
typedef struct {
    /* 0x00 */ u32 dwordRegs[4];
    /* 0x10 */ u16 wordRegs[8];
    /* 0x20 */ u8 byteRegs[0x10];
    /* 0x30 */ u8 pad30[0x10]; // the head of the next slot's record, untouched here
} BattleSlotRow; // Size: 0x40

// Per-slot "can be picked" flag the slot-picking loops gate on, one 8-byte
// record per battle slot.
typedef struct {
    /* 0x0 */ u8 inUse;
    /* 0x1 */ u8 unk1[7];
} BattleSlotFlag; // Size: 0x8

extern BattleSlotRow g_BattleSlotRows[];
extern BattleSlotStatEntry g_BattleSlotEntriesBase[];
extern s16 g_BattleSlotCountdownTimers[];
extern s16 D_800D2E0C[];
extern u8 g_BattleRowStatValues[];
extern u8 g_BattleCommandCellUses[];
extern u8 g_BattleCommandGridIds[];
extern u8 g_BattleSlotEnabledFlags[];
extern u8 g_BattleSlotBank14TextRows[];
extern u8 D_800CCDEC[];
extern u8 D_800C3EB7[];
extern BattleSlotFlag g_BattleSlotFlags[];
extern u8 *g_BattleSlotParamTable;
extern u8 BattleSlotFlagsC002ClearRecordIdle(u8 arg0, u8 arg1);
extern u16 BattleSlotBitMask(u8 arg0);
extern u8 BattleFindFirstFlagTableMatch(u16 arg0);
extern u8 BattleSlotFlagsC000Clear(u8 arg0);
extern u8 BattleSlotFlagsC002Clear(u8 arg0, u8 arg1);
extern u8 GameRandomByteRange(s32 arg0, u8 arg1);

void BattlePickCharSlotWithDifferentTag(BattleSlotArgs **ppArgs, u8 row) {
    u8 tried[3];

    tried[0] = tried[1] = tried[2] = 0;
    g_BattleSlotRows[row].wordRegs[(*ppArgs)->slot] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, 2);
        u8 partySlot = picked;

        if (tried[partySlot] == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppArgs)->tag) != 0
                && g_BattleSlotRecords[row + 3].tag != g_BattleSlotRecords[partySlot].tag
                && g_BattleSlotFlags[partySlot].inUse == 0) {
                g_BattleSlotRows[row].wordRegs[(*ppArgs)->slot] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickActorSlotWithDifferentTag(BattleSlotArgs **ppArgs, u8 row) {
    u8 candidates[8];
    s32 i = 3;
    s32 count = 0;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    pWordRegs[(*ppArgs)->slot] = 0;
    for (; i < 0xB; i++) {
        u8 candidate = i;

        if (BattleSlotFlagsC002ClearRecordIdle(candidate, (*ppArgs)->tag) != 0
            && g_BattleSlotRecords[row + 3].tag != g_BattleSlotRecords[i].tag
            && g_BattleSlotFlags[i].inUse == 0) {
            candidates[count++] = candidate;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->slot;
        u16 *pResultRegs = g_BattleSlotRows[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattlePickCharSlotByLowestSlotWord(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u8 best = 0xFF;
    s32 bestSlot = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->tag) != 0 && best >= g_BattleSlotCountdownTimers[i]) {
            best = g_BattleSlotCountdownTimers[i];
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->slot] = slotMask;
}
void BattlePickActorSlotByLowestSlotWord(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u8 best = 0xFF;
    s32 bestSlot = 0;
    s32 i = 3;
    s32 actorSlot = row + 3;

    for (; i < 0xB; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->tag) != 0 && best >= D_800D2E0C[i - 3] && i != actorSlot) {
            best = D_800D2E0C[i - 3];
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->slot] = slotMask;
}
void BattlePickCharSlotByLowestEntryWord(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u16 best = 0xFFFF;
    s32 bestSlot = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->tag) != 0 && best >= g_BattleSlotEntriesBase[i].hp) {
            best = g_BattleSlotEntriesBase[i].hp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->slot] = slotMask;
}
void BattlePickActorSlotByLowestEntryWord(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u16 best = 0xFFFF;
    s32 bestSlot = 0;
    s32 i;

    for (i = 3; i < 0xB; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->tag) != 0 && best >= g_BattleSlotEntriesBase[i].hp) {
            best = g_BattleSlotEntriesBase[i].hp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->slot] = slotMask;
}
void BattlePickCharSlotWithSameTag(BattleSlotArgs **ppArgs, u8 row) {
    u8 tried[3];

    tried[0] = tried[1] = tried[2] = 0;
    g_BattleSlotRows[row].wordRegs[(*ppArgs)->slot] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, 2);
        u8 partySlot = picked;

        if (tried[partySlot] == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppArgs)->tag) != 0 && g_BattleSlotFlags[partySlot].inUse != 0
                && g_BattleSlotRecords[row + 3].tag == g_BattleSlotRecords[partySlot].tag) {
                g_BattleSlotRows[row].wordRegs[(*ppArgs)->slot] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickCharSlotByFlagRetry(BattleSlotArgs **ppArgs, u8 row) {
    u8 tried[3];
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    tried[0] = tried[1] = tried[2] = 0;
    pWordRegs[(*ppArgs)->slot] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, 2);
        u8 partySlot = picked;
        u8 isTried = tried[partySlot];
        /* a second live copy: retail keeps the row pointer in a callee-saved reg
           across the calls and re-copies it here, so one variable does not link */
        u16 *pLoopWordRegs = g_BattleSlotRows[row].wordRegs;

        if (isTried == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppArgs)->tag) != 0 && g_BattleSlotFlags[partySlot].inUse != 0) {
                pLoopWordRegs[(*ppArgs)->slot] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickSlotByFlagTable(BattleSlotArgs **ppArgs, u8 row) {
    u8 candidates[8];
    s32 i = 3;
    s32 count = 0;
    s32 recordOffset = 0x18;
    u8 *pCandidate = candidates;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    pWordRegs[(*ppArgs)->slot] = 0;
    for (; i < 0xB; i++, recordOffset += 8) {
        u8 candidate = i;

        if (BattleSlotFlagsC002ClearRecordIdle(candidate, (*ppArgs)->tag) != 0 && ((u8 *)g_BattleSlotFlags)[recordOffset] != 0) {
            *pCandidate++ = candidate;
            count++;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->slot;
        u16 *pResultRegs = g_BattleSlotRows[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattleStoreCharSlotTagCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0 && g_BattleSlotRecords[i].tag == (*ppArgs)->tag) {
            count++;
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->slot] = count;
}
void BattleStoreActorSlotTagCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = 3; i < 0xB; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0 && g_BattleSlotRecords[i].tag == (*ppArgs)->tag) {
            count++;
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->slot] = count;
}
void BattleStoreSlotParamTableByte(u8 **ppCommand, u8 slot) {
    u16 *pWordRegs = g_BattleSlotRows[slot].wordRegs;
    u8 *pByteRegs;
    u8 targetSlot;
    u8 targetTag;
    u8 slotTag;
    s32 targetOffset;

    targetSlot = BattleFindFirstFlagTableMatch(pWordRegs[(*ppCommand)[2]]);
    pByteRegs = g_BattleSlotRows[slot].byteRegs;
    targetTag = g_BattleSlotRecords[targetSlot].tag;
    slotTag = g_BattleSlotRecords[slot + 3].tag;
    targetOffset = targetTag * 8;
    // the targetTag reassignment is load-bearing: it is what makes gcc emit retail's
    // operand order for the 0x40 slot stride and the table base addition
    pByteRegs[(*ppCommand)[1]] = g_BattleSlotParamTable[(targetOffset + (slotTag * (targetTag = 0x40))) + 0x140];
}

void BattleStoreCharSlotMatchedTagCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i = 0;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    for (; i < 3; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0) {
            u8 matchedSlot = BattleFindFirstFlagTableMatch(pWordRegs[(*ppArgs)->tag]);

            if (g_BattleSlotRecords[i].tag == g_BattleSlotRecords[matchedSlot].tag) {
                count++;
            }
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->slot] = count;
}
void BattleStoreActorSlotMatchedTagCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i = 3;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    for (; i < 0xB; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0) {
            u8 matchedSlot = BattleFindFirstFlagTableMatch(pWordRegs[(*ppArgs)->tag]);

            if (g_BattleSlotRecords[i].tag == g_BattleSlotRecords[matchedSlot].tag) {
                count++;
            }
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->slot] = count;
}
void BattleStoreCommandUseCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 i;

    g_BattleSlotRows[row].byteRegs[(*ppArgs)->slot] = 0;
    for (i = 0; i < 0x30; i++) {
        if (g_BattleCommandGridIds[i] == (*ppArgs)->tag) {
            g_BattleSlotRows[row].byteRegs[(*ppArgs)->slot] = g_BattleCommandCellUses[i];
            break;
        }
    }
}
void BattleWriteRowFieldBytes(BattleSlotArgs **ppArgs, u8 *pGrid, u8 slot, u8 row) {
    u16 value = g_BattleSlotRows[slot].wordRegs[(*ppArgs)->tag];

    pGrid[row * 8 + (*ppArgs)->slot] = value;
    *(pGrid + (row * 8 + (*ppArgs)->slot) + 1) = value >> 8;
}
void BattleStoreGoldWord32(BattleSlotArgs **ppArgs, u8 row) {
    g_BattleSlotRows[row].dwordRegs[(*ppArgs)->slot] = g_GameState.gold;
}
void BattlePickSlotByActorTag(BattleSlotArgs **ppArgs, u8 row) {
    u8 candidates[0x10];
    s32 i = 0;
    s32 count = 0;
    s32 recordOffset = 0;
    u8 *pCandidate = candidates;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    pWordRegs[(*ppArgs)->slot] = 0;
    for (; i < 0xB; i++, recordOffset += 0x170) {
        u8 candidate = i;

        if (BattleSlotFlagsC000Clear(candidate) != 0 && g_BattleSlotBank14TextRows[recordOffset] == (*ppArgs)->tag) {
            *pCandidate++ = candidate;
            count++;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->slot;
        u16 *pResultRegs = g_BattleSlotRows[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattleStoreStatWord32(BattleSlotArgs **ppArgs, u8 row) {
    g_BattleSlotRows[row].dwordRegs[(*ppArgs)->slot] = g_BattleRowStatValues[row];
}
void BattlePickActorSlotWithFlag80(BattleSlotArgs **ppArgs, u8 row) {
    u8 candidates[8];
    s32 i = 3;
    s32 count = 0;
    s32 recordOffset = 0x54;
    u8 *pCandidate = candidates;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    pWordRegs[(*ppArgs)->slot] = 0;
    for (; i < 0xB; i++, recordOffset += 0x1C) {
        u8 candidate = i;

        if (BattleSlotFlagsC002Clear(candidate, (*ppArgs)->tag) != 0 && (D_800C3EB7[recordOffset] & 0x80) != 0) {
            *pCandidate++ = candidate;
            count++;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->slot;
        u16 *pResultRegs = g_BattleSlotRows[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattlePickCharSlotByEntryFlags(BattleSlotArgs **ppArgs, u8 row) {
    u8 tried[3];
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    tried[0] = tried[1] = tried[2] = 0;
    pWordRegs[(*ppArgs)->slot] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, 2);
        u8 partySlot = picked;
        u8 isTried = tried[partySlot];
        /* second live copy of the row pointer, as in BattlePickCharSlotByFlagRetry */
        u16 *pLoopWordRegs = g_BattleSlotRows[row].wordRegs;
        u32 flags;

        if (isTried == 0) {
            flags = g_BattleSlotEntriesBase[partySlot].activeEffects[0].active;
            if ((flags & 0x8000) && (flags & 0x4002) == 0) {
                pLoopWordRegs[(*ppArgs)->slot] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattleStoreCharSlotFlagsC000ClearCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        if ((g_BattleSlotEntriesBase[i].activeEffects[0].active & 0xC000) == 0) {
            count++;
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->slot] = count;
}
void BattleStoreActorSlotFlagsC000ClearCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = 3; i < 0xB; i++) {
        if (g_BattleSlotEnabledFlags[i] != 0 && (g_BattleSlotEntriesBase[i].activeEffects[0].active & 0xC000) == 0 && g_BattleSlotRecords[i].flags == 0) {
            count++;
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->slot] = count;
}
void BattlePickCharSlotByLowestEntryDwordInUse(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u32 best = -1;
    s32 bestSlot = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->tag) != 0 && g_BattleSlotFlags[i].inUse != 0
            && best >= g_BattleSlotEntriesBase[i].scaledHp) {
            best = g_BattleSlotEntriesBase[i].scaledHp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->slot] = slotMask;
}
void BattlePickActorSlotByLowestEntryWordInUse(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u32 best = -1;
    s32 bestSlot = 0;
    s32 i;

    for (i = 3; i < 0xB; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->tag) != 0 && g_BattleSlotFlags[i].inUse != 0
            && best >= g_BattleSlotEntriesBase[i].hp) {
            best = g_BattleSlotEntriesBase[i].hp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->slot] = slotMask;
}
