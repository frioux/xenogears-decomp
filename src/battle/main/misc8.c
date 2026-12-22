#include "common.h"
#include "main/game.h"
#include "battle/state.h"

// The battle script command these functions are handed (the pointer
// BattleExecScriptOpcode switched on): the opcode at +0, then the register the result
// goes to at +1 and the area, register or in-gear test to match at +2.
typedef struct {
    /* 0x0 */ u8 opcode;
    /* 0x1 */ u8 operand1;
    /* 0x2 */ u8 operand2;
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


extern BattleSlotRow g_BattleSlotRows[];
extern BattleSlotStatEntry g_BattleSlotEntriesBase[];
extern s16 g_BattleSlotCountdownTimers[];
extern u8 g_BattleNonPartySlotStates[];
extern u8 g_BattleCommandCellUses[];
extern u8 g_BattleCommandGridIds[];
extern u8 g_BattleSlotEnabledFlags[];
// g_BattleSlotMenuStatus[0].inGear, for code that steps a byte offset
extern u8 g_BattleSlotInGear[];
extern u8 g_BattleSlotCharacterIds[];
extern u8 g_BattleSlotRecordFlags[];
extern u8 *g_BattleSlotParamTable;
extern u8 BattleSlotFlagsC002ClearRecordIdle(u8 arg0, u8 arg1);
extern u16 BattleSlotBitMask(u8 arg0);
extern u8 BattleFindFirstMaskedSlot(u16 arg0);
extern u8 BattleSlotFlagsC000ClearRecordIdle(u8 arg0);
extern u8 BattleSlotFlagsC002Clear(u8 arg0, u8 arg1);
extern u8 GameRandomByteRange(s32 arg0, u8 arg1);

void BattlePickPartySlotOnFootInOtherArea(BattleSlotArgs **ppArgs, u8 row) {
    u8 tried[3];

    tried[0] = tried[1] = tried[2] = 0;
    g_BattleSlotRows[row].wordRegs[(*ppArgs)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, 2);
        u8 partySlot = picked;

        if (tried[partySlot] == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppArgs)->operand2) != 0
                && g_BattleSlotRecords[row + 3].area != g_BattleSlotRecords[partySlot].area
                && g_BattleSlotMenuStatus[partySlot].inGear == 0) {
                g_BattleSlotRows[row].wordRegs[(*ppArgs)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickActorSlotOnFootInOtherArea(BattleSlotArgs **ppArgs, u8 row) {
    u8 candidates[8];
    s32 i = 3;
    s32 count = 0;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    pWordRegs[(*ppArgs)->operand1] = 0;
    for (; i < 0xB; i++) {
        u8 candidate = i;

        if (BattleSlotFlagsC002ClearRecordIdle(candidate, (*ppArgs)->operand2) != 0
            && g_BattleSlotRecords[row + 3].area != g_BattleSlotRecords[i].area
            && g_BattleSlotMenuStatus[i].inGear == 0) {
            candidates[count++] = candidate;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->operand1;
        u16 *pResultRegs = g_BattleSlotRows[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattlePickPartySlotByLowestCountdown(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u8 best = 0xFF;
    s32 bestSlot = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && best >= g_BattleSlotCountdownTimers[i]) {
            best = g_BattleSlotCountdownTimers[i];
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
void BattlePickOtherActorSlotByLowestCountdown(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u8 best = 0xFF;
    s32 bestSlot = 0;
    s32 i = 3;
    s32 actorSlot = row + 3;

    for (; i < 0xB; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && best >= g_BattleSlotCountdownTimers[i] && i != actorSlot) {
            best = g_BattleSlotCountdownTimers[i];
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
void BattlePickPartySlotByLowestHp(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u16 best = 0xFFFF;
    s32 bestSlot = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && best >= g_BattleSlotEntriesBase[i].hp) {
            best = g_BattleSlotEntriesBase[i].hp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
void BattlePickActorSlotByLowestHp(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u16 best = 0xFFFF;
    s32 bestSlot = 0;
    s32 i;

    for (i = 3; i < 0xB; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && best >= g_BattleSlotEntriesBase[i].hp) {
            best = g_BattleSlotEntriesBase[i].hp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
void BattlePickPartySlotInGearInSameArea(BattleSlotArgs **ppArgs, u8 row) {
    u8 tried[3];

    tried[0] = tried[1] = tried[2] = 0;
    g_BattleSlotRows[row].wordRegs[(*ppArgs)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, 2);
        u8 partySlot = picked;

        if (tried[partySlot] == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppArgs)->operand2) != 0 && g_BattleSlotMenuStatus[partySlot].inGear != 0
                && g_BattleSlotRecords[row + 3].area == g_BattleSlotRecords[partySlot].area) {
                g_BattleSlotRows[row].wordRegs[(*ppArgs)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickPartySlotInGear(BattleSlotArgs **ppArgs, u8 row) {
    u8 tried[3];
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    tried[0] = tried[1] = tried[2] = 0;
    pWordRegs[(*ppArgs)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, 2);
        u8 partySlot = picked;
        u8 isTried = tried[partySlot];
        /* a second live copy: retail keeps the row pointer in a callee-saved reg
           across the calls and re-copies it here, so one variable does not link */
        u16 *pLoopWordRegs = g_BattleSlotRows[row].wordRegs;

        if (isTried == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppArgs)->operand2) != 0 && g_BattleSlotMenuStatus[partySlot].inGear != 0) {
                pLoopWordRegs[(*ppArgs)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickActorSlotInGear(BattleSlotArgs **ppArgs, u8 row) {
    u8 candidates[8];
    s32 i = 3;
    s32 count = 0;
    s32 recordOffset = 0x18;
    u8 *pCandidate = candidates;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    pWordRegs[(*ppArgs)->operand1] = 0;
    for (; i < 0xB; i++, recordOffset += 8) {
        u8 candidate = i;

        if (BattleSlotFlagsC002ClearRecordIdle(candidate, (*ppArgs)->operand2) != 0 && ((u8 *)g_BattleSlotInGear)[recordOffset] != 0) {
            *pCandidate++ = candidate;
            count++;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->operand1;
        u16 *pResultRegs = g_BattleSlotRows[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattleStorePartySlotInAreaCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0 && g_BattleSlotRecords[i].area == (*ppArgs)->operand2) {
            count++;
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattleStoreActorSlotInAreaCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = 3; i < 0xB; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0 && g_BattleSlotRecords[i].area == (*ppArgs)->operand2) {
            count++;
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattleByteRegSetFromAreaPair(u8 **ppCommand, u8 slot) {
    u16 *pWordRegs = g_BattleSlotRows[slot].wordRegs;
    u8 *pByteRegs;
    u8 targetSlot;
    u8 targetArea;
    u8 slotArea;
    s32 targetOffset;

    targetSlot = BattleFindFirstMaskedSlot(pWordRegs[(*ppCommand)[2]]);
    pByteRegs = g_BattleSlotRows[slot].byteRegs;
    targetArea = g_BattleSlotRecords[targetSlot].area;
    slotArea = g_BattleSlotRecords[slot + 3].area;
    targetOffset = targetArea * 8;
    // the targetArea reassignment is load-bearing: it is what makes gcc emit retail's
    // operand order for the 0x40 slot stride and the table base addition
    pByteRegs[(*ppCommand)[1]] = g_BattleSlotParamTable[(targetOffset + (slotArea * (targetArea = 0x40))) + 0x140];
}

void BattleStorePartySlotSameAreaCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i = 0;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    for (; i < 3; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0) {
            u8 matchedSlot = BattleFindFirstMaskedSlot(pWordRegs[(*ppArgs)->operand2]);

            if (g_BattleSlotRecords[i].area == g_BattleSlotRecords[matchedSlot].area) {
                count++;
            }
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattleStoreActorSlotSameAreaCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i = 3;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    for (; i < 0xB; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0) {
            u8 matchedSlot = BattleFindFirstMaskedSlot(pWordRegs[(*ppArgs)->operand2]);

            if (g_BattleSlotRecords[i].area == g_BattleSlotRecords[matchedSlot].area) {
                count++;
            }
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattleStoreCommandUseCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 i;

    g_BattleSlotRows[row].byteRegs[(*ppArgs)->operand1] = 0;
    for (i = 0; i < 0x30; i++) {
        if (g_BattleCommandGridIds[i] == (*ppArgs)->operand2) {
            g_BattleSlotRows[row].byteRegs[(*ppArgs)->operand1] = g_BattleCommandCellUses[i];
            break;
        }
    }
}
void BattleGridWriteWordReg(BattleSlotArgs **ppArgs, u8 *pGrid, u8 slot, u8 row) {
    u16 value = g_BattleSlotRows[slot].wordRegs[(*ppArgs)->operand2];

    pGrid[row * 8 + (*ppArgs)->operand1] = value;
    *(pGrid + (row * 8 + (*ppArgs)->operand1) + 1) = value >> 8;
}
void BattleStoreGoldWord32(BattleSlotArgs **ppArgs, u8 row) {
    g_BattleSlotRows[row].dwordRegs[(*ppArgs)->operand1] = g_GameState.gold;
}
void BattlePickSlotByCharacterId(BattleSlotArgs **ppArgs, u8 row) {
    u8 candidates[0x10];
    s32 i = 0;
    s32 count = 0;
    s32 recordOffset = 0;
    u8 *pCandidate = candidates;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    pWordRegs[(*ppArgs)->operand1] = 0;
    for (; i < 0xB; i++, recordOffset += 0x170) {
        u8 candidate = i;

        if (BattleSlotFlagsC000ClearRecordIdle(candidate) != 0 && g_BattleSlotCharacterIds[recordOffset] == (*ppArgs)->operand2) {
            *pCandidate++ = candidate;
            count++;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->operand1;
        u16 *pResultRegs = g_BattleSlotRows[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattleDwordRegSetSlotState(BattleSlotArgs **ppArgs, u8 row) {
    g_BattleSlotRows[row].dwordRegs[(*ppArgs)->operand1] = g_BattleNonPartySlotStates[row];
}
void BattlePickActorSlotWithFlag80(BattleSlotArgs **ppArgs, u8 row) {
    u8 candidates[8];
    s32 i = 3;
    s32 count = 0;
    s32 recordOffset = 0x54;
    u8 *pCandidate = candidates;
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    pWordRegs[(*ppArgs)->operand1] = 0;
    for (; i < 0xB; i++, recordOffset += 0x1C) {
        u8 candidate = i;

        if (BattleSlotFlagsC002Clear(candidate, (*ppArgs)->operand2) != 0 && (g_BattleSlotRecordFlags[recordOffset] & 0x80) != 0) {
            *pCandidate++ = candidate;
            count++;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->operand1;
        u16 *pResultRegs = g_BattleSlotRows[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattlePickPartySlotWithEffect8000(BattleSlotArgs **ppArgs, u8 row) {
    u8 tried[3];
    u16 *pWordRegs = g_BattleSlotRows[row].wordRegs;

    tried[0] = tried[1] = tried[2] = 0;
    pWordRegs[(*ppArgs)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, 2);
        u8 partySlot = picked;
        u8 isTried = tried[partySlot];
        /* second live copy of the row pointer, as in BattlePickPartySlotInGear */
        u16 *pLoopWordRegs = g_BattleSlotRows[row].wordRegs;
        u32 flags;

        if (isTried == 0) {
            flags = g_BattleSlotEntriesBase[partySlot].activeEffects[0].active;
            if ((flags & 0x8000) && (flags & 0x4002) == 0) {
                pLoopWordRegs[(*ppArgs)->operand1] = BattleSlotBitMask(partySlot);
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
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattleStoreActorSlotFlagsC000ClearCount(BattleSlotArgs **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = 3; i < 0xB; i++) {
        if (g_BattleSlotEnabledFlags[i] != 0 && (g_BattleSlotEntriesBase[i].activeEffects[0].active & 0xC000) == 0 && g_BattleSlotRecords[i].flags == 0) {
            count++;
        }
    }
    g_BattleSlotRows[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattlePickPartySlotByLowestGearHp(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u32 best = -1;
    s32 bestSlot = 0;
    s32 i;

    for (i = 0; i < 3; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && g_BattleSlotMenuStatus[i].inGear != 0
            && best >= g_BattleSlotEntriesBase[i].scaledHp) {
            best = g_BattleSlotEntriesBase[i].scaledHp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
void BattlePickActorSlotByLowestHpInGear(BattleSlotArgs **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u32 best = -1;
    s32 bestSlot = 0;
    s32 i;

    for (i = 3; i < 0xB; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && g_BattleSlotMenuStatus[i].inGear != 0
            && best >= g_BattleSlotEntriesBase[i].hp) {
            best = g_BattleSlotEntriesBase[i].hp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRows[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
