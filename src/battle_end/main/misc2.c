#include "common.h"
#include "psyq/libgpu.h"
#include "system/sound.h"
#include "main/game.h"
#include "battle/actor.h"
#include "battle/state.h"
#include "battle/menu.h"
#include "battle_end/results.h"

extern u8 g_BattleResumeAudioFadePending;

void BattleEndInitStatBarPolys(POLY_G4* pPolys, u8 mode) {
    POLY_G4* pPoly;
    u8 rgb[3];
    s32 i;

    switch (mode) {
    case 0:
        rgb[0] = 0xFF;
        rgb[1] = 0x80;
        rgb[2] = 0x80;
        break;
    case 1:
        rgb[0] = 0x80;
        rgb[1] = 0xFF;
        rgb[2] = 0x80;
        break;
    case BATTLE_END_BAR_COLOR_GAIN:
        rgb[0] = 0xFF;
        rgb[1] = 0;
        rgb[2] = 0;
        break;
    case BATTLE_END_BAR_COLOR_LOSS:
        rgb[0] = 0;
        rgb[1] = 0;
        rgb[2] = 0xFF;
        break;
    }
    for (i = 0; i < 2; i++) {
        pPoly = &pPolys[i];
        SetPolyG4(pPoly);
        pPoly->r0 = rgb[0];
        pPoly->g0 = rgb[1];
        pPoly->b0 = rgb[2];
        pPoly->r1 = rgb[0];
        pPoly->g1 = rgb[1];
        pPoly->b1 = rgb[2];
        pPoly->r2 = 0;
        pPoly->g2 = 0;
        pPoly->b2 = 0;
        pPoly->r3 = 0;
        pPoly->g3 = 0;
        pPoly->b3 = 0;
    }
}

void BattleEndTintSprites(POLY_FT4* pPolys, u8 mode, u8 count, u8 startIndex) {
    POLY_FT4* pPoly;
    u8 rgb[3];
    s32 i;

    rgb[1] = 0x40;
    if (mode == 0) {
        rgb[0] = 0x80;
        rgb[2] = 0x40;
    } else {
        rgb[0] = 0x40;
        rgb[2] = 0x80;
    }
    for (i = 0; i < count; i++) {
        pPoly = &pPolys[startIndex + i * 2];
        SetShadeTex(pPoly, 0);
        pPoly->r0 = rgb[0];
        pPoly->g0 = rgb[1];
        pPoly->b0 = rgb[2];
    }
}

void BattleEndSetStatBarValues(u8 from, u8 to, s32 max) {
    s32 gain;

    g_BattleStatBarFrom = from;
    g_BattleStatBarTo = to;
    gain = to - from;
    g_BattleStatBarGain = gain;
    g_BattleStatBarWidth = BATTLE_END_STAT_BAR_WIDTH_X100 * (100 * from / max) / 10000;
    if (gain >= 0) {
        g_BattleStatBarGainColor = BATTLE_END_BAR_COLOR_GAIN;
        g_BattleStatBarSignSprite = BATTLE_END_SPRITE_GAIN_SIGN;
    } else {
        g_BattleStatBarGainColor = BATTLE_END_BAR_COLOR_LOSS;
        g_BattleStatBarSignSprite = BATTLE_END_SPRITE_LOSS_SIGN;
        g_BattleStatBarGain = from - to;
    }
    g_BattleStatBarGainWidth = BATTLE_END_STAT_BAR_WIDTH_X100 * (100 * g_BattleStatBarGain / max) / 10000;
}

// A slot's row of one of the work block's two stat tables, as an array.
static inline u8* BattleEndGetSlotStats(BattleStatSnapshot* pTable, s32 slot) {
    return (u8*)&pTable[slot];
}

s32 BattleEndGetMaxStat(u8 slot) {
    u8* pStats;
    u8* pNewStats;
    u8 max;
    s32 i;

    max = 0;
    pStats = BattleEndGetSlotStats(g_BattleStateWork.work.stats, slot);
    pNewStats = BattleEndGetSlotStats(g_BattleStateWork.work.levelUpStats, slot);
    for (i = 0; i < BATTLE_END_STAT_ROW_COUNT; i++) {
        if (pStats[i] >= max) {
            max = pStats[i];
        }
        if (pNewStats[i] >= max) {
            max = pNewStats[i];
        }
    }
    return max;
}

