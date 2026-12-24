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

    if (g_BattleDisplayState->experiencePageActive != 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], namePrims, name);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], labelPrims, label);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], hpPrims, hp);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], mpPrims, mp);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], maxHpPrims, maxHp);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], maxMpPrims, maxMp);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], levelPrims, level);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], etherLevelPrims, etherLevel);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], experiencePrims, experience);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], etherExperiencePrims, etherExperience);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], earnedExperiencePrims, earnedExperience);
            DRAW_PRIM_LIST(g_BattleResultsSlots[i], earnedEtherExperiencePrims, earnedEtherExperience);
        }
    }
}

void BattleEndDrawStatPrims(void) {
    s32 i;

    if (g_BattleDisplayState->statPageActive != 0) {
        DRAW_PRIM_LIST(g_BattleResultsWork, namePrims, name);
        DRAW_PRIM_LIST(g_BattleResultsWork, labelPrims, label);
        DRAW_PRIM_LIST(g_BattleResultsWork, maxHpPrims, maxHp);
        DRAW_PRIM_LIST(g_BattleResultsWork, maxMpPrims, maxMp);
        DRAW_PRIM_LIST(g_BattleResultsWork, maxHpGainPrims, maxHpGain);
        DRAW_PRIM_LIST(g_BattleResultsWork, maxMpGainPrims, maxMpGain);
        for (i = 0; i < BATTLE_END_STAT_ROW_COUNT; i++) {
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleResultsWork->statGainBars[i][g_BattleResultsWork->statBarBuffers[i]]);
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleResultsWork->statBars[i][g_BattleResultsWork->statBarBuffers[i]]);
            BattleAddPrimListToOT(g_BattleResultsWork->statPrims[i], g_BattleResultsWork->statCounts[i],
                                  g_BattleResultsWork->statPrimStarts[i]);
            BattleAddPrimListToOT(g_BattleResultsWork->statGainPrims[i], g_BattleResultsWork->statGainCounts[i],
                                  g_BattleResultsWork->statGainPrimStarts[i]);
        }
    }
    if (g_BattleDisplayState->learnedSkillActive != 0) {
        DRAW_PRIM_LIST(g_BattleResultsWork, namePrims, name);
        for (i = 0; i < 2; i++) {
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleResultsWork->learnedPrims[i][g_BattleResultsWork->learnedBuffers[i]]);
        }
    }
}

void BattleEndDrawSpoilPrims(void) {
    s32 i;

    if (g_BattleDisplayState->spoilsActive != 0) {
        BattleAddPrimListToOT(g_BattleResultsWork->headingPrims[0], BATTLE_END_HEADING_COUNT, g_BattleResultsWork->heading.primStart);
        DRAW_PRIM_LIST(g_BattleResultsWork, goldGainedPrims[0], goldGained);
        DRAW_PRIM_LIST(g_BattleResultsWork, goldTotalPrims[0], goldTotal);
        for (i = 0; i < g_BattleResultsWork->drop.count; i++) {
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleResultsWork->dropNamePrims[i][g_BattleResultsWork->drop.primStart]);
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleResultsWork->dropCountPrims[i][g_BattleResultsWork->drop.primStart]);
        }
        for (i = 0; i < 2; i++) {
            AddPrim(&g_BattleStateWork.pOt[1], &g_BattleResultsWork->titlePrims[i][g_BattleResultsWork->titleBuffer]);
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
        g_BattleResultsSlots[i]->name.count = 0;
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            DRAW_PACKAGE(g_BattleResultsSlots[i], namePrims, name, i + BATTLE_END_SPRITE_PORTRAIT_FIRST, 0x20, i * BATTLE_END_PARTY_ROW_HEIGHT + 0x24);
        }
        g_BattleResultsSlots[i]->name.primStart = g_BattleStateWork.bufferIndex;
    }
}

