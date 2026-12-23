#include "common.h"
#include "psyq/libgpu.h"
#include "system/kernel.h"
#include "main/game.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "battle/state.h"
#include "battle/menu.h"
#include "battle_end/results.h"

#define DRAW_PRIM_LIST(pBlock, prims, list) \
    BattleAddPrimListToOT((pBlock)->prims, (pBlock)->list.count, (pBlock)->list.primStart)

void BattleEndDrawExperiencePrims(void) {
    s32 i;

    if (g_BattleDisplayState->effectTimersActive != 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], namePrims, name);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], labelPrims, label);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], hpPrims, hp);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], mpPrims, mp);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], maxHpPrims, maxHp);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], maxMpPrims, maxMp);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], levelPrims, level);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], etherLevelPrims, etherLevel);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], experiencePrims, experience);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], etherExperiencePrims, etherExperience);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], earnedExperiencePrims, earnedExperience);
            DRAW_PRIM_LIST(g_BattleEffectTimerSlots[i], earnedEtherExperiencePrims, earnedEtherExperience);
        }
    }
}

void BattleEndDrawStatPrims(void) {
    s32 i;

    if (g_BattleDisplayState->unkA1 != 0) {
        DRAW_PRIM_LIST(g_BattleStatPanel, namePrims, name);
        DRAW_PRIM_LIST(g_BattleStatPanel, labelPrims, label);
        DRAW_PRIM_LIST(g_BattleStatPanel, maxHpPrims, maxHp);
        DRAW_PRIM_LIST(g_BattleStatPanel, maxMpPrims, maxMp);
        DRAW_PRIM_LIST(g_BattleStatPanel, maxHpGainPrims, maxHpGain);
        DRAW_PRIM_LIST(g_BattleStatPanel, maxMpGainPrims, maxMpGain);
        for (i = 0; i < BATTLE_END_STAT_ROW_COUNT; i++) {
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleStatPanel->statGainBars[i][g_BattleStatPanel->statBarBuffers[i]]);
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleStatPanel->statBars[i][g_BattleStatPanel->statBarBuffers[i]]);
            BattleAddPrimListToOT(g_BattleStatPanel->statPrims[i], g_BattleStatPanel->statCounts[i],
                                  g_BattleStatPanel->statPrimStarts[i]);
            BattleAddPrimListToOT(g_BattleStatPanel->statGainPrims[i], g_BattleStatPanel->statGainCounts[i],
                                  g_BattleStatPanel->statGainPrimStarts[i]);
        }
    }
    if (g_BattleDisplayState->unk8F != 0) {
        DRAW_PRIM_LIST(g_BattleStatPanel, namePrims, name);
        for (i = 0; i < 2; i++) {
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleStatPanel->unk34B0[i][g_BattleStatPanel->unk3A88[i]]);
        }
    }
}

void BattleEndDrawSpoilPrims(void) {
    s32 i;

    if (g_BattleDisplayState->unkAC != 0) {
        BattleAddPrimListToOT(g_BattleStatPanel->unk2D30, 7, g_BattleStatPanel->unk3A80);
        DRAW_PRIM_LIST(g_BattleStatPanel, unk2F60, unk3A81);
        DRAW_PRIM_LIST(g_BattleStatPanel, unk3140, unk3A83);
        for (i = 0; i < g_BattleStatPanel->spoilCount; i++) {
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleStatPanel->spoilNamePrims[i][g_BattleStatPanel->spoilBuffer]);
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleStatPanel->spoilCountPrims[i][g_BattleStatPanel->spoilBuffer]);
        }
        for (i = 0; i < 2; i++) {
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleStatPanel->unk3410[i][g_BattleStatPanel->unk3A87]);
        }
    }
}

void BattleEndDrawResultPrims(void) {
    BattleEndDrawExperiencePrims();
    BattleEndDrawStatPrims();
    BattleEndDrawSpoilPrims();
}

void BattleEndBuildNameSprites(void) {
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleEffectTimerSlots[i]->name.count = 0;
        if (g_BattleStateWork.slots[i].actorId != 0x7F) {
            DRAW_PACKAGE(g_BattleEffectTimerSlots[i], namePrims, name, i + 0xFC, 0x20, i * 0x20 + 0x24);
        }
        g_BattleEffectTimerSlots[i]->name.primStart = g_BattleStateWork.bufferIndex;
    }
}

