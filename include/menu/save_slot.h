#ifndef MENU_SAVE_SLOT_H
#define MENU_SAVE_SLOT_H

#include "common.h"
#include "main/game.h"

// The save-slot record MenuSaveSlotWriteGameState writes: a packed copy of the parts of
// g_GameState that live in a save file.  Everything is word-aligned so the
// copies compile to lw/sw.
typedef struct {
    /* 0x00 */ u32 words[0x29];
} MenuSaveCharacter; // Size: 0xA4

typedef struct {
    /* 0x00 */ u32 words[0x8];
} MenuSaveGearHead20; // Size: 0x20

typedef struct {
    /* 0x00 */ u32 words[0x2];
} MenuSaveGearHead08; // Size: 0x08

typedef struct {
    /* 0x00 */ MenuSaveGearHead20 head;
    /* 0x20 */ MenuSaveGearHead08 headTail;
    // GameGear.unk5C: the four bytes of the equipped weapon's record head, see
    // MenuApplyGearWeapons. Nothing names those bytes, so neither end can be named.
    /* 0x28 */ u32 unk28;
    /* 0x2C */ u32 hp;
    // unk30, unk36 and unk3B are written by neither copy direction; GameGear keeps maxHp
    // after hp and maxFuel after fuel, but nothing shows the save record does.
    /* 0x30 */ u32 unk30;
    /* 0x34 */ u16 fuel;
    /* 0x36 */ u16 unk36;
    // GameGear.defensePenaltyPercent.
    /* 0x38 */ u8 defensePenaltyPercent;
    /* 0x39 */ u8 attackPower;
    /* 0x3A */ u8 baseWeightClass;
    /* 0x3B */ u8 unk3B;
} MenuSaveGear; // Size: 0x3C

typedef struct {
    /* 0x00 */ StringEntry entry[0xB];
} MenuSaveNamesA; // Size: 0xDC

typedef struct {
    /* 0x00 */ StringEntry entry[0x14];
} MenuSaveNamesB; // Size: 0x190

typedef struct {
    /* 0x00 */ u32 words[0x1E];
} MenuSaveBlob0x78; // Size: 0x78

typedef struct {
    /* 0x00 */ u32 words[0x58];
} MenuSaveBlob0x160; // Size: 0x160

typedef struct {
    /* 0x00 */ u32 words[0x40];
} MenuSaveBlob0x100; // Size: 0x100

typedef struct {
    /* 0x00 */ u8 bytes[0xA38];
} MenuSaveBlob0xA38; // Size: 0xA38

typedef struct {
    // Save header: the per-party-slot summary MenuBuildSaveData fills in (the record
    // src/menu/main/misc3.c declares as MenuSaveSlotHeader).
    /* 0x0000 */ u32 spuChannelMask; // g_PlayTimeVBlanks, see MenuApplySaveSlot
    /* 0x0004 */ u16 hp[MAX_PARTY_MEMBERS];
    /* 0x000A */ u16 maxHp[MAX_PARTY_MEMBERS];
    /* 0x0010 */ u8 mp[MAX_PARTY_MEMBERS];
    /* 0x0013 */ u8 maxMp[MAX_PARTY_MEMBERS];
    /* 0x0016 */ u8 level[MAX_PARTY_MEMBERS];
    // GameCharacter.unk63 of the slot's character: a 3-digit number the menus draw
    // beside the level (MenuDrawSlotResourceSprites, MenuSetCharacterLevelDigits).
    /* 0x0019 */ u8 unk19[MAX_PARTY_MEMBERS];
    /* 0x001C */ u8 characterIds[MAX_PARTY_MEMBERS];
    // The slot builder clears unk1F; unk20 is read and written by nothing.
    /* 0x001F */ u8 unk1F;
    /* 0x0020 */ u8 unk20[3];
    /* 0x0023 */ u8 index; // card chunk index, as in MenuCardSaveChunk.index
    /* 0x0024 */ MenuSaveNamesA namesA;
    /* 0x0100 */ MenuSaveNamesB namesB;
    /* 0x0290 */ MenuSaveCharacter characters[MAX_GAME_CHARACTERS];
    /* 0x099C */ MenuSaveGear gears[MAX_GAME_GEARS];
    // The four blobs below are copied verbatim from g_GameState at the offset their
    // name gives, which is not their offset in this record.  0x1820 is the world map
    // state and 0x1920 the gold/party/inventory block (see include/main/game.h);
    // 0x1648 and 0x16C0 cut across GameState regions: the second is mostly skillRows,
    // the first is GameState.unk1648 and the head of the first skill row.
    /* 0x0E4C */ MenuSaveBlob0x78 unk1648;
    /* 0x0EC4 */ MenuSaveBlob0x160 skillRowBlock;
    /* 0x1024 */ MenuSaveBlob0x100 worldMapBlock;
    /* 0x1124 */ MenuSaveBlob0xA38 partyInventoryBlock;
} MenuSaveSlot; // Size: 0x1B5C

#endif