void BattleEndBuildExperienceLabels(void) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleResultsSlots[i]->label.count = 0;
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            for (j = 0; j < BATTLE_END_ROW_LABEL_COUNT; j++) {
                DRAW_PACKAGE(g_BattleResultsSlots[i], labelPrims, label, g_BattleResultsLabelSprites[j],
                             g_BattleResultsLabelXs[j], g_BattleResultsLabelYs[j] + i * BATTLE_END_PARTY_ROW_HEIGHT);
            }
            if (g_BattleResultsSlots[0]->showEtherExperience != 0) {
                DRAW_PACKAGE(g_BattleResultsSlots[i], labelPrims, label, 0xE8, 0x88, i * BATTLE_END_PARTY_ROW_HEIGHT + 0x20);
                DRAW_PACKAGE(g_BattleResultsSlots[i], labelPrims, label, 0xE9, 0x88, i * BATTLE_END_PARTY_ROW_HEIGHT + 0x28);
                SetShadeTex(&g_BattleResultsSlots[i]->labelPrims[(g_BattleResultsSlots[i]->label.count - 2) * 2 + g_BattleStateWork.bufferIndex], 0);
                setRGB0(&g_BattleResultsSlots[i]->labelPrims[(g_BattleResultsSlots[i]->label.count - 2) * 2 + g_BattleStateWork.bufferIndex], 0x80, 0x40, 0x40);
                SetShadeTex(&g_BattleResultsSlots[i]->labelPrims[(g_BattleResultsSlots[i]->label.count - 1) * 2 + g_BattleStateWork.bufferIndex], 0);
                setRGB0(&g_BattleResultsSlots[i]->labelPrims[(g_BattleResultsSlots[i]->label.count - 1) * 2 + g_BattleStateWork.bufferIndex], 0x40, 0x80, 0x40);
            }
        }
        g_BattleResultsSlots[i]->label.primStart = g_BattleStateWork.bufferIndex;
    }
}

void BattleEndBuildPointDigits(void) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleResultsSlots[i]->hp.count = 0;
        g_BattleResultsSlots[i]->mp.count = 0;
        g_BattleResultsSlots[i]->maxHp.count = 0;
        g_BattleResultsSlots[i]->maxMp.count = 0;
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            BattleParseNumberToDigits(g_BattleStateWork.work.slots[i].hp);
            for (j = 0; j < 3; j++) {
                if (g_BattleNumberDigits[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleResultsSlots[i], hpPrims, hp, g_BattleNumberDigits[6 + j], (9 + j) * 8,
                                 i * BATTLE_END_PARTY_ROW_HEIGHT + 0x20);
                }
            }
            g_BattleResultsSlots[i]->hp.primStart = g_BattleStateWork.bufferIndex;
            BattleParseNumberToDigits(g_BattleStateWork.work.slots[i].mp);
            for (j = 0; j < 2; j++) {
                if (g_BattleNumberDigits[7 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleResultsSlots[i], mpPrims, mp, g_BattleNumberDigits[7 + j], (10 + j) * 8,
                                 i * BATTLE_END_PARTY_ROW_HEIGHT + 0x28);
                }
            }
            g_BattleResultsSlots[i]->mp.primStart = g_BattleStateWork.bufferIndex;
            BattleParseNumberToDigits(g_BattleStateWork.work.maxPoints[i].hp);
            for (j = 0; j < 3; j++) {
                if (g_BattleNumberDigits[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleResultsSlots[i], maxHpPrims, maxHp, g_BattleNumberDigits[6 + j],
                                 (13 + j) * 8, i * BATTLE_END_PARTY_ROW_HEIGHT + 0x20);
                }
            }
            g_BattleResultsSlots[i]->maxHp.primStart = g_BattleStateWork.bufferIndex;
            BattleParseNumberToDigits(g_BattleStateWork.work.maxPoints[i].mp);
            for (j = 0; j < 2; j++) {
                if (g_BattleNumberDigits[7 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleResultsSlots[i], maxMpPrims, maxMp, g_BattleNumberDigits[7 + j],
                                 (14 + j) * 8, i * BATTLE_END_PARTY_ROW_HEIGHT + 0x28);
                }
            }
            g_BattleResultsSlots[i]->maxMp.primStart = g_BattleStateWork.bufferIndex;
        }
    }
}

