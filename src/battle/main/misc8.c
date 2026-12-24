#include "common.h"
#include "main/game.h"
#include "battle/actor.h"
#include "battle/state.h"
#include "battle/combat.h"
#include "battle/menu.h"
#include "battle/script.h"

void BattlePickPartySlotOnFootInOtherArea(BattleCommand **ppArgs, u8 row) {
    u8 tried[MAX_PARTY_MEMBERS];

    tried[0] = tried[1] = tried[2] = 0;
    g_BattleSlotRegs[row].wordRegs[(*ppArgs)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, MAX_PARTY_MEMBERS - 1);
        u8 partySlot = picked;

        if (tried[partySlot] == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppArgs)->operand2) != 0
                && g_BattleStateWork.slots[row + MAX_PARTY_MEMBERS].area != g_BattleStateWork.slots[partySlot].area
                && g_BattleSlotMenuStatus[partySlot].inGear == 0) {
                g_BattleSlotRegs[row].wordRegs[(*ppArgs)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickActorSlotOnFootInOtherArea(BattleCommand **ppArgs, u8 row) {
    u8 candidates[8];
    s32 i = MAX_PARTY_MEMBERS;
    s32 count = 0;
    u16 *pWordRegs = g_BattleSlotRegs[row].wordRegs;

    pWordRegs[(*ppArgs)->operand1] = 0;
    for (; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        u8 candidate = i;

        if (BattleSlotFlagsC002ClearRecordIdle(candidate, (*ppArgs)->operand2) != 0
            && g_BattleStateWork.slots[row + MAX_PARTY_MEMBERS].area != g_BattleStateWork.slots[i].area
            && g_BattleSlotMenuStatus[i].inGear == 0) {
            candidates[count++] = candidate;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->operand1;
        u16 *pResultRegs = g_BattleSlotRegs[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattlePickPartySlotByLowestCountdown(BattleCommand **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u8 best = 0xFF;
    s32 bestSlot = 0;
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && best >= g_BattleTurnState.countdowns[i]) {
            best = g_BattleTurnState.countdowns[i];
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRegs[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
void BattlePickOtherActorSlotByLowestCountdown(BattleCommand **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u8 best = 0xFF;
    s32 bestSlot = 0;
    s32 i = MAX_PARTY_MEMBERS;
    s32 actorSlot = row + MAX_PARTY_MEMBERS;

    for (; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && best >= g_BattleTurnState.countdowns[i] && i != actorSlot) {
            best = g_BattleTurnState.countdowns[i];
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRegs[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
void BattlePickPartySlotByLowestHp(BattleCommand **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u16 best = 0xFFFF;
    s32 bestSlot = 0;
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && best >= g_BattleWorkBlock.slots[i].hp) {
            best = g_BattleWorkBlock.slots[i].hp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRegs[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
void BattlePickActorSlotByLowestHp(BattleCommand **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u16 best = 0xFFFF;
    s32 bestSlot = 0;
    s32 i;

    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && best >= g_BattleWorkBlock.slots[i].hp) {
            best = g_BattleWorkBlock.slots[i].hp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRegs[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
void BattlePickPartySlotInGearInSameArea(BattleCommand **ppArgs, u8 row) {
    u8 tried[MAX_PARTY_MEMBERS];

    tried[0] = tried[1] = tried[2] = 0;
    g_BattleSlotRegs[row].wordRegs[(*ppArgs)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, MAX_PARTY_MEMBERS - 1);
        u8 partySlot = picked;

        if (tried[partySlot] == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppArgs)->operand2) != 0 && g_BattleSlotMenuStatus[partySlot].inGear != 0
                && g_BattleStateWork.slots[row + MAX_PARTY_MEMBERS].area == g_BattleStateWork.slots[partySlot].area) {
                g_BattleSlotRegs[row].wordRegs[(*ppArgs)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickPartySlotInGear(BattleCommand **ppArgs, u8 row) {
    u8 tried[MAX_PARTY_MEMBERS];
    u16 *pWordRegs = g_BattleSlotRegs[row].wordRegs;

    tried[0] = tried[1] = tried[2] = 0;
    pWordRegs[(*ppArgs)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, MAX_PARTY_MEMBERS - 1);
        u8 partySlot = picked;
        u8 isTried = tried[partySlot];
        /* a second live copy: retail keeps the row pointer in a callee-saved reg
           across the calls and re-copies it here, so one variable does not link */
        u16 *pLoopWordRegs = g_BattleSlotRegs[row].wordRegs;

        if (isTried == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppArgs)->operand2) != 0 && g_BattleSlotMenuStatus[partySlot].inGear != 0) {
                pLoopWordRegs[(*ppArgs)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickActorSlotInGear(BattleCommand **ppArgs, u8 row) {
    u8 candidates[8];
    s32 i = MAX_PARTY_MEMBERS;
    s32 count = 0;
    s32 recordOffset = MAX_PARTY_MEMBERS * BATTLE_SLOT_FLAGS_STRIDE;
    u8 *pCandidate = candidates;
    u16 *pWordRegs = g_BattleSlotRegs[row].wordRegs;

    pWordRegs[(*ppArgs)->operand1] = 0;
    for (; i < BATTLE_ACTOR_SLOT_COUNT; i++, recordOffset += BATTLE_SLOT_FLAGS_STRIDE) {
        u8 candidate = i;

        if (BattleSlotFlagsC002ClearRecordIdle(candidate, (*ppArgs)->operand2) != 0 && ((u8 *)g_BattleSlotInGear)[recordOffset] != 0) {
            *pCandidate++ = candidate;
            count++;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->operand1;
        u16 *pResultRegs = g_BattleSlotRegs[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattleStorePartySlotInAreaCount(BattleCommand **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0 && g_BattleStateWork.slots[i].area == (*ppArgs)->operand2) {
            count++;
        }
    }
    g_BattleSlotRegs[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattleStoreActorSlotInAreaCount(BattleCommand **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0 && g_BattleStateWork.slots[i].area == (*ppArgs)->operand2) {
            count++;
        }
    }
    g_BattleSlotRegs[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattleByteRegSetFromAreaPair(u8 **ppCommand, u8 slot) {
    u16 *pWordRegs = g_BattleSlotRegs[slot].wordRegs;
    u8 *pByteRegs;
    u8 targetSlot;
    u8 targetArea;
    u8 slotArea;

    targetSlot = BattleFindFirstMaskedSlot(pWordRegs[(*ppCommand)[2]]);
    pByteRegs = g_BattleSlotRegs[slot].byteRegs;
    targetArea = g_BattleStateWork.slots[targetSlot].area;
    slotArea = g_BattleStateWork.slots[slot + MAX_PARTY_MEMBERS].area;
    pByteRegs[(*ppCommand)[1]] = g_BattleSlotLayout->paths[slotArea].steps[targetArea][0];
}

void BattleStorePartySlotSameAreaCount(BattleCommand **ppArgs, u8 row) {
    s32 count = 0;
    s32 i = 0;
    u16 *pWordRegs = g_BattleSlotRegs[row].wordRegs;

    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0) {
            u8 matchedSlot = BattleFindFirstMaskedSlot(pWordRegs[(*ppArgs)->operand2]);

            if (g_BattleStateWork.slots[i].area == g_BattleStateWork.slots[matchedSlot].area) {
                count++;
            }
        }
    }
    g_BattleSlotRegs[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattleStoreActorSlotSameAreaCount(BattleCommand **ppArgs, u8 row) {
    s32 count = 0;
    s32 i = MAX_PARTY_MEMBERS;
    u16 *pWordRegs = g_BattleSlotRegs[row].wordRegs;

    for (; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) != 0) {
            u8 matchedSlot = BattleFindFirstMaskedSlot(pWordRegs[(*ppArgs)->operand2]);

            if (g_BattleStateWork.slots[i].area == g_BattleStateWork.slots[matchedSlot].area) {
                count++;
            }
        }
    }
    g_BattleSlotRegs[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattleStoreCommandUseCount(BattleCommand **ppArgs, u8 row) {
    s32 i;

    g_BattleSlotRegs[row].byteRegs[(*ppArgs)->operand1] = 0;
    for (i = 0; i < 0x30; i++) {
        if (g_BattleWorkBlock.commandGridIds[i] == (*ppArgs)->operand2) {
            g_BattleSlotRegs[row].byteRegs[(*ppArgs)->operand1] = g_BattleWorkBlock.commandCellUses[i];
            break;
        }
    }
}
void BattleGridWriteWordReg(BattleCommand **ppArgs, u8 *pGrid, u8 slot, u8 row) {
    u16 value = g_BattleSlotRegs[slot].wordRegs[(*ppArgs)->operand2];

    pGrid[row * 8 + (*ppArgs)->operand1] = value;
    *(pGrid + (row * 8 + (*ppArgs)->operand1) + 1) = value >> 8;
}
void BattleStoreGoldWord32(BattleCommand **ppArgs, u8 row) {
    g_BattleSlotRegs[row].dwordRegs[(*ppArgs)->operand1] = g_GameState.gold;
}
void BattlePickSlotByCharacterId(BattleCommand **ppArgs, u8 row) {
    u8 candidates[0x10];
    s32 i = 0;
    s32 count = 0;
    s32 recordOffset = 0;
    u8 *pCandidate = candidates;
    u16 *pWordRegs = g_BattleSlotRegs[row].wordRegs;

    pWordRegs[(*ppArgs)->operand1] = 0;
    for (; i < BATTLE_ACTOR_SLOT_COUNT; i++, recordOffset += sizeof(BattleTableEntry)) {
        u8 candidate = i;

        if (BattleSlotFlagsC000ClearRecordIdle(candidate) != 0 && g_BattleSlotCharacterIds[recordOffset] == (*ppArgs)->operand2) {
            *pCandidate++ = candidate;
            count++;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->operand1;
        u16 *pResultRegs = g_BattleSlotRegs[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattleDwordRegSetSlotState(BattleCommand **ppArgs, u8 row) {
    g_BattleSlotRegs[row].dwordRegs[(*ppArgs)->operand1] = g_BattleWorkBlock.slotStates[row + MAX_PARTY_MEMBERS];
}
void BattlePickActorSlotWithFlag80(BattleCommand **ppArgs, u8 row) {
    u8 candidates[8];
    s32 i = MAX_PARTY_MEMBERS;
    s32 count = 0;
    s32 recordOffset = MAX_PARTY_MEMBERS * BATTLE_ACTOR_SLOT_STRIDE;
    u8 *pCandidate = candidates;
    u16 *pWordRegs = g_BattleSlotRegs[row].wordRegs;

    pWordRegs[(*ppArgs)->operand1] = 0;
    for (; i < BATTLE_ACTOR_SLOT_COUNT; i++, recordOffset += BATTLE_ACTOR_SLOT_STRIDE) {
        u8 candidate = i;

        if (BattleSlotFlagsC002Clear(candidate, (*ppArgs)->operand2) != 0 && (((BattleSlotPlace *)((u8 *)g_BattleStateWork.slots + recordOffset))->flags & 0x80) != 0) {
            *pCandidate++ = candidate;
            count++;
        }
    }
    if (count != 0) {
        u16 slotMask = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
        s32 reg = (*ppArgs)->operand1;
        u16 *pResultRegs = g_BattleSlotRegs[row].wordRegs;

        pResultRegs[reg] = slotMask;
    }
}
void BattlePickPartySlotWithEffect8000(BattleCommand **ppArgs, u8 row) {
    u8 tried[MAX_PARTY_MEMBERS];
    u16 *pWordRegs = g_BattleSlotRegs[row].wordRegs;

    tried[0] = tried[1] = tried[2] = 0;
    pWordRegs[(*ppArgs)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        s32 picked = GameRandomByteRange(0, MAX_PARTY_MEMBERS - 1);
        u8 partySlot = picked;
        u8 isTried = tried[partySlot];
        /* second live copy of the row pointer, as in BattlePickPartySlotInGear */
        u16 *pLoopWordRegs = g_BattleSlotRegs[row].wordRegs;
        u32 flags;

        if (isTried == 0) {
            flags = g_BattleWorkBlock.slots[partySlot].activeEffectFlags1;
            if ((flags & 0x8000) && (flags & 0x4002) == 0) {
                pLoopWordRegs[(*ppArgs)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattleStoreCharSlotFlagsC000ClearCount(BattleCommand **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if ((g_BattleWorkBlock.slots[i].activeEffectFlags1 & 0xC000) == 0) {
            count++;
        }
    }
    g_BattleSlotRegs[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattleStoreActorSlotFlagsC000ClearCount(BattleCommand **ppArgs, u8 row) {
    s32 count = 0;
    s32 i;

    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleTurnState.slotEnabled[i] != 0 && (g_BattleWorkBlock.slots[i].activeEffectFlags1 & 0xC000) == 0 && g_BattleStateWork.slots[i].flags == 0) {
            count++;
        }
    }
    g_BattleSlotRegs[row].byteRegs[(*ppArgs)->operand1] = count;
}
void BattlePickPartySlotByLowestGearHp(BattleCommand **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u32 best = -1;
    s32 bestSlot = 0;
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && g_BattleSlotMenuStatus[i].inGear != 0
            && best >= g_BattleWorkBlock.slots[i].state.hp) {
            best = g_BattleWorkBlock.slots[i].state.hp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRegs[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
void BattlePickActorSlotByLowestHpInGear(BattleCommand **ppArgs, u8 row) {
    u16 *pWordRegs;
    u16 slotMask;
    u32 best = -1;
    s32 bestSlot = 0;
    s32 i;

    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppArgs)->operand2) != 0 && g_BattleSlotMenuStatus[i].inGear != 0
            && best >= g_BattleWorkBlock.slots[i].hp) {
            best = g_BattleWorkBlock.slots[i].hp;
            bestSlot = i;
        }
    }
    slotMask = BattleSlotBitMask(bestSlot);
    pWordRegs = g_BattleSlotRegs[row].wordRegs;
    pWordRegs[(*ppArgs)->operand1] = slotMask;
}
