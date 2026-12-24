#include "common.h"
#include "main/main.h"
#include "psyq/libgpu.h"
#include "battle/command_queue.h"
#include "battle/menu.h"
#include "battle/scene.h"
#include "battle/script.h"
#include "battle/state.h"
#include "battle_end/results.h"
#include "system/archive.h"
#include "system/memory.h"
#include "system/model.h"
#include "system/sound.h"
#include "system/string.h"
#include "psyq/memory.h"

void BattleEndWaitForConfirm(void) {
    BattleEndPlayFanfare();
    BattleUpdateFrame();
    g_BattleDisplayState->battleMenuOpen = 1;
    while (g_BattleMenuEvent != BATTLE_MENU_EVENT_CIRCLE) {
        BattleUpdateFrame();
    }
    g_BattleDisplayState->battleMenuOpen = 0;
}

// Shows each command and ether the slot's character learned in the battle, one at a time.
void BattleEndShowLearnedSkills(u8 slot) {
    s32 i;
    u8 width;
    u16 commands;
    u16 ethers;
    void *text;
    RECT rect;

    commands = g_GameState.skillRows[g_BattleWorkBlock.characterIds[slot]].commandMask &
               ~g_BattlePartyLearnedSkills[slot].commandMask;
    ethers = g_GameState.skillRows[g_BattleWorkBlock.characterIds[slot]].characterEtherMask &
             ~g_BattlePartyLearnedSkills[slot].characterEtherMask;
    if (commands == 0 && ethers == 0) {
        return;
    }

    if (g_BattleDisplayState->primFlags[1] == 0) {
        BattleInitSlotGraphics(1, 0x28, 0x78, 0xE8, 0x58, 0, 1);
    }
    g_BattleResultsWork->name.count =
        BattleDrawSpritePackage(slot + BATTLE_END_SPRITE_PORTRAIT_FIRST, g_BattleResultsWork->namePrims, 0x40, 0xA4);
    g_BattleResultsWork->name.primStart = g_BattleStateWork.bufferIndex;
    g_BattleDisplayState->battleMenuOpen = 0;
    text = BattleAllocTextBuffer(0x1B);
    BattleInitSpritePrimPair(g_BattleResultsWork->learnedPrims[0], 1, 2);
    BattleInitSpritePrimPair(g_BattleResultsWork->learnedPrims[1], 0, 3);

    for (i = 0; i < 16; i++) {
        if (BattleMaskHasStatusBit(commands, i)) {
            width = SystemRenderStringEntry(GetStringEntryFromBank(g_BattleWorkBlock.characterIds[slot], i), text, 0x1B, 0);
            rect.x = 0x3C0;
            rect.y = 0x1A;
            rect.w = 0x1E;
            rect.h = 0xD;
            BattleLoadImageAndSync(&rect, text);
            BattleSetPolyFT4RectH13(&g_BattleResultsWork->learnedPrims[1][g_BattleStateWork.bufferIndex], 0x52, 0x9C, 0,
                                    0x1A, width);
            SetShadeTex(&g_BattleResultsWork->learnedPrims[1][g_BattleStateWork.bufferIndex], 0);
            setRGB0(&g_BattleResultsWork->learnedPrims[1][g_BattleStateWork.bufferIndex], 0, 0x80, 0);
            g_BattleResultsWork->learnedBuffers[1] = g_BattleStateWork.bufferIndex;
            BattleSetPolyFT4RectH13(&g_BattleResultsWork->learnedPrims[0][g_BattleStateWork.bufferIndex], width + 0x5A, 0x9C,
                                    g_BattleActionRowIconUs[BATTLE_END_ICON_LEARNED * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconVs[BATTLE_END_ICON_LEARNED * BATTLE_ACTION_ROW_ICON_STRIDE],
                                    g_BattleActionRowIconSprites[BATTLE_END_ICON_LEARNED * BATTLE_ACTION_ROW_ICON_STRIDE]);
            g_BattleResultsWork->learnedBuffers[0] = g_BattleStateWork.bufferIndex;
            g_BattleDisplayState->learnedSkillActive = 1;
            BattleEndWaitForConfirm();
        }
    }

    for (i = 0; i < 16; i++) {
        if (BattleMaskHasStatusBit(ethers, i)) {
            width = SystemRenderStringEntry(
                GetStringEntryFromBank14(g_BattleWorkBlock.characterIds[slot] * 16 + i), text, 0x1B, 0);
            rect.x = 0x3C0;
            rect.y = 0x1A;
            rect.w = 0x1E;
            rect.h = 0xD;
            BattleLoadImageAndSync(&rect, text);
            BattleSetPolyFT4RectH13(&g_BattleResultsWork->learnedPrims[1][g_BattleStateWork.bufferIndex], 0x52, 0x9C, 0,
                                    0x1A, width);
            SetShadeTex(&g_BattleResultsWork->learnedPrims[1][g_BattleStateWork.bufferIndex], 0);
            setRGB0(&g_BattleResultsWork->learnedPrims[1][g_BattleStateWork.bufferIndex], 0x80, 0x80, 0);
            g_BattleResultsWork->learnedBuffers[1] = g_BattleStateWork.bufferIndex;
            BattleSetPolyFT4RectH13(&g_BattleResultsWork->learnedPrims[0][g_BattleStateWork.bufferIndex], width + 0x5A, 0x9C,
                                    g_BattleActionRowIconUs[BATTLE_END_ICON_LEARNED * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconVs[BATTLE_END_ICON_LEARNED * BATTLE_ACTION_ROW_ICON_STRIDE],
                                    g_BattleActionRowIconSprites[BATTLE_END_ICON_LEARNED * BATTLE_ACTION_ROW_ICON_STRIDE]);
            g_BattleResultsWork->learnedBuffers[0] = g_BattleStateWork.bufferIndex;
            g_BattleDisplayState->learnedSkillActive = 1;
            BattleEndWaitForConfirm();
        }
    }

    g_BattleDisplayState->learnedSkillActive = 0;
}

void BattleEndDrawHeadings(void) {
    s32 i;

    for (i = 0; i < BATTLE_END_HEADING_COUNT; i++) {
        g_BattleResultsWork->heading.count += BattleDrawSpritePackage(
            g_BattleResultHeadingSpriteIds[i], g_BattleResultsWork->headingPrims[g_BattleResultsWork->heading.count],
            g_BattleResultHeadingXs[i], g_BattleResultHeadingYs[i]);
    }
    g_BattleResultsWork->heading.primStart = g_BattleStateWork.bufferIndex;
}

// The gold the battle gave, then the party's total.
void BattleEndDrawGoldDigits(u32 gold) {
    s32 i;

    BattleParseNumberToDigits(gold);
    for (i = 0; i < 6; i++) {
        if (g_BattleNumberDigits[i + 3] != BATTLE_VALUE_DIGIT_NONE) {
            g_BattleResultsWork->goldGained.count += BattleDrawSpritePackage(
                g_BattleNumberDigits[i + 3],
                g_BattleResultsWork->goldGainedPrims[g_BattleResultsWork->goldGained.count], (i + 0x1B) * 8, 0x50);
        }
    }
    g_BattleResultsWork->goldGained.primStart = g_BattleStateWork.bufferIndex;

    BattleParseNumberToDigits(g_GameState.gold);
    for (i = 0; i < 9; i++) {
        if (g_BattleNumberDigits[i] != BATTLE_VALUE_DIGIT_NONE) {
            g_BattleResultsWork->goldTotal.count += BattleDrawSpritePackage(
                g_BattleNumberDigits[i],
                g_BattleResultsWork->goldTotalPrims[g_BattleResultsWork->goldTotal.count], (i + 0x18) * 8, 0x60);
        }
    }
    g_BattleResultsWork->goldTotal.primStart = g_BattleStateWork.bufferIndex;
}

void BattleEndDrawWindowTitles(void) {
    BattleInitSpritePrimPair(g_BattleResultsWork->titlePrims[0], 0, 2);
    BattleInitSpritePrimPair(g_BattleResultsWork->titlePrims[1], 1, 2);
    BattleSetPolyFT4RectH13(&g_BattleResultsWork->titlePrims[0][g_BattleStateWork.bufferIndex], 0x20, 0x20,
                            g_BattleActionRowIconUs[BATTLE_END_ICON_SPOILS * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconVs[BATTLE_END_ICON_SPOILS * BATTLE_ACTION_ROW_ICON_STRIDE],
                            g_BattleActionRowIconSprites[BATTLE_END_ICON_SPOILS * BATTLE_ACTION_ROW_ICON_STRIDE]);
    BattleSetPolyFT4RectH13(&g_BattleResultsWork->titlePrims[1][g_BattleStateWork.bufferIndex], 0xB8, 0x40,
                            g_BattleActionRowIconUs[BATTLE_END_ICON_GOLD * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconVs[BATTLE_END_ICON_GOLD * BATTLE_ACTION_ROW_ICON_STRIDE],
                            g_BattleActionRowIconSprites[BATTLE_END_ICON_GOLD * BATTLE_ACTION_ROW_ICON_STRIDE]);
    g_BattleResultsWork->titleBuffer = g_BattleStateWork.bufferIndex;
}

// Adds count of an item to one inventory list of size entries, capped at 99: onto the entry that
// holds it, or else into the first empty one.
void BattleEndAddToInventory(u8 id, u8 count, u8 *ids, u8 *quantities, u8 size) {
    s32 i;

    for (i = 0; i < size; i++) {
        if (ids[i] == id) {
            if (quantities[i] + count > MAX_ITEM_QUANTITY) {
                quantities[i] = MAX_ITEM_QUANTITY;
            } else {
                quantities[i] += count;
            }
            break;
        }
    }

    if (i == size) {
        for (i = 0; i < size; i++) {
            if (ids[i] == 0) {
                ids[i] = id;
                quantities[i] = count;
                break;
            }
        }
    }
}

void BattleEndAddDropsToInventory(u8 *ids, u8 *counts, u8 *kinds) {
    s32 i;

    for (i = 0; i < BATTLE_END_DROP_COUNT; i++) {
        if (ids[i] != 0) {
            switch (kinds[i]) {
                case DROP_KIND_WEAPON:
                    BattleEndAddToInventory(ids[i], counts[i], g_GameState.weaponIDs, g_GameState.weaponQuantities,
                                            MAX_INVENTORY_WEAPONS);
                    break;
                case DROP_KIND_ACCESSORY:
                    BattleEndAddToInventory(ids[i], counts[i], g_GameState.accessoryIDs,
                                            g_GameState.accessoryQuantities, MAX_INVENTORY_ACCESSORIES);
                    break;
                case DROP_KIND_ITEM:
                    BattleEndAddToInventory(ids[i], counts[i], g_GameState.itemIDs, g_GameState.itemQuantities,
                                            MAX_INVENTORY_ITEMS);
                    break;
                case DROP_KIND_GEAR_WEAPON:
                    BattleEndAddToInventory(ids[i], counts[i], g_GameState.gearWeaponsIds, g_GameState.gearWeaponsQty,
                                            sizeof(g_GameState.gearWeaponsQty));
                    break;
                case DROP_KIND_GEAR_PART:
                    BattleEndAddToInventory(ids[i], counts[i], g_GameState.gearPartsIds, g_GameState.gearPartsQty,
                                            sizeof(g_GameState.gearPartsQty));
                    break;
            }
        }
    }
}

// The battle's drops with each distinct one once, and how many of it there were.
void BattleEndGatherDrops(u8 *ids, u8 *counts, u8 *kinds) {
    s32 i;
    s32 j;
    s32 found;

    for (i = 0; i < BATTLE_END_DROP_COUNT; i++) {
        ids[i] = 0;
        counts[i] = 0;
    }

    found = 0;
    for (i = 0; i < BATTLE_END_DROP_COUNT; i++) {
        if (g_BattleWorkBlock.droppedItemIds[i] != 0) {
            for (j = 0; j < BATTLE_END_DROP_COUNT; j++) {
                if (g_BattleWorkBlock.droppedItemKinds[i] == kinds[j] &&
                    g_BattleWorkBlock.droppedItemIds[i] == ids[j]) {
                    counts[j]++;
                    break;
                }
            }
            if (j == BATTLE_END_DROP_COUNT) {
                kinds[found] = g_BattleWorkBlock.droppedItemKinds[i];
                ids[found] = g_BattleWorkBlock.droppedItemIds[i];
                counts[found]++;
                found++;
            }
        }
    }
}

// Draws a line for each distinct drop (its name and number), and adds them to the inventory.
void BattleEndDrawDropList(void) {
    u8 ids[BATTLE_END_DROP_COUNT];
    u8 kinds[BATTLE_END_DROP_COUNT];
    u8 counts[BATTLE_END_DROP_COUNT];
    RECT rect;
    void *texts[BATTLE_END_DROP_COUNT];
    void **pTexts;
    s32 i;
    s32 count;
    s32 width;

    BattleEndGatherDrops(ids, counts, kinds);
    for (i = 0, count = 0, pTexts = texts; i < BATTLE_END_DROP_COUNT; i++) {
        if (ids[i] != 0) {
            BattleInitSpritePrimPair(g_BattleResultsWork->dropNamePrims[count], 0, 1);
            BattleInitSpritePrimPair(g_BattleResultsWork->dropCountPrims[count], 0, 2);
            pTexts[count] = BattleAllocTextBuffer(0x1B);
            switch (kinds[i]) {
                case DROP_KIND_WEAPON:
                    width = SystemRenderStringEntry(GetWeaponName(ids[i]), pTexts[count], 0x1B, 0);
                    break;
                case DROP_KIND_ACCESSORY:
                    width = SystemRenderStringEntry(GetAccessoryName(ids[i]), pTexts[count], 0x1B, 0);
                    break;
                case DROP_KIND_ITEM:
                    width = SystemRenderStringEntry(GetItemName(ids[i]), pTexts[count], 0x1B, 0);
                    break;
                case DROP_KIND_GEAR_WEAPON:
                    width = SystemRenderStringEntry(GetGearWeaponName(ids[i]), pTexts[count], 0x1B, 0);
                    break;
                case DROP_KIND_GEAR_PART:
                    width = SystemRenderStringEntry(GetGearAccessoryName(ids[i]), pTexts[count], 0x1B, 0);
                    break;
            }
            setRECT(&rect, 0x380, 0x100 + count * 13, 0x1E, 0xD);
            BattleLoadImageAndSync(&rect, pTexts[count]);
            BattleSetPolyFT4RectH13(&g_BattleResultsWork->dropNamePrims[count][g_BattleStateWork.bufferIndex], 0x2C,
                                    count * 16 + 0x30, 0, count * 13, width);
            BattleSetPolyFT4RectH13(&g_BattleResultsWork->dropCountPrims[count][g_BattleStateWork.bufferIndex], 0x94,
                                    count * 16 + 0x30, counts[i] * 8 + 0x78, 0, 8);
            count++;
        }
    }

    BattleEndAddDropsToInventory(ids, counts, kinds);
    for (i = 0; i < count; i++) {
        HeapFree(texts[i]);
    }
    g_BattleResultsWork->drop.count = count;
    g_BattleResultsWork->drop.primStart = g_BattleStateWork.bufferIndex;
}

void BattleEndOpenResultsScreen(void) {
    u8 running;
    s32 step;

    step = 0;
    running = 1;
    for (; running; step++) {
        BattleUpdateFrame();
        switch (step) {
            case 0:
                BattleEndBuildNameSprites();
                g_BattleDisplayState->experiencePageActive = 1;
                g_BattleCommandQueue->commandFinished = 0;
                break;
            case 1:
                BattleEndBuildExperienceLabels();
                break;
            case 2:
                BattleEndBuildPointDigits();
                break;
            case 3:
                BattleEndBuildLevelDigits(0);
                break;
            case 4:
                BattleEndBuildExperienceDigits();
                break;
            case 5:
                BattleEndBuildEarnedExperienceDigits();
                running = 0;
                break;
        }
    }

    g_BattleDisplayState->battleMenuOpen = 1;
    while (g_BattleMenuEvent != BATTLE_MENU_EVENT_CIRCLE) {
        BattleUpdateFrame();
    }
    g_BattleDisplayState->battleMenuOpen = 0;
}

// Runs the experience count-up until it is done or confirm cuts it short.
void BattleEndCountExperience(void) {
    s32 i;

    BattleUpdateFrame();
    g_BattleDisplayState->battleMenuOpen = 1;
    g_BattleResultsSlots[0]->countersRunning = 1;
    while (g_BattleResultsSlots[0]->countersRunning) {
        if (g_BattleMenuEvent == BATTLE_MENU_EVENT_CIRCLE) {
            break;
        }
        BattleEndPlaySound(BATTLE_END_SOUND_TALLY);
        BattleUpdateFrame();
    }
    g_BattleDisplayState->battleMenuOpen = 0;
    g_BattleResultsSlots[0]->countersRunning = 0;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleWorkBlock.shownExperience[i][0] = g_GameState.characters[g_BattleWorkBlock.characterIds[i]].experience;
        g_BattleWorkBlock.shownExperience[i][1] =
            g_GameState.characters[g_BattleWorkBlock.characterIds[i]].etherExperience;
        g_BattleWorkBlock.earnedExperience[i][0] = 0;
        g_BattleWorkBlock.earnedExperience[i][1] = 0;
    }
    BattleEndBuildExperienceDigits();
    BattleEndBuildEarnedExperienceDigits();
}

// Shows the window of each party slot that gained a level or learned something.
void BattleEndShowLevelUps(void) {
    s32 i;
    u8 waiting;

    BattleEndBuildLevelDigits(1);
    BattleUpdateFrame();
    g_BattleDisplayState->battleMenuOpen = 1;
    while (g_BattleMenuEvent != BATTLE_MENU_EVENT_CIRCLE) {
        BattleUpdateFrame();
    }
    g_BattleDisplayState->battleMenuOpen = 0;
    BattleUpdateFrame();
    BattleInitSlotGraphics(1, 0x28, 0x78, 0xE8, 0x58, 0, 0);
    g_BattleDisplayState->primFlags[1] = 0;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        waiting = 0;
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            if (g_BattleWorkBlock.levelsGained[i].level != 0) {
                g_BattleDisplayState->primFlags[1] = 1;
                BattleEndBuildStatLabels(i);
                BattleEndBuildPointGainSprites(i);
                BattleEndBuildStatRows(i);
                g_BattleDisplayState->statPageActive = 1;
                BattleEndPlayFanfare();
                g_BattleDisplayState->battleMenuOpen = 0;
                waiting = 1;
                BattleUpdateFrame();
            }
            g_BattleDisplayState->battleMenuOpen = 1;
            while (g_BattleMenuEvent != BATTLE_MENU_EVENT_CIRCLE) {
                if (!waiting) {
                    break;
                }
                BattleUpdateFrame();
            }
            g_BattleDisplayState->statPageActive = 0;
            BattleUpdateFrame();
            BattleEndShowLearnedSkills(i);
            g_BattleDisplayState->battleMenuOpen = 0;
            g_BattleDisplayState->primFlags[1] = 0;
        }
    }
}

// The window with what the battle left: the gold and the items.
void BattleEndShowSpoils(u32 gold) {
    g_BattleDisplayState->experiencePageActive = 0;
    g_BattleDisplayState->statPageActive = 0;
    g_BattleDisplayState->learnedSkillActive = 0;
    BattleUpdateFrame();
    BattleInitSlotGraphics(0, 0x18, 0x18, 0x90, 0xA0, 0, 1);
    BattleInitSlotGraphics(2, 0xB0, 0x38, 0x70, 0x38, 0, 1);
    BattleUpdateFrame();
    BattleEndDrawHeadings();
    BattleEndDrawGoldDigits(gold);
    BattleEndDrawWindowTitles();
    BattleEndDrawDropList();
    g_BattleDisplayState->spoilsActive = 1;
    SoundPlaySoundEffectOnLastPair((g_BattleSoundBankMain->sedId << 16) | BATTLE_END_SOUND_TALLY);
    g_BattleDisplayState->battleMenuOpen = 1;
    while (g_BattleMenuEvent != BATTLE_MENU_EVENT_CIRCLE) {
        BattleUpdateFrame();
    }
    g_BattleDisplayState->battleMenuOpen = 0;
    g_BattleDisplayState->spoilsActive = 0;
    g_BattleDisplayState->primFlags[0] = 0;
    g_BattleDisplayState->primFlags[1] = 0;
    g_BattleDisplayState->primFlags[2] = 0;
    BattleUpdateFrame();
    BattleFreeSlotBuffers(0);
    BattleFreeSlotBuffers(1);
    BattleFreeSlotBuffers(2);
}

void BattleEndShowResults(u32 gold) {
    u8 exitState;
    s32 i;

    exitState = g_BattleExitState;
    g_BattleDisplayState->battleMenuOpen = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleResultsSlots[i] = BattleAllocHeapBlock(sizeof(BattleResultsSlot), 0);
        bzero((u8 *)g_BattleResultsSlots[i], sizeof(BattleResultsSlot));
    }
    g_BattleResultsWork = BattleAllocHeapBlock(sizeof(BattleResultsWork), 0);
    bzero((u8 *)g_BattleResultsWork, sizeof(BattleResultsWork));
    g_BattleResultsSlots[0]->showEtherExperience = !(g_GameState.progressFlags & GAME_PROGRESS_UNSPLIT_EXPERIENCE);
    BattleUpdateFrame();
    g_BattleExitState = 0;

    BattleEndOpenResultsScreen();
    BattleEndCountExperience();
    BattleEndShowLevelUps();
    BattleEndShowSpoils(gold);

    g_BattleDisplayState->experiencePageActive = 0;
    g_BattleDisplayState->statPageActive = 0;
    g_BattleDisplayState->learnedSkillActive = 0;
    BattleUpdateFrame();
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        HeapFree(g_BattleResultsSlots[i]);
    }
    HeapFree(g_BattleResultsWork);
    g_BattleExitState = exitState;
    SoundStopAllElements();
}