void BattleEndBuildLevelDigits(u8 showNewLevels) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleResultsSlots[i]->level.count = 0;
        g_BattleResultsSlots[i]->etherLevel.count = 0;
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            if (showNewLevels == 0) {
                BattleParseNumberToDigits(g_BattleSlotMenuStatus[i].level);
            } else {
                BattleParseNumberToDigits(g_GameState.characters[g_BattleStateWork.work.characterIds[i]].level);
            }
            for (j = 0; j < 3; j++) {
                if (g_BattleNumberDigits[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleResultsSlots[i], levelPrims, level, g_BattleNumberDigits[6 + j],
                                 (18 + j) * 8, i * BATTLE_END_PARTY_ROW_HEIGHT + 0x20);
                }
            }
            g_BattleResultsSlots[i]->level.primStart = g_BattleStateWork.bufferIndex;
            if (g_BattleResultsSlots[0]->showEtherExperience != 0) {
                if (showNewLevels == 0) {
                    BattleParseNumberToDigits(g_BattleSlotMenuStatus[i].etherLevel);
                } else {
                    BattleParseNumberToDigits(g_GameState.characters[g_BattleStateWork.work.characterIds[i]].etherLevel);
                }
                for (j = 0; j < 3; j++) {
                    if (g_BattleNumberDigits[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                        DRAW_PACKAGE(g_BattleResultsSlots[i], etherLevelPrims, etherLevel,
                                     g_BattleNumberDigits[6 + j], (18 + j) * 8, i * BATTLE_END_PARTY_ROW_HEIGHT + 0x28);
                    }
                }
                g_BattleResultsSlots[i]->etherLevel.primStart = g_BattleStateWork.bufferIndex;
                for (j = 0; j < g_BattleResultsSlots[i]->level.count; j++) {
                    SetShadeTex(&g_BattleResultsSlots[i]->levelPrims[j * 2 + g_BattleStateWork.bufferIndex], 0);
                    setRGB0(&g_BattleResultsSlots[i]->levelPrims[j * 2 + g_BattleStateWork.bufferIndex], 0x80, 0x40, 0x40);
                }
                for (j = 0; j < g_BattleResultsSlots[i]->etherLevel.count; j++) {
                    SetShadeTex(&g_BattleResultsSlots[i]->etherLevelPrims[j * 2 + g_BattleStateWork.bufferIndex], 0);
                    setRGB0(&g_BattleResultsSlots[i]->etherLevelPrims[j * 2 + g_BattleStateWork.bufferIndex], 0x40, 0x80, 0x40);
                }
            }
        }
    }
}

void BattleEndBuildExperienceDigits(void) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleResultsSlots[i]->experience.count = 0;
        g_BattleResultsSlots[i]->etherExperience.count = 0;
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            BattleParseNumberToDigits(g_BattleStateWork.work.shownExperience[i][0]);
            for (j = 0; j < 8; j++) {
                if (g_BattleNumberDigits[1 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleResultsSlots[i], experiencePrims, experience, g_BattleNumberDigits[1 + j], (22 + j) * 8,
                                 i * BATTLE_END_PARTY_ROW_HEIGHT + 0x20);
                }
            }
            g_BattleResultsSlots[i]->experience.primStart = g_BattleStateWork.bufferIndex;
            if (g_BattleResultsSlots[0]->showEtherExperience != 0) {
                BattleParseNumberToDigits(g_BattleStateWork.work.shownExperience[i][1]);
                for (j = 0; j < 8; j++) {
                    if (g_BattleNumberDigits[1 + j] != BATTLE_VALUE_DIGIT_NONE) {
                        DRAW_PACKAGE(g_BattleResultsSlots[i], etherExperiencePrims, etherExperience, g_BattleNumberDigits[1 + j], (22 + j) * 8,
                                     i * BATTLE_END_PARTY_ROW_HEIGHT + 0x28);
                    }
                }
                g_BattleResultsSlots[i]->etherExperience.primStart = g_BattleStateWork.bufferIndex;
            }
        }
    }
}

void BattleEndBuildEarnedExperienceDigits(void) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleResultsSlots[i]->earnedExperience.count = 0;
        g_BattleResultsSlots[i]->earnedEtherExperience.count = 0;
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            BattleParseNumberToDigits(g_BattleStateWork.work.earnedExperience[i][0]);
            for (j = 0; j < 7; j++) {
                if (g_BattleNumberDigits[2 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    DRAW_PACKAGE(g_BattleResultsSlots[i], earnedExperiencePrims, earnedExperience, g_BattleNumberDigits[2 + j], (31 + j) * 8,
                                 i * BATTLE_END_PARTY_ROW_HEIGHT + 0x20);
                }
            }
            g_BattleResultsSlots[i]->earnedExperience.primStart = g_BattleStateWork.bufferIndex;
            if (g_BattleResultsSlots[0]->showEtherExperience != 0) {
                BattleParseNumberToDigits(g_BattleStateWork.work.earnedExperience[i][1]);
                for (j = 0; j < 7; j++) {
                    if (g_BattleNumberDigits[2 + j] != BATTLE_VALUE_DIGIT_NONE) {
                        DRAW_PACKAGE(g_BattleResultsSlots[i], earnedEtherExperiencePrims, earnedEtherExperience, g_BattleNumberDigits[2 + j], (31 + j) * 8,
                                     i * BATTLE_END_PARTY_ROW_HEIGHT + 0x28);
                    }
                }
                g_BattleResultsSlots[i]->earnedEtherExperience.primStart = g_BattleStateWork.bufferIndex;
            }
        }
    }
}
