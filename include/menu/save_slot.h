#ifndef MENU_SAVE_SLOT_H
#define MENU_SAVE_SLOT_H

#include "common.h"
#include "main/game.h"

// The save-slot record MenuSaveSlotWriteGameState writes: a packed copy of the parts of
// g_GameState that live in a save file.
typedef struct {
    // As in GameGear up to weaponData, which the copy moves as two word-aligned blocks.
    /* 0x00 */ u8 unk0;
    /* 0x01 */ u8 unk1;
    /* 0x02 */ u8 frameId;
    /* 0x03 */ u8 engineId;
    /* 0x04 */ u8 extraWeaponIds[4];
    /* 0x08 */ u8 armorId;
    /* 0x09 */ u8 accessorySlots[3];
    /* 0x0C */ u8 weaponId[4];
    /* 0x10 */ GearWeaponData weaponData[3];
    // GameGear.unk5C: the four bytes of the equipped weapon's record head, see
    // MenuApplyGearWeapons. Nothing names those bytes, so neither end can be named.
    /* 0x28 */ u32 unk28;
    /* 0x2C */ u32 hp;
    // unk30, unk36 and unk3B are written by neither copy direction; GameGear keeps maxHp
    // after hp and maxFuel after fuel, but nothing shows the save record does.
    /* 0x30 */ u32 unk30;
    /* 0x34 */ u16 fuel;
    /* 0x36 */ u16 unk36;
    /* 0x38 */ u8 defensePenaltyPercent;
    /* 0x39 */ u8 attackPower;
    /* 0x3A */ u8 baseWeightClass;
    /* 0x3B */ u8 unk3B;
} MenuSaveGear; // Size: 0x3C

// Word blocks the copies between the record and g_GameState move, both ends of which hold
// narrower fields.
typedef struct {
    /* 0x00 */ u32 words[0x8];
} MenuSaveBlob0x20; // Size: 0x20

typedef struct {
    /* 0x00 */ u32 words[0x2];
} MenuSaveBlob0x08; // Size: 0x08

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
    /* 0x00 */ StringEntry entry[MAX_GAME_CHARACTERS];
} MenuSaveCharacterNames; // Size: 0xDC

typedef struct {
    /* 0x00 */ StringEntry entry[MAX_GAME_GEARS];
} MenuSaveGearNames; // Size: 0x190

typedef struct {
    // The per-party-slot summary MenuBuildSaveData fills in for the save list.
    /* 0x0000 */ u32 playTimeVBlanks; // g_PlayTimeVBlanks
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
    /* 0x0023 */ u8 index; // card chunk index, as in MenuCardSaveChunk
    /* 0x0024 */ MenuSaveCharacterNames characterNames; // GameState.strings[0..10]
    /* 0x0100 */ MenuSaveGearNames gearNames; // GameState.strings[11..30]
    /* 0x0290 */ GameCharacter characters[MAX_GAME_CHARACTERS];
    /* 0x099C */ MenuSaveGear gears[MAX_GAME_GEARS];
    /* 0x0E4C */ MenuSaveBlob0x78 unk1648; // GameState.unk1648
    /* 0x0EC4 */ GameSkillRow skillRows[MAX_GAME_CHARACTERS];
    /* 0x1024 */ MenuSaveBlob0x100 worldMapBlock; // GameState.worldMapPosX up to unk1920
    /* 0x1124 */ u8 partyInventoryBlock[0xA38]; // GameState.unk1920 and the 0xA34 bytes after it
} MenuSaveSlot; // Size: 0x1B5C

#endif