// Replaces the battle's graphics with the results screen's archive: the level-up table, the
// screen's textures, its sprite archive and the party's portraits.
void BattleEndLoadAssets(void) {
    ResolvedArchive *archive;
    void *data;
    u8 unused[0x60]; // retail's frame holds these bytes and nothing touches them

    g_BattleDisplayMode = BATTLE_DISPLAY_MODE_RESULTS;
    g_BattleDisplayState->experiencePageActive = 0;
    g_BattleDisplayState->statPageActive = 0;
    g_BattleDisplayState->learnedSkillActive = 0;
    g_BattleDisplayState->spoilsActive = 0;
    g_BattleDisplayState->panelActive[0] = g_BattleDisplayState->panelActive[1] =
        g_BattleDisplayState->panelActive[2] = 0;
    BattleUpdateFrame();
    BattleUpdateFrame();
    HeapFree(g_BattleSpriteArchive);

    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 2);
    archive = BattleAllocHeapBlock(ArchiveDecodeAlignedSize(2), 1);
    ArchiveReadFileToBuffer(2, (u8 *)archive, 0, CdlModeSpeed);
    BattleWaitForArchiveSync();
    ResolveArchiveEntryPointers((SystemOffsetTable *)archive);
    g_BattleWorkBlock.levelUpTable = LZSSHeapDecompress(archive->entries[0], 0);
    data = LZSSHeapDecompress(archive->entries[2], 0);
    ModelLoadTextureBlock(data);
    HeapFree(data);
    g_BattleSpriteArchive = LZSSHeapDecompress(archive->entries[1], 0);
    data = LZSSHeapDecompress(archive->entries[3], 0);
    BattleLoadPartyMemberTextures(data, BATTLE_END_SPRITE_PORTRAIT_FIRST);
    HeapFree(data);
    HeapFree(archive);
    BattleLoadActionRowGraphics();
}