void BattleEndBuildExperienceLabels(void) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleEffectTimerSlots[i]->label.count = 0;
        if (g_BattleStateWork.slots[i].actorId != 0x7F) {
            for (j = 0; j < 18; j++) {
                DRAW_PACKAGE(g_BattleEffectTimerSlots[i], labelPrims, label, g_BattleResultsLabelSprites[j],
                             g_BattleResultsLabelXs[j], g_BattleResultsLabelYs[j] + i * 0x20);
            }
            if (g_BattleEffectTimerSlots[0]->showEtherExperience != 0) {
                DRAW_PACKAGE(g_BattleEffectTimerSlots[i], labelPrims, label, 0xE8, 0x88, i * 0x20 + 0x20);
                DRAW_PACKAGE(g_BattleEffectTimerSlots[i], labelPrims, label, 0xE9, 0x88, i * 0x20 + 0x28);
                SetShadeTex(&g_BattleEffectTimerSlots[i]->labelPrims[(g_BattleEffectTimerSlots[i]->label.count - 2) * 2 + g_BattleStateWork.bufferIndex], 0);
                setRGB0(&g_BattleEffectTimerSlots[i]->labelPrims[(g_BattleEffectTimerSlots[i]->label.count - 2) * 2 + g_BattleStateWork.bufferIndex], 0x80, 0x40, 0x40);
                SetShadeTex(&g_BattleEffectTimerSlots[i]->labelPrims[(g_BattleEffectTimerSlots[i]->label.count - 1) * 2 + g_BattleStateWork.bufferIndex], 0);
                setRGB0(&g_BattleEffectTimerSlots[i]->labelPrims[(g_BattleEffectTimerSlots[i]->label.count - 1) * 2 + g_BattleStateWork.bufferIndex], 0x40, 0x80, 0x40);
            }
        }
        g_BattleEffectTimerSlots[i]->label.primStart = g_BattleStateWork.bufferIndex;
    }
}

void BattleEndBuildPointDigits(void) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleEffectTimerSlots[i]->hp.count = 0;
        g_BattleEffectTimerSlots[i]->mp.count = 0;
        g_BattleEffectTimerSlots[i]->maxHp.count = 0;
        g_BattleEffectTimerSlots[i]->maxMp.count = 0;
        if (g_BattleStateWork.slots[i].actorId != 0x7F) {
            BattleParseNumberToDigits(g_BattleStateWork.work.slots[i].hp);
            for (j = 0; j < 3; j++) {
                if (BATTLE_END_NUMBER_DIGITS[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleEffectTimerSlots[i], hpPrims, hp, BATTLE_END_NUMBER_DIGITS[6 + j], (9 + j) * 8,
                                 i * 0x20 + 0x20);
                }
            }
            g_BattleEffectTimerSlots[i]->hp.primStart = g_BattleStateWork.bufferIndex;
            BattleParseNumberToDigits(g_BattleStateWork.work.slots[i].mp);
            for (j = 0; j < 2; j++) {
                if (BATTLE_END_NUMBER_DIGITS[7 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleEffectTimerSlots[i], mpPrims, mp, BATTLE_END_NUMBER_DIGITS[7 + j], (10 + j) * 8,
                                 i * 0x20 + 0x28);
                }
            }
            g_BattleEffectTimerSlots[i]->mp.primStart = g_BattleStateWork.bufferIndex;
            BattleParseNumberToDigits(g_BattleStateWork.work.maxPoints[i].hp);
            for (j = 0; j < 3; j++) {
                if (BATTLE_END_NUMBER_DIGITS[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleEffectTimerSlots[i], maxHpPrims, maxHp, BATTLE_END_NUMBER_DIGITS[6 + j],
                                 (13 + j) * 8, i * 0x20 + 0x20);
                }
            }
            g_BattleEffectTimerSlots[i]->maxHp.primStart = g_BattleStateWork.bufferIndex;
            BattleParseNumberToDigits(g_BattleStateWork.work.maxPoints[i].mp);
            for (j = 0; j < 2; j++) {
                if (BATTLE_END_NUMBER_DIGITS[7 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleEffectTimerSlots[i], maxMpPrims, maxMp, BATTLE_END_NUMBER_DIGITS[7 + j],
                                 (14 + j) * 8, i * 0x20 + 0x28);
                }
            }
            g_BattleEffectTimerSlots[i]->maxMp.primStart = g_BattleStateWork.bufferIndex;
        }
    }
}