void BattleEndBuildStatLabels(u8 slot) {
    struct {
        s16 r;
        s16 g;
        s16 b;
    } colors[2];
    s32 i;
    s32 j;
    s32 first;

    colors[0].r = 0x80;
    colors[0].g = 0x40;
    colors[0].b = 0x40;
    colors[1].r = 0x40;
    colors[1].g = 0x40;
    colors[1].b = 0x40;
    g_BattleResultsWork->name.count =
        BattleDrawSpritePackage(slot + 0xFC, g_BattleResultsWork->namePrims, 0x3E, 0xA4);
    g_BattleResultsWork->name.primStart = g_BattleStateWork.bufferIndex;
    g_BattleResultsWork->label.count = 0;
    for (i = 0; i < 27; i++) {
        first = g_BattleResultsWork->label.count;
        if (g_BattleStatLabels[i * BATTLE_STAT_LABEL_SIZE] != 0xFF) {
            DRAW_PACKAGE(g_BattleResultsWork, labelPrims, label, g_BattleStatLabels[i * BATTLE_STAT_LABEL_SIZE],
                         g_BattleStatLabelXs[i], g_BattleStatLabelYs[i]);
            if (g_BattleStatLabels[i * BATTLE_STAT_LABEL_SIZE + 1] != 0) {
                for (j = first; j < g_BattleResultsWork->label.count; j++) {
                    SetShadeTex(&g_BattleResultsWork->labelPrims[j * 2 + g_BattleStateWork.bufferIndex], 0);
                    setRGB0(&g_BattleResultsWork->labelPrims[j * 2 + g_BattleStateWork.bufferIndex],
                            (g_BattleStatLabels[i * BATTLE_STAT_LABEL_SIZE + 2] + colors)->r,
                            (g_BattleStatLabels[i * BATTLE_STAT_LABEL_SIZE + 2] + colors)->g,
                            (g_BattleStatLabels[i * BATTLE_STAT_LABEL_SIZE + 2] + colors)->b);
                }
            }
        }
    }
    g_BattleResultsWork->label.primStart = g_BattleStateWork.bufferIndex;
}

void BattleEndBuildMaxHpDigits(u8 slot) {
    s32 i;

    g_BattleResultsWork->maxHp.count = 0;
    g_BattleResultsWork->maxMp.count = 0;
    g_BattleResultsWork->maxHpGain.count = 0;
    g_BattleResultsWork->maxMpGain.count = 0;
    BattleParseNumberToDigits(g_BattleStateWork.work.maxPoints[slot].hp);
    for (i = 0; i < 3; i++) {
        if (g_BattleNumberDigits[6 + i] != BATTLE_VALUE_DIGIT_NONE) {
            DRAW_PACKAGE(g_BattleResultsWork, maxHpPrims, maxHp, g_BattleNumberDigits[6 + i], (23 + i) * 8, 0x80);
        }
    }
    g_BattleResultsWork->maxHp.primStart = g_BattleStateWork.bufferIndex;
}

void BattleEndBuildMaxMpDigits(u8 slot) {
    s32 i;

    BattleParseNumberToDigits(g_BattleStateWork.work.maxPoints[slot].mp);
    for (i = 0; i < 2; i++) {
        if (g_BattleNumberDigits[7 + i] != BATTLE_VALUE_DIGIT_NONE) {
            DRAW_PACKAGE(g_BattleResultsWork, maxMpPrims, maxMp, g_BattleNumberDigits[7 + i], (24 + i) * 8, 0x88);
        }
    }
    g_BattleResultsWork->maxMp.primStart = g_BattleStateWork.bufferIndex;
}