// Adds up the gold and experience of the enemies that fell, credits the gold, lets the party
// level up and shows the results.
void BattleEndCollectSpoils(void) {
    s32 i;
    u32 gold;

    g_BattleWorkBlock.experience = 0;
    g_BattleWorkBlock.defeatedEnemyMask = 0;
    gold = 0;
    if (!g_BattleTurnLoopDisabled) {
        for (i = 0; i < BATTLE_OTHER_SLOT_COUNT; i++) {
            if (g_BattleTurnState.slotEnabled[MAX_PARTY_MEMBERS + i] &&
                !g_BattleStateWork.slots[MAX_PARTY_MEMBERS + i].flags &&
                (g_BattleWorkBlock.slots[MAX_PARTY_MEMBERS + i].activeEffectFlags1 & 0x8000) &&
                !g_BattleSlotScriptFlags[i].removed) {
                g_BattleWorkBlock.experience += g_BattleWorkBlock.slots[MAX_PARTY_MEMBERS + i].state.experience;
                gold += g_BattleWorkBlock.slots[MAX_PARTY_MEMBERS + i].state.gold;
                g_BattleWorkBlock.defeatedEnemyMask |= BattleSlotBitMask(i);
            }
        }
        g_GameState.gold += gold;
        if (g_GameState.gold > RESULTS_GOLD_MAX) {
            g_GameState.gold = RESULTS_GOLD_MAX;
        }
        BattleSetHighlightedSlots(0);
    }

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleWorkBlock.characterIds[i] == BATTLE_SLOT_CHARACTER_NONE) {
            g_BattleWorkBlock.characterIds[i] = BATTLE_END_CHARACTER_NONE;
        }
    }
    if (g_BattleAllySpriteOverride) {
        g_BattleWorkBlock.characterIds[2] = BATTLE_END_CHARACTER_NONE;
        g_BattleWorkBlock.characterIds[1] = BATTLE_END_CHARACTER_NONE;
        g_BattleStateWork.slots[2].actorId = BATTLE_ACTOR_ID_NONE;
        g_BattleStateWork.slots[1].actorId = BATTLE_ACTOR_ID_NONE;
    }

    BattleEndApplyPartyResults();
    if (!g_BattleSkipExitAnimation && !(g_BattleEncounterRecord.flags & BATTLE_ENCOUNTER_NO_RESULTS)) {
        BattleEndShowResults(gold);
    }
}