void BattleEndBuildLevelDigits(u8 showNewLevels) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleEffectTimerSlots[i]->level.count = 0;
        g_BattleEffectTimerSlots[i]->etherLevel.count = 0;
        if (g_BattleStateWork.slots[i].actorId != 0x7F) {
            if (showNewLevels == 0) {
                BattleParseNumberToDigits(BATTLE_END_SLOT_STATUS[i].level);
            } else {
                BattleParseNumberToDigits(g_GameState.characters[g_BattleStateWork.work.characterIds[i]].level);
            }
            for (j = 0; j < 3; j++) {
                if (BATTLE_END_NUMBER_DIGITS[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleEffectTimerSlots[i], levelPrims, level, BATTLE_END_NUMBER_DIGITS[6 + j],
                                 (18 + j) * 8, i * 0x20 + 0x20);
                }
            }
            g_BattleEffectTimerSlots[i]->level.primStart = g_BattleStateWork.bufferIndex;
            if (g_BattleEffectTimerSlots[0]->showEtherExperience != 0) {
                if (showNewLevels == 0) {
                    BattleParseNumberToDigits(BATTLE_END_SLOT_STATUS[i].etherLevel);
                } else {
                    BattleParseNumberToDigits(g_GameState.characters[g_BattleStateWork.work.characterIds[i]].etherLevel);
                }
                for (j = 0; j < 3; j++) {
                    if (BATTLE_END_NUMBER_DIGITS[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                        DRAW_PACKAGE(g_BattleEffectTimerSlots[i], etherLevelPrims, etherLevel,
                                     BATTLE_END_NUMBER_DIGITS[6 + j], (18 + j) * 8, i * 0x20 + 0x28);
                    }
                }
                g_BattleEffectTimerSlots[i]->etherLevel.primStart = g_BattleStateWork.bufferIndex;
                for (j = 0; j < g_BattleEffectTimerSlots[i]->level.count; j++) {
                    SetShadeTex(&g_BattleEffectTimerSlots[i]->levelPrims[j * 2 + g_BattleStateWork.bufferIndex], 0);
                    setRGB0(&g_BattleEffectTimerSlots[i]->levelPrims[j * 2 + g_BattleStateWork.bufferIndex], 0x80, 0x40, 0x40);
                }
                for (j = 0; j < g_BattleEffectTimerSlots[i]->etherLevel.count; j++) {
                    SetShadeTex(&g_BattleEffectTimerSlots[i]->etherLevelPrims[j * 2 + g_BattleStateWork.bufferIndex], 0);
                    setRGB0(&g_BattleEffectTimerSlots[i]->etherLevelPrims[j * 2 + g_BattleStateWork.bufferIndex], 0x40, 0x80, 0x40);
                }
            }
        }
    }
}

void BattleEndBuildExperienceDigits(void) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleEffectTimerSlots[i]->experience.count = 0;
        g_BattleEffectTimerSlots[i]->etherExperience.count = 0;
        if (g_BattleStateWork.slots[i].actorId != 0x7F) {
            BattleParseNumberToDigits(g_BattleStateWork.work.shownExperience[i][0]);
            for (j = 0; j < 8; j++) {
                if (BATTLE_END_NUMBER_DIGITS[1 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleEffectTimerSlots[i], experiencePrims, experience, BATTLE_END_NUMBER_DIGITS[1 + j], (22 + j) * 8,
                                 i * 0x20 + 0x20);
                }
            }
            g_BattleEffectTimerSlots[i]->experience.primStart = g_BattleStateWork.bufferIndex;
            if (g_BattleEffectTimerSlots[0]->showEtherExperience != 0) {
                BattleParseNumberToDigits(g_BattleStateWork.work.shownExperience[i][1]);
                for (j = 0; j < 8; j++) {
                    if (BATTLE_END_NUMBER_DIGITS[1 + j] != BATTLE_VALUE_DIGIT_NONE) {
                        DRAW_PACKAGE(g_BattleEffectTimerSlots[i], etherExperiencePrims, etherExperience, BATTLE_END_NUMBER_DIGITS[1 + j], (22 + j) * 8,
                                     i * 0x20 + 0x28);
                    }
                }
                g_BattleEffectTimerSlots[i]->etherExperience.primStart = g_BattleStateWork.bufferIndex;
            }
        }
    }
}

void BattleEndBuildEarnedExperienceDigits(void) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleEffectTimerSlots[i]->earnedExperience.count = 0;
        g_BattleEffectTimerSlots[i]->earnedEtherExperience.count = 0;
        if (g_BattleStateWork.slots[i].actorId != 0x7F) {
            BattleParseNumberToDigits(g_BattleStateWork.work.earnedExperience[i][0]);
            for (j = 0; j < 7; j++) {
                if (BATTLE_END_NUMBER_DIGITS[2 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleEffectTimerSlots[i], earnedExperiencePrims, earnedExperience, BATTLE_END_NUMBER_DIGITS[2 + j], (31 + j) * 8,
                                 i * 0x20 + 0x20);
                }
            }
            g_BattleEffectTimerSlots[i]->earnedExperience.primStart = g_BattleStateWork.bufferIndex;
            if (g_BattleEffectTimerSlots[0]->showEtherExperience != 0) {
                BattleParseNumberToDigits(g_BattleStateWork.work.earnedExperience[i][1]);
                for (j = 0; j < 7; j++) {
                    if (BATTLE_END_NUMBER_DIGITS[2 + j] != BATTLE_VALUE_DIGIT_NONE) {
                        DRAW_PACKAGE(g_BattleEffectTimerSlots[i], earnedEtherExperiencePrims, earnedEtherExperience, BATTLE_END_NUMBER_DIGITS[2 + j], (31 + j) * 8,
                                     i * 0x20 + 0x28);
                    }
                }
                g_BattleEffectTimerSlots[i]->earnedEtherExperience.primStart = g_BattleStateWork.bufferIndex;
            }
        }
    }
}