void BattleEndBuildMaxHpGainDigits(u8 slot) {
    s32 oldMax;
    s32 newMax;
    s32 gain;
    s32 sprite;
    s32 x; // 16.16
    s32 i;

    oldMax = g_BattleStateWork.work.maxPoints[slot].hp;
    newMax = g_GameState.characters[g_BattleStateWork.work.characterIds[slot]].maxHp;
    gain = newMax - oldMax;
    sprite = BATTLE_END_SPRITE_GAIN_SIGN;
    if (gain < 0) {
        sprite = BATTLE_END_SPRITE_LOSS_SIGN;
        gain = oldMax - newMax;
    }
    if (gain != 0) {
        g_BattleResultsWork->maxHpGain.count =
            BattleDrawSpritePackage(sprite, g_BattleResultsWork->maxHpGainPrims, 0xD8, 0x80);
        BattleParseNumberToDigits(gain);
        for (i = 0, x = 0xE0 << 16; i < 3; i++) {
            if (g_BattleNumberDigits[6 + i] != BATTLE_VALUE_DIGIT_NONE) {
                DRAW_PACKAGE(g_BattleResultsWork, maxHpGainPrims, maxHpGain, g_BattleNumberDigits[6 + i], x >> 16, 0x80);
                x += 8 << 16;
            }
        }
        for (i = 0; i < g_BattleResultsWork->maxHpGain.count; i++) {
            SetShadeTex(&g_BattleResultsWork->maxHpGainPrims[i * 2 + g_BattleStateWork.bufferIndex], 0);
            setRGB0(&g_BattleResultsWork->maxHpGainPrims[i * 2 + g_BattleStateWork.bufferIndex], 0x80, 0x40, 0x40);
        }
        g_BattleResultsWork->maxHpGain.primStart = g_BattleStateWork.bufferIndex;
    }
}

void BattleEndBuildMaxMpGainDigits(u8 slot) {
    s32 oldMax;
    s32 newMax;
    s32 gain;
    s32 sprite;
    s32 x; // 16.16
    s32 i;

    oldMax = g_BattleStateWork.work.maxPoints[slot].mp;
    newMax = g_GameState.characters[g_BattleStateWork.work.characterIds[slot]].maxMp;
    gain = newMax - oldMax;
    sprite = BATTLE_END_SPRITE_GAIN_SIGN;
    if (gain < 0) {
        sprite = BATTLE_END_SPRITE_LOSS_SIGN;
        gain = oldMax - newMax;
    }
    if (gain != 0) {
        g_BattleResultsWork->maxMpGain.count =
            BattleDrawSpritePackage(sprite, g_BattleResultsWork->maxMpGainPrims, 0xD8, 0x88);
        BattleParseNumberToDigits(gain);
        for (i = 0, x = 0xE0 << 16; i < 2; i++) {
            if (g_BattleNumberDigits[7 + i] != BATTLE_VALUE_DIGIT_NONE) {
                DRAW_PACKAGE(g_BattleResultsWork, maxMpGainPrims, maxMpGain, g_BattleNumberDigits[7 + i], x >> 16, 0x88);
                x += 8 << 16;
            }
        }
        for (i = 0; i < g_BattleResultsWork->maxMpGain.count; i++) {
            SetShadeTex(&g_BattleResultsWork->maxMpGainPrims[i * 2 + g_BattleStateWork.bufferIndex], 0);
            setRGB0(&g_BattleResultsWork->maxMpGainPrims[i * 2 + g_BattleStateWork.bufferIndex], 0x80, 0x40, 0x40);
        }
        g_BattleResultsWork->maxMpGain.primStart = g_BattleStateWork.bufferIndex;
    }
}

void BattleEndBuildPointGainSprites(u8 slot) {
    BattleEndBuildMaxHpDigits(slot);
    BattleEndBuildMaxMpDigits(slot);
    BattleEndBuildMaxHpGainDigits(slot);
    BattleEndBuildMaxMpGainDigits(slot);
}