// Writes what is left of each item the command menu held back into the inventory.
void BattleEndStoreItemStocks(void) {
    s32 i;
    s32 j;

    for (i = 0; i < BATTLE_COMMAND_CELL_COUNT; i++) {
        if (g_BattleCellItemIds[i] != 0) {
            for (j = 0; j < MAX_INVENTORY_ITEMS; j++) {
                if (g_BattleCellItemIds[i] == g_GameState.itemIDs[j]) {
                    g_GameState.itemQuantities[j] = g_BattleWorkBlock.commandCellUses[i];
                }
            }
        }
    }
}

// The end of a battle, called by the battle overlay: shows the results, stores them, frees the
// battle and loads the overlay of the scene that follows.
void BattleEndMain(void) {
    s32 i;
    s32 offset; // into g_BattleDigitImageBuffers
    u8 *exitState;

    BattleEndLoadAssets();
    if (g_BattleOverlayEnabled) {
        HeapFree(g_BattleOverlayHeapBlock1);
        HeapFree(g_BattleOverlayHeapBlock2);
    }
    if (!g_GameEncounterLoadPending) {
        if (g_BattleExitPlaysMovie) {
            LoadGameStateOverlay(GAME_STATE_MOVIE);
        } else if (g_GameResumeScene) {
            LoadGameStateOverlay(GAME_STATE_BATTLE);
        } else if ((g_GameState.mapNum & 0x7FF) >= WORLD_MAP_FIRST_MAP_NUM) {
            LoadGameStateOverlay(GAME_STATE_WORLD_MAP);
        } else {
            GamePartyReloadSkinsFromFieldArchive();
            BattleWaitForArchiveSync();
            LoadGameStateOverlay(GAME_STATE_FIELD);
        }
    }
    BattleWaitForArchiveSync();
    BattleEndStoreItemStocks();
    exitState = &g_BattleExitState;
    if (!(*exitState & (BATTLE_EXIT_LOST_BIT | BATTLE_EXIT_ESCAPED)) && *exitState != 0x21 && !g_BattleTurnLoopDisabled &&
        g_GameDiscChangeRequest != GAME_DISC_CHANGE_BATTLE_EVENT) {
        BattleLoadSoundWdsFile();
        BattleEndCollectSpoils();
    }

    for (i = 0; i < BATTLE_TEXT_SLOT_COUNT; i += 2) {
        HeapFree(g_BattleTextSlots[i].pBuf);
    }
    for (offset = 0; offset < BATTLE_DIGIT_IMAGE_COUNT * 4; offset += 4) {
        HeapFree(*(u_long **)((u8 *)g_BattleDigitImageBuffers + offset));
    }
    HeapFree(g_BattleItemDescStringTable);
    HeapFree(g_BattlePulseTrianglePrims);
    BattleFreeSlotBuffers(5);
    BattleFreeSlotBuffers(4);
    HeapFree(g_BattleActionMessageBank);
    HeapFree(g_BattleGraphicsWork);
    HeapFree(g_BattleDisplayState);
    HeapFree(g_BattleCommandQueue);
    HeapFree(g_BattleWorkBlock.levelUpTable);
    HeapFree(g_BattleSpriteArchive);
    HeapFreeBlocksWithFlag(2);
    if (g_GameEncounterLoadPending) {
        SoundStopAudioManager((AudioManager *)g_BattleAudioManager);
        SoundDestroyAudioManager((AudioManager *)g_BattleAudioManager);
    }
    BattleFreeBattleResources();
}
