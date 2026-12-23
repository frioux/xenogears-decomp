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
    case 2:
        rgb[0] = 0xFF;
        rgb[1] = 0;
        rgb[2] = 0;
        break;
    case 3:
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
    g_BattleStatBarWidth = 0x1900 * (100 * from / max) / 10000;
    if (gain >= 0) {
        g_BattleStatBarGainColor = 2;
        g_BattleStatBarSignSprite = 0xE3;
    } else {
        g_BattleStatBarGainColor = 3;
        g_BattleStatBarSignSprite = 0xE5;
        g_BattleStatBarGain = from - to;
    }
    g_BattleStatBarGainWidth = 0x1900 * (100 * g_BattleStatBarGain / max) / 10000;
}

// 92.50%, 28 vs 28 instructions. The only difference is where `sll a0,a0,3` (slot * 8) falls:
// retail after the `lui/addiu` of &stats, ours before them. Tried: index and pointer spellings,
// inline `stats[slot]` bytes (loses one instruction), the two tables as one [2][3] array, local
// copies of the slot, statement orders (several hundred variants).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_end/nonmatchings/main/misc2", BattleEndGetMaxStat);
#else
s32 BattleEndGetMaxStat(u8 slot) {
    u8* pStats;
    u8* pNewStats;
    u8 max;
    s32 i;

    max = 0;
    pStats = (u8*)&g_BattleStateWork.work.stats[slot];
    pNewStats = (u8*)&g_BattleStateWork.work.levelUpStats[slot];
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
#endif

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
    sprite = 0xE3;
    if (gain < 0) {
        sprite = 0xE5;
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
    sprite = 0xE3;
    if (gain < 0) {
        sprite = 0xE5;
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

// 97.79%, 370 vs 369 instructions. The sign-sprite call loads the gain row's offset (0x2080 + i *
// 0x140) into a spill register and the digit loop loads it again; retail loads it once into s4
// before the call and uses that for both. Everything else matches. With `slot` used directly
// instead of `index` the gain block matches, but slot * 8 is then not zero-extended at entry and
// hoisted as retail does.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_end/nonmatchings/main/misc2", BattleEndBuildStatRows);
#else
void BattleEndBuildStatRows(u8 slot) {
    s32 max;
    s32 gainX;
    s32 gainOffset;
    s32 x;
    s32 i;
    s32 j;
    s32 index = slot;
    u8* pStats;
    u8* pNewStats;

    max = BattleEndGetMaxStat(index);
    for (i = 0; i < BATTLE_END_STAT_ROW_COUNT; i++) {
        pStats = (u8*)&g_BattleStateWork.work.stats[index];
        pNewStats = (u8*)&g_BattleStateWork.work.levelUpStats[index];
        g_BattleResultsWork->statCounts[i] = 0;
        g_BattleResultsWork->statGainCounts[i] = 0;
        BattleEndSetStatBarValues(pStats[i],
                      pNewStats[i], max);
        BattleEndInitStatBarPolys(g_BattleResultsWork->statBars[i], 0);
        BattleEndInitStatBarPolys(g_BattleResultsWork->statGainBars[i], g_BattleStatBarGainColor);
        setXY4(&g_BattleResultsWork->statBars[i][g_BattleStateWork.bufferIndex], 0x78, 0x92 + i * 8,
               g_BattleStatBarWidth + 0x78, 0x92 + i * 8, 0x78, 0x98 + i * 8, g_BattleStatBarWidth + 0x78,
               0x98 + i * 8);
        if (g_BattleStatBarGainColor == 2) {
            gainX = g_BattleStatBarWidth + 0x78;
        } else {
            gainOffset = g_BattleStatBarGainWidth - 0x78;
            gainX = g_BattleStatBarWidth - gainOffset;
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
            for (j = 0, x = 0xE0 << 16; j < 3; j++) {
                if (g_BattleNumberDigits[6 + j] != BATTLE_VALUE_DIGIT_NONE) {
                    g_BattleResultsWork->statGainCounts[i] += BattleDrawSpritePackage(g_BattleNumberDigits[6 + j],
                        &g_BattleResultsWork->statGainPrims[i][g_BattleResultsWork->statGainCounts[i] * 2], x >> 16,
                        0x90 + i * 8);
                    x += 8 << 16;
                }
            }
            BattleEndTintSprites(g_BattleResultsWork->statGainPrims[i], g_BattleStatBarGainColor - 2,
                          g_BattleResultsWork->statGainCounts[i], g_BattleStateWork.bufferIndex);
            g_BattleResultsWork->statGainPrimStarts[i] = g_BattleStateWork.bufferIndex;
        }
    }
}
#endif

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