void BattleEndBuildStatRows(u8 slot) {
    s32 max;
    s32 gainX;
    s32 drawn;
    s32 i;
    s32 j;
    s32 index = slot;
    u8* pStats;
    u8* pNewStats;

    max = BattleEndGetMaxStat(index);
    for (i = 0; i < BATTLE_END_STAT_ROW_COUNT; i++) {
        pStats = BattleEndGetSlotStats(g_BattleStateWork.work.stats, index);
        pNewStats = BattleEndGetSlotStats(g_BattleStateWork.work.levelUpStats, index);
        g_BattleResultsWork->statCounts[i] = 0;
        g_BattleResultsWork->statGainCounts[i] = 0;
        BattleEndSetStatBarValues(pStats[i],
                      pNewStats[i], max);
        BattleEndInitStatBarPolys(g_BattleResultsWork->statBars[i], 0);
        BattleEndInitStatBarPolys(g_BattleResultsWork->statGainBars[i], g_BattleStatBarGainColor);
        setXY4(&g_BattleResultsWork->statBars[i][g_BattleStateWork.bufferIndex], 0x78, 0x92 + i * 8,
               g_BattleStatBarWidth + 0x78, 0x92 + i * 8, 0x78, 0x98 + i * 8, g_BattleStatBarWidth + 0x78,
               0x98 + i * 8);
        if (g_BattleStatBarGainColor == BATTLE_END_BAR_COLOR_GAIN) {
            gainX = g_BattleStatBarWidth + 0x78;
        } else {
            gainX = g_BattleStatBarWidth + 0x78 - g_BattleStatBarGainWidth;
        }
        setXY4(&g_BattleResultsWork->statGainBars[i][g_BattleStateWork.bufferIndex], gainX, 0x92 + i * 8,
               gainX + g_BattleStatBarGainWidth, 0x92 + i * 8, gainX, 0x98 + i * 8,
               gainX + g_BattleStatBarGainWidth, 0x98 + i * 8);
        g_BattleResultsWork->statBarBuffers[i] = g_BattleStateWork.bufferIndex;
        BattleParseNumberToDigits(g_BattleStatBarFrom);
        for (j = 0; j < 3; j++) {
            if (g_BattleNumberDigits[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                g_BattleResultsWork->statCounts[i] += BattleDrawSpritePackage(g_BattleNumberDigits[6 + j],
                    &g_BattleResultsWork->statPrims[i][g_BattleResultsWork->statCounts[i] * 2], (23 + j) * 8, 0x90 + i * 8);
            }
        }
        g_BattleResultsWork->statPrimStarts[i] = g_BattleStateWork.bufferIndex;
        if (g_BattleStatBarGain != 0) {
            g_BattleResultsWork->statGainCounts[i] = BattleDrawSpritePackage(g_BattleStatBarSignSprite,
                g_BattleResultsWork->statGainPrims[i], 0xD8, 0x90 + i * 8);
            BattleParseNumberToDigits(g_BattleStatBarGain);
            for (j = 0, drawn = 0; j < 3; j++) {
                if (g_BattleNumberDigits[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    g_BattleResultsWork->statGainCounts[i] += BattleDrawSpritePackage(g_BattleNumberDigits[6 + j],
                        &g_BattleResultsWork->statGainPrims[i][g_BattleResultsWork->statGainCounts[i] * 2], (28 + drawn) * 8,
                        0x90 + i * 8);
                    drawn++;
                }
            }
            BattleEndTintSprites(g_BattleResultsWork->statGainPrims[i], g_BattleStatBarGainColor - BATTLE_END_BAR_COLOR_GAIN,
                          g_BattleResultsWork->statGainCounts[i], g_BattleStateWork.bufferIndex);
            g_BattleResultsWork->statGainPrimStarts[i] = g_BattleStateWork.bufferIndex;
        }
    }
}

void BattleEndPlaySound(u8 soundId) {
    SoundPlaySoundEffectOnFreePair((g_BattleSoundBankMain->sedId << 16) | soundId);
}

void BattleEndPlayFanfare(void) {
    if (g_BattleEndFanfarePlayed == 0) {
        g_BattleResumeAudioFadePending = 1;
        BattleEndPlaySound(0x5C);
        BattleEndPlaySound(0x5D);
        BattleEndPlaySound(0x5E);
        g_BattleEndFanfarePlayed = 1;
    }
}
