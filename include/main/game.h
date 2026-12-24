#ifndef _XENO_GAME_H
#define _XENO_GAME_H

#include "common.h"
#include "system/sound.h"
#include "system/sprite.h"

// Number of ids in each inventory table (the tables themselves are declared below;
// the MAX_INVENTORY_* macros are the array dimensions, which are larger).
#define BATTLE_ROW_USE_COUNT_ROWS 7 // the rowUseCounts entries battle counts and the command panel reads
#define MENU_WEAPON_ID_COUNT 72
#define MENU_ACCESSORY_ID_COUNT 150
#define MENU_ITEM_ID_COUNT 76
#define MENU_GEAR_WEAPON_ID_COUNT 72
#define MENU_GEAR_PART_ID_COUNT 105


#define MAX_GAME_CHARACTERS 11
// one bit per character id in g_GameState.characterFlags, cleared by MenuResetConditionMasks
#define MENU_CHARACTER_FLAG_MASK 0x7FF
#define MAX_GAME_GEARS 20
// Accessory slots an equipped character or a gear has, the dimension of accessorySlots[]
// in GameCharacter and GameGear.
#define MENU_ACCESSORY_SLOT_COUNT 3
#define MAX_PARTY_MEMBERS 3
#define MAX_BENCHED_PARTY_MEMBERS 6
// Character ids: the index of g_GameState.characters and the values of
// partyMembers[] and characterId. The spellings are those of the debug encounter
// picker, whose g_BattleSelectCharacterNames is indexed by these values.
#define CHARACTER_ID_FEI 0
#define CHARACTER_ID_ELLY 1
#define CHARACTER_ID_SHITAN 2
#define CHARACTER_ID_BALTHO 3
#define CHARACTER_ID_BILLY 4
#define CHARACTER_ID_LICO 5
#define CHARACTER_ID_EMERADA 6
#define CHARACTER_ID_CHUCHU 7
#define CHARACTER_ID_MARIA 8
#define CHARACTER_ID_SHITAN2 9
#define CHARACTER_ID_EMERADA2 10
#define CHARACTER_ID_NONE 0xFF
// g_WorldMapAreaId / g_WorldMapMode4AreaId when no area is loaded: both are cleared
// to it before a map's tables are read, and the mode-4 exit guards test it.
#define WORLD_MAP_AREA_NONE (-1)
// an angle is a 4096-step turn counter; every sum of angles is wrapped back into it
#define WORLD_MAP_ANGLE_MASK 0xFFF
#define WORLD_MAP_TILE_SIZE 2048 // world-position units per tile (a tile is 2048 << 12 in the 12.4 form)
// Length of g_WorldMapTrail: the ring the per-actor trail buffer is walked in, indexed by
// the carry-masked g_WorldMapTrailCursor.
#define WORLD_MAP_TRAIL_COUNT 32
// Length of the zone entry ring g_WorldMapZoneEntries: WorldMapQueueZoneEntry wraps the count at it,
// and the table's entries run exactly up to g_WorldMapStepTriangleIndex.
#define WORLD_MAP_ZONE_ENTRY_COUNT 32
#define GEAR_ID_NONE 0xFF

#define MAX_ITEM_QUANTITY 99
// equipment weight is counted in points; baseWeightClass is weightFromEquipment / this
#define MENU_WEIGHT_POINTS_PER_CLASS 120
#define MAX_INVENTORY_WEAPONS 100
#define MAX_INVENTORY_ACCESSORIES 200
#define MAX_INVENTORY_ITEMS 150
#define AMMO_ITEM_ID_FIRST 50
#define NUM_AMMO_ITEMS 0x30

#define MAX_GOLD_AMOUNT 9999999


// The cached stats of one weapon a character has equipped, written by MenuApplyEquippedItemBonuses.
typedef struct {
    /* 0x0 */ u16 flags; // OR'ed into GameCharacter.accessoryEffectFlags7 while conditionKind reads 0x64
    // The equipped weapon record's bytes 0xA and 0xB, written by MenuApplyEquippedItemBonuses. BattleApplyActorConditionTimer
    // passes them as the condition's chance and kind.
    /* 0x2 */ u8 chance;
    /* 0x3 */ u8 conditionKind;
    /* 0x4 */ u8 attack;
    /* 0x5 */ u8 unk5; // 0 in the new game state and written by nothing
    /* 0x6 */ u8 weaponId; // the weapon this record holds: BattleIsAmmoForEquippedWeapon matches ammo to character 4's guns by it
    /* 0x7 */ u8 unk7;
} CharacterWeaponData; // Size: 0x8

typedef struct {
    /* 0x00 */ CharacterWeaponData weaponData[4];
    // No code in the program reads or writes these eight bytes.
    /* 0x20 */ u8 unk20[8];
    /* 0x28 */ u8 attackFromEquipment;
    /* 0x29 */ u8 defenseFromEquipment;
    /* 0x2A */ u8 agilityFromEquipment;
    /* 0x2B */ u8 etherFromEquipment;
    /* 0x2C */ u8 etherDefenseFromEquipment;
    /* 0x2D */ u8 defenseFromAccessories; // total of the three accessories' defense field
    /* 0x2E */ u8 hitPercentageFromEquipment;
    /* 0x2F */ u8 evadePercentageFromEquipment;
    /* 0x30 */ u8 hpBonusTwentieths; // twentieths of maxHp added at battle start: cases 8 and 9 (accessory effectType) both sum into it (MenuApplyEquippedItemBonuses)
    /* 0x31 */ u8 mpBonusTwentieths; // the same for maxMp; cleared with the equipment bonuses (MenuApplyEquippedItemBonuses)
    /* 0x32 */ u16 accessoryEffectFlags5; // the type-5 accessory flag word, see the 0x7E block
    // No code in the program reads or writes these six bytes. The battle copy of this
    // record (BattleTableEntry, include/battle/actor.h) names them blockFlags, affinityFlags
    // and element.
    /* 0x34 */ u16 blockFlags;
    /* 0x36 */ u16 affinityFlags;
    /* 0x38 */ u16 element;
    // BattleTableEntry.exactKillCount (actions that dealt exactly the hp the target had
    // left), copied back into the character record after the battle by BattleStoreSlotResults.
    /* 0x3A */ u16 exactKillCount;
    // The overlay that ends a battle (archive directory 0x10, file 4, loaded at 0x801DE000 by
    // BattleRunScene; not decompiled) adds what the battle earned to the first two and takes it off
    // the other two. When one of those runs out it raises level or etherLevel and refills it from
    // the experience table. One item effect of BattleApplyItemToSlot sets both to 1.
    /* 0x3C */ s32 experience;
    /* 0x40 */ s32 etherExperience;
    /* 0x44 */ s32 experienceToNextLevel;
    /* 0x48 */ s32 etherExperienceToNextLevel;
    /* 0x4C */ u_short hp;
    /* 0x4E */ u_short maxHp;
    /* 0x50 */ u_short mp;
    /* 0x52 */ u_short maxMp;
    // No code in the program reads or writes these two bytes. The battle copy of this
    // record keeps a u16 here whose low byte BattleResolveGearSlotActionState bumps by
    // the action's row.
    /* 0x54 */ u8 unk54[2];
    // The same character id the battle copy of this record keeps at this offset
    // (BattleTableEntry.characterId); 4 is the character with two weapon slots,
    // see MenuApplyEquippedItemBonuses.
    /* 0x56 */ u8 characterId;
    /* 0x57 */ u8 unk57; // 10 for every character in the new game state
    /* 0x58 */ u_char attack;
    /* 0x59 */ u_char defense;
    /* 0x5A */ u_char agility;
    /* 0x5B */ u_char ether;
    /* 0x5C */ u_char etherDefense;
    /* 0x5D */ undefined8 unk5D;
    /* 0x5E */ u_char hitPercentage;
    /* 0x5F */ u_char evadePercentage;
    // The battle copy of this record names this byte conditionChance and the one after it
    // padding (BattleTableEntry); nothing here reads or writes either.
    /* 0x60 */ u8 conditionChance;
    /* 0x61 */ u8 pad61;
    /* 0x62 */ u_char level; // a new one raises maxHp, attack, defense, hitPercentage and evadePercentage
    /* 0x63 */ undefined8 etherLevel; // a new one raises maxMp, ether and etherDefense
    // No code in the program reads or writes these six bytes; the battle copy of this
    // record pads them too (BattleTableEntry.pad64).
    /* 0x64 */ u8 pad64[0x6];
    /* 0x6A */ undefined8 weaponId[0x5];
    /* 0x6F */ undefined8 extraWeaponIds[0x5]; // Billy's four guns are summed, so all four slots are weapons
    /* 0x74 */ undefined8 accessorySlots[0x3];
    // FieldScriptSetCharacterWeight stores argument - weightBase in weightBonus and
    // FieldScriptWriteCharacterWeight reads back their sum, so weightBase is the value
    // the script cannot set below.
    /* 0x77 */ u8 weightBase;
    /* 0x78 */ u8 weightBonus;
    // The tenths digit of the weightBase + weightBonus total: the gear window's stat row
    // scales that sum by ten and adds this, see MenuSetGearWindowWeightDigits in src/menu/main/misc7.c.
    /* 0x79 */ u8 weightTenths;
    /* 0x7A */ u16 disabledCommands; // one bit per menu command, as BattleTableEntry.disabledCommands
    /* 0x7C */ u16 activeEffectFlags1; // starts the active/accessory word grid below, as in GameGear and BattleTableEntry
    // One flag word per accessory effectType: the OR of the effectFlags of the
    // worn accessories whose effectType selects it, see
    // MenuApplyEquippedItemBonuses in src/menu/main/misc10.c. The words in
    // between are touched by no matched code here; the battle copy of this
    // record names them, see BattleTableEntry in include/battle/actor.h.
    /* 0x7E */ u16 accessoryEffectFlags1;
    /* 0x80 */ u16 activeEffectFlags2;
    /* 0x82 */ u16 accessoryEffectFlags2;
    /* 0x84 */ u16 activeEffectFlags3;
    /* 0x86 */ u16 accessoryEffectFlags3;
    /* 0x88 */ u16 activeEffectFlags4;
    /* 0x8A */ u16 accessoryEffectFlags4;
    /* 0x8C */ u16 activeEffectFlags7;
    /* 0x8E */ u16 accessoryEffectFlags7; // also gains CharacterWeaponData.flags once that weapon's conditionKind reads 0x64
    /* 0x90 */ u16 rowUseCounts[8]; // uses of each of the first seven action rows (BattleResolveSlotActionState); MenuGetCommandLearnPercent weighs them against the per-character MenuCommandLearnTable; one item effect adds 10 to each
    /* 0xA0 */ u_char gearId;
    /* 0xA1 */ u8 accessoryEffectFlags10; // the type-10 accessory flag word, summed not OR'ed, see MenuApplyEquippedItemBonuses
    /* 0xA2 */ undefined8 unkA2[0x2];
} GameCharacter; // size: 0xA4

typedef struct {
    /* 0x00 */ u16 flags; // OR'ed into GameGear.accessoryEffectFlags3's top nibble once conditionKind reads 100, see MenuApplyGearWeapons
    /* 0x02 */ u8 attack;
    // The weapon record's bytes 0x10 and 0x11, as BattleGearAmmoRecord (include/battle/actor.h)
    // names them: BattleLoadGearAmmo copies its chance and conditionKind over these two,
    // and BattleTryApplyGearCondition rolls the chance as a percent and switches on the kind.
    /* 0x03 */ u8 chance;
    /* 0x04 */ u8 conditionKind;
    /* 0x05 */ u8 weaponId; // the weapon this cached record holds, see BattleIsGearAmmoForEquippedWeapon
    /* 0x06 */ u16 unk6;
} GearWeaponData;

#define GEAR_ACCESSORY_BONUS_ATTACK 1 // effectType 9 and 10 accessories: added to attackPower
#define GEAR_ACCESSORY_BONUS_CHARGE 2 // effectType 11: the fuel a charge restores, in units of the first action row's cost
#define GEAR_ACCESSORY_BONUS_COUNT 3

typedef struct {
    /* 0x00 */ u8 unk0;
    /* 0x01 */ u8 unk1;
    /* 0x02 */ u8 frameId;
    /* 0x03 */ u8 engineId;
    /* 0x04 */ u8 extraWeaponIds[4];
    /* 0x08 */ u8 armorId;
    /* 0x09 */ u8 accessorySlots[3];
    /* 0x0C */ u8 weaponId[4];
    /* 0x10 */ GearWeaponData weaponData[3];
    /* 0x28 */ u8 unk28[0x10];
    /* 0x38 */ u16 fuel;
    /* 0x3A */ u16 maxFuel;
    /* 0x3C */ u8 engineOutput;
    // Both ApplyGearEngine functions copy these three bytes out of the engine record
    // (GearEngine.unkD into unk3D, GearEngine.attack into both unk3E and attack). The battle
    // copy of this record keeps attackPower plus its accessory bonus at 0x3E/0x3F.
    /* 0x3D */ u8 unk3D;
    /* 0x3E */ u8 unk3E;
    /* 0x3F */ u8 attack;
    /* 0x40 */ u16 defenseFromEquipment; // total of defense boosts from slot1 + slot 2 + slot 3
    /* 0x42 */ u16 etherDefenseFromEquipment;
    /* 0x44 */ u16 weightFromEquipment;
    /* 0x46 */ u16 unk46;
    /* 0x48 */ u16 accessoryEffectFlags9; // the type-9 accessory flag word, see GearShopMenuRecalculateGearStats
    /* 0x4A */ u8 weightPenalty; // subtracted from agility, see GearShopMenuGetGearWeightClassExcess
    /* 0x4B */ u8 unk4B;
    // Both ApplyGearAccessories functions clear the four bytes below and agilityPenaltyOffsets[]
    // and sum the three equipped accessories into them (GearAccessory.guardReduction,
    // .responsiveness and .agilityPenaltyOffsets[]); agilityFromEquipment is only cleared here. BattleSlotState
    // (include/battle/actor.h) shows what the battle does with them.
    /* 0x4C */ u8 guardReductionFromEquipment;
    /* 0x4D */ u8 responsivenessFromEquipment;
    /* 0x4E */ u8 agilityFromEquipment;
    /* 0x4F */ u8 accessoryHealTenths; // summed effectFlags of the type-5 accessories: tenths of maxHp the repair row restores; nonzero sets the pilot\'s statusFlags bit 0x8000
    /* 0x50 */ u8 agilityPenaltyOffsets[4];
    /* 0x54 */ u8 etherAmplificationFromEquipment; // added to etherAmplification for the total shown
    // Sums of the accessories' effectFlags by GEAR_ACCESSORY_BONUS_*; [0] is only cleared.
    /* 0x55 */ u8 accessoryBonuses[GEAR_ACCESSORY_BONUS_COUNT];
    /* 0x58 */ u16 unk58;
    /* 0x5A */ u16 unk5A;
    // From the weapon the gear carries: which of the gear's extra battle files it needs (one-based, 0
    // for none; BattleLoadActorFiles), then per weapon slot the one-based animation index a step
    // script's animation numbers count from (BattleRunActorStepScript).
    /* 0x5C */ u8 weaponFileIndex;
    /* 0x5D */ u8 weaponAnimIndexBase[3];
    /* 0x60 */ u32 hp;
    /* 0x64 */ u32 maxHp;
    /* 0x68 */ u16 weight;
    // Copied into the dressing room's unkAA stat slot by MenuFillDressingRoomGearStats and
    // GearShopMenuFillDressingRoomStats; no other code reads or writes it.
    /* 0x6A */ u16 unk6A;
    /* 0x6C */ u16 unk6C;
    /* 0x6E */ u16 accessoryEffectFlags4; // one bit per accessory attribute, accessoryEffectAmounts[] accumulates its magnitude per bit
    /* 0x70 */ u16 baseDefense; /* impacted by AR value of equipped armor */
    /* 0x72 */ u16 baseEtherDefense;
    /* 0x74 */ u8 attackPower;
    /* 0x75 */ u8 baseWeightClass; // the equipment weight class (weightFromEquipment / MENU_WEIGHT_POINTS_PER_CLASS) above it halves into weightPenalty
    /* 0x76 */ u8 unk76;
    /* 0x77 */ u8 unk77;
    /* 0x78 */ u8 unk78;
    /* 0x79 */ u8 unk79;
    /* 0x7A */ u16 unk7A;
    // The gear keeps the same 2-byte active/accessory effect word grid as the
    // character record it is copied from (GameCharacter and BattleTableEntry
    // name the words at these offsets); no matched code here reads these.
    /* 0x7C */ u16 activeEffectFlags1;
    /* 0x7E */ u16 accessoryEffectFlags1; // the type-1 accessory flag word, see GearShopMenuRecalculateGearStats
    /* 0x80 */ u16 activeEffectFlags2;
    /* 0x82 */ u16 accessoryEffectFlags2;
    /* 0x84 */ u16 activeEffectFlags3;
    /* 0x86 */ u16 accessoryEffectFlags3; // low 12 bits; the top nibble holds the equipped weapon's flags
    /* 0x88 */ u8 accessoryResistances[0x10]; // summed effectAmount of the accessories whose effectFlags set the matching accessoryEffectFlags4 bit
    /* 0x98 */ u8 agility;
    // Round-tripped through the save slot (MenuSaveGear, src/menu/main/misc11.c); the battle
    // copy takes it off both gear defenses.
    /* 0x99 */ u8 defensePenaltyPercent;
    /* 0x9a */ u8 unk9A;
    /* 0x9b */ u8 unk9B;
    // Both are copied into the dressing room's unkB5/guardReduction stat bytes. unk9D is loaded
    // from the gear frame (GearFrame.unk16) by both ApplyGearFrame functions; nothing in
    // the menus writes guardReduction. The game's frames all hold 0 there.
    /* 0x9c */ u8 guardReduction;
    /* 0x9d */ u8 unk9D;
    /* 0x9e */ u8 etherAmplification;
    /* 0x9f */ u8 responsivenessFromFrame;
    /* 0xA0 */ int unkA0;
} GameGear; // size: 0xA4

// g_GameState.mapNum: the low bits are the map number, and the world's maps start here.
#define WORLD_MAP_MAP_NUM_MASK 0x3FFF
#define WORLD_MAP_FIRST_MAP_NUM 0x400

// g_GameState.nextMapFlags: the scene id, and the bit set when a battle interrupted the
// map so that it resumes from its saved state.
#define WORLD_MAP_ENTRY_SCENE_MASK 0x7FFF
#define WORLD_MAP_ENTRY_RESUME 0x8000

// g_GameState.worldMapState: with the vehicle bit the low bits name the vehicle; the
// script position bit places the player at the position a script latched.
#define WORLD_MAP_STATE_VEHICLE 0x4000
#define WORLD_MAP_STATE_AT_SCRIPT_POS 0x2000
#define WORLD_MAP_STATE_VEHICLE_MASK 0x1FFF

// g_GameState.progressFlags: hyper mode is unlocked (FieldScriptUnlockHyperMode);
// FieldScriptCopyCharacter has filled character 9 (Shitan2) or 10 (Emerada2). With
// UNSPLIT_EXPERIENCE (no code here sets it) level and ether level each get a member's whole
// experience, the results hide the ether experience and both levels stop at 99.
#define GAME_PROGRESS_UNSPLIT_EXPERIENCE 0x8000
#define GAME_PROGRESS_HYPER_MODE 0x4000
#define GAME_PROGRESS_SHITAN2_COPIED 0x2000
#define GAME_PROGRESS_EMERADA2_COPIED 0x1000

// Field script variables, as indices of g_GameState.fieldScriptMemory (scripts and the
// field code address the same variable by byte, at twice the index): the map number
// the world map was left from, a (map number, x, z) triple per party slot, the disc
// number (MenuWaitForDiscChange), and one bit per minimap marker (two halfwords).
#define WORLD_MAP_VAR_MAP_NUM 2
#define WORLD_MAP_VAR_PARTY_MAP(slot) (0x15 + (slot) * 3)
#define WORLD_MAP_VAR_PARTY_X(slot) (WORLD_MAP_VAR_PARTY_MAP(slot) + 1)
#define WORLD_MAP_VAR_PARTY_Z(slot) (WORLD_MAP_VAR_PARTY_MAP(slot) + 2)
#define GAME_SCRIPT_VAR_DISC_NUMBER 0x52
#define WORLD_MAP_VAR_MINIMAP_MARKERS 0xFE

// g_GameState.strings: the 0x14 bytes SystemRenderStringEntry renders for one
// name. No code here reads a field of its own: the whole entry is passed as
// text, and SystemEncodeGlyphCodes rewrites it in place into u16 glyph codes
// (see MenuBuildSaveData in src/menu/main/misc3.c).
typedef struct {
    /* 0x00 */ u32 text[5];
} StringEntry; /* size: 0x14 */

typedef struct {
    // The character-side and the gear-side command bit masks: each is tested bit by bit
    // against the 13 learnable command rows (src/battle/main/misc13, whose battle reset
    // sets one bit per command the character has) and against the command-availability
    // masks (BattleCheckActorCommandAvailable). gearCommandMask is the word the gear's
    // accessories grant: MenuApplyGearAccessories clears its derived bits and recomputes
    // them from the pilot's accessory effect flags.
    /* 0x00 */ u16 commandMask;
    // One bit per ether row the character has learned, on foot and in a gear: the battle
    // ether menu lists a row and BattleTrySpendSlotMp lets it be cast only with its bit set.
    /* 0x02 */ u16 characterEtherMask;
    /* 0x04 */ u16 gearCommandMask;
    /* 0x06 */ u16 gearEtherMask;
    /* 0x08 */ s16 unk8;
    /* 0x0A */ s16 unkA;
    /* 0x0C */ u8 unkC;
    /* 0x0D */ u8 unkD;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ s16 unk10;
    /* 0x12 */ s16 unk12;
    /* 0x14 */ s16 unk14;
    /* 0x16 */ u8 unk16;
    /* 0x17 */ u8 gaugeMax; // the character's command gauge maximum, raised by level to 7 (BattleEndRaiseActionPoints); a battle start copies it into BattleSlotMenuStatus.gaugeMax
    /* 0x18 */ s16 unk18;
    /* 0x1A */ u16 statusFlags; // status bit mask, tested through BattleMaskHasStatusBit
    /* 0x1C */ u8 unk1C[4]; // read and written by nothing but whole-row copies
} GameSkillRow; /* size: 0x20 */

typedef struct {
    /* 0x0000 */ StringEntry strings[31];
    /* 0x026C */ GameCharacter characters[MAX_GAME_CHARACTERS];
    /* 0x0978 */ GameGear gears[MAX_GAME_GEARS];
    /* 0x1648 */ undefined8 unk1648[0x78];
    // One command/ether row per character.
    /* 0x16C0 */ GameSkillRow skillRows[MAX_GAME_CHARACTERS];
    // World map ground position in map units; << 12 gives the actor coordinate
    // WorldMapSetPositionFromState copies into g_WorldMapPlayerPosition.
    /* 0x1820 */ u16 worldMapPosX;
    /* 0x1822 */ u16 worldMapPosZ;
    // World map facing angle of the player actor, copied into g_WorldMapPlayerRotation
    // by WorldMapSetPositionFromState. The three party actors' angles follow it in
    // partyActorAngles (a u16[3] there); splitting that span changes the load schedule of
    // WorldMapInitPartyActorSprite0/1/2, so it stays opaque.
    /* 0x1824 */ u16 worldMapPlayerRotation;
    /* 0x1826 */ undefined8 partyActorAngles[0x6]; // +0x1824..+0x182B read as a u16[4] of actor angles
    // World map position a field script latches with the 0x17FC30 opcode, see
    // WorldMapGetGameStatePosition and FieldScriptSetWorldMapScriptPosition.
    /* 0x182C */ s16 scriptPosX;
    /* 0x182E */ s16 scriptPosY;
    /* 0x1830 */ s16 scriptPosZ;
    /* 0x1832 */ u16 scriptAngle;
    /* 0x1834 */ u16 worldMapState;
    // Set while the world-map menu holds the map's state (WorldMapEnterMenuMode
    // saves gearRide here and sets 1, WorldMapExitMenuMode and
    // WorldMapSetPositionFromState clear it).
    /* 0x1836 */ u16 worldMapMenuActive;
    /* 0x1838 */ u16 pad1838[2];
    /* 0x183C */ u16 savedGearRide[MAX_PARTY_MEMBERS]; // g_GameState.gearRide[] saved while a mode-4 map runs, compared back by WorldMapSyncGearRideActors
    /* 0x1842 */ u16 hideMinimap; // toggled by a SELECT press; while 0, WorldMapMainLoop calls WorldMapDrawMinimap
    /* 0x1844 */ u16 waypointModelX; // the world map's waypoint-following model in map units, saved across a map change
    /* 0x1846 */ u16 waypointModelZ;
    /* 0x1848 */ u16 waypointModelIndex; // the waypoint it is heading for, saved with them
    /* 0x184A */ u16 waypointModelPlaced; // 0 until the model has been placed once; after that the saved fields above decide its position
    // The drifting model's position, split as map units << 12 | fraction:
    // x = driftModelX << 12 | driftModelXFraction, likewise z
    // (FieldScriptSetDriftModelPosition writes the map-unit halves).
    /* 0x184C */ u16 driftModelXFraction;
    /* 0x184E */ undefined16 driftModelX;
    /* 0x1850 */ undefined16 driftModelZFraction;
    /* 0x1852 */ undefined16 driftModelZ;
    // Zero makes WorldMapInitDriftModelSlot place the model at its default start and count
    // this to 1; from then on it is placed from driftModelX/driftModelZ.
    // FieldScriptSetDriftModelPosition clears it when a script sets a new position, and
    // raises the flag below.
    /* 0x1854 */ undefined16 driftModelPlaced;
    // Set to 1 by FieldScriptSetDriftModelPosition beside driftModelPlaced = 0; nothing reads it.
    /* 0x1856 */ undefined16 unk1856;
    /* 0x1858 */ undefined8 unk1858[0xC8];
    /* 0x1920 */ undefined8 unk1920[0x4];
    /* 0x1924 */ u_int gold;
    // No code in the program reads or writes these eight bytes.
    /* 0x1928 */ undefined8 unk1928[0x8];
    /* 0x1930 */ u16 fieldScriptMemory[0x200]; // saved copy of g_FieldScriptMemory, see FieldScriptSyncMemoryWithGameState
    /* 0x1D30 */ undefined16 characterFlags;
    /* 0x1D32 */ u_short FrMask;
    /* 0x1D34 */ undefined8 partyMembers[MAX_PARTY_MEMBERS];
    /* 0x1D37 */ undefined8 unk1D37;

    // Inventory
    /* 0x1D38 */ u_char weaponQuantities[MAX_INVENTORY_WEAPONS];
    /* 0x1D9C */ u_char weaponIDs[MAX_INVENTORY_WEAPONS];
    /* 0x1E00 */ u_char accessoryQuantities[MAX_INVENTORY_ACCESSORIES];
    /* 0x1EC8 */ u_char accessoryIDs[MAX_INVENTORY_ACCESSORIES];
    /* 0x1F90 */ u_char itemQuantities[MAX_INVENTORY_ITEMS];
    /* 0x2026 */ u_char itemIDs[MAX_INVENTORY_ITEMS];

    /* 0x20BC */ undefined8 gearWeaponsQty[0x64];
    /* 0x2120 */ undefined8 gearWeaponsIds[0x64];
    /* 0x2184 */ undefined8 gearPartsQty[0x96];
    /* 0x221A */ undefined8 gearPartsIds[0x96];
    /* 0x22B0 */ undefined8 unk22B0;
    /* 0x22B1 */ undefined8 gearRide[MAX_PARTY_MEMBERS];
    /* 0x22B4 */ undefined8 unk22B4[0x2];
    // 0x4000 unlocks hyper mode (FieldScriptUnlockHyperMode); FieldScriptCopyCharacter ORs
    // 0x2000 into it for character 9 and 0x1000 for character 10, which
    // MenuFillDressingRoomGearStats tests.
    /* 0x22B6 */ undefined16 progressFlags;
    // Rounds left of each ammo, indexed by item id less AMMO_ITEM_ID_FIRST
    /* 0x22B8 */ u8 weaponAmmo[NUM_AMMO_ITEMS];
    /* 0x22E8 */ u8 gearWeaponAmmo[NUM_AMMO_ITEMS];
    // One bit per character id the member change menu refuses to swap: FieldScriptSetCharacterLocked
    // sets or clears the bit of the character a script names.
    /* 0x2318 */ u16 lockedCharacterFlags;
    /* 0x231A */ u16 mapNum;
    // The 12-bit angle a pending map entry uses, set with mapNum by
    // FieldScriptVMHandlerChangeToWorldMap: an 8-step direction << 9, or the
    // current sceneAngle turned 180 degrees when the script passes -1.
    /* 0x231C */ u16 entryAngle;
    // The other two arguments of that opcode: its second is stored here, which the world
    // map takes as g_WorldMapAreaIndex, and its fourth in nextMapFlags.
    // FieldScriptSyncMemoryWithGameState and FieldAdvanceGameState also copy
    // fieldScriptMemory[1] into nextMapFlags.
    /* 0x231E */ undefined16 worldMapAreaIndex;
    // The flags word of the pending map entry, set with mapNum and entryAngle.
    /* 0x2320 */ u16 nextMapFlags;
    /* 0x2322 */ u16 wdsBankIndex;
    /* 0x2324 */ u16 battleWordTable[0x10]; // g_BattleWordTable while it sits in a save file, see MenuApplySaveSlot
    // The battling minigame's saved settings: one bit per entry of its select screen, then
    // the packed option word (BattleApplyOptionWord, src/battling/main/misc11.c).
    /* 0x2344 */ u8 battleSlotBits[8];
    /* 0x234C */ u32 battleOptionFlags;
    // Saved with the rest, touched by no other code.
    /* 0x2350 */ undefined8 unk2350[0x8];
} GameState; // size: 0x2358

extern GameState g_GameState;
extern GameState* g_pGameState;
extern int g_GamePartyMembers[MAX_PARTY_MEMBERS];

extern void BattlingSetMainTaskIndex(int);
extern void ChangeGameState(unsigned int state);
extern int GameCharacterGetGearID(int characterIndex);
extern void GameCheckAndHandleSoftReset(void);
extern void GameLoadDefaultState(void);
extern void GamePartySyncSkinData(void);
extern void GamePartySyncStreamedData(void);
extern u8 GameRandomByteRange(s32 min, u8 max);
extern void GameShowSplashScreen(void);
extern void GameSoftReset(void);
extern void GameStartEncounterLoad(void);
extern void GameWaitForCdData(void);
extern void* LoadGameStateOverlay(unsigned int overlayIndex);

extern u8 g_BattleActorSpritesSuspended;
extern IVEC3 g_BattleCameraScriptEye;
extern IVEC3 g_BattleCameraScriptLookAt;
extern u16 g_BattleClock;
extern u8 g_BattleExitState;
extern u8 g_BattleRequestedDifficultyLevel;
extern u8 g_BattleRequestedMatchCount;
extern u8 g_BattleRequestedMode;
extern u8 g_BattleRequestedEffectOverlayId;
// g_BattleResultCode, set by battling and read by the field script. Bit 7: the player lost,
// and the rest says what BattleSetResultCode saw first.
#define BATTLE_RESULT_CODE_WIN 1
#define BATTLE_RESULT_CODE_WIN_HIGH_GAUGE 2
#define BATTLE_RESULT_CODE_WIN_LOW_GAUGE 3
#define BATTLE_RESULT_CODE_TUTORIAL_END 0x7F
#define BATTLE_RESULT_CODE_LOSS 0x81 // none of the others
#define BATTLE_RESULT_CODE_LOSS_NO_SHOT 0x82
#define BATTLE_RESULT_CODE_LOSS_SHOT_SPENT 0x83
#define BATTLE_RESULT_CODE_LOSS_DASH_SPENT 0x84
#define BATTLE_RESULT_CODE_LOSS_BOTH_SPENT 0x85
#define BATTLE_RESULT_CODE_LOSS_FOE_HIGH_GAUGE 0x86
#define BATTLE_RESULT_CODE_LOSS_FOE_LOW_GAUGE 0x87
#define BATTLE_RESULT_CODE_LOSS_NO_ATTACK 0x88
extern u8 g_BattleResultCode;
extern SoundFile* g_BattleSoundBankMain; // SEDS file of the battle's own sound effects: bank 0 of the step scripts
extern u16 g_BattleStageFileIndex; // stage file index the next stage load uses; BattleLoadStageActor clears it
extern u8 g_BattleEffectOverlayLoadDone;
extern u8 g_BattleStageLoadQueued; // set once the stage's archive reads are queued; BattleRequestStageLoad clears it
extern u8 g_BattleTransitionFlag;
extern u16 g_BattleWordTable[0x10];
extern u8 g_BattlingRequestedStartEntry0; // the two entries battling copies to g_BattleStartEntry0/1
extern u8 g_BattlingRequestedStartEntry1;
extern void* g_CurGameStateOverlayBuffer;
extern unsigned int g_CurGameStateOverlayID;
extern s32 g_FieldDisableCompassRender;
extern s32 g_FieldDisableGearRender;
extern u_char g_FieldDiscChangeFade;
extern u8 g_FieldGearToggleBlocked;
extern s32 g_FieldP2RenderToggle;
extern s32 g_FieldPartyActorSlots[MAX_PARTY_MEMBERS];
extern s32 g_FieldPartyGearActorIndices[MAX_PARTY_MEMBERS];
extern s32 g_FieldPendingRequestCount;
extern s32 g_FieldScreenSetupDone;
extern s32 g_FieldScriptTimerFlags;
extern s32 g_FieldScriptTimerFrameCounter;
extern s32 g_FieldSuppressStateChange;
extern s32 g_FieldTextRenderEnabled;
extern s32 g_GameAudioAndWdsLoaded;
extern s32 g_GameAudioFadeInPending;
extern s32 g_GameAudioManagerRunning;
extern SoundWDSEntry* g_GameCurLoadedWDS;
// NONE: cleared by the game reset, the field and menu setup and a won battle.
// BATTLE_EVENT: the battle was lost after an event script asked for a disc change; the
// battle's end then collects no spoils. 1 and 2 have setters of unlike kinds.
#define GAME_DISC_CHANGE_NONE 0
#define GAME_DISC_CHANGE_BATTLE_EVENT 3
extern u8 g_GameDiscChangeRequest;
extern u8 g_GameEncounterIndex;
extern u8 g_GameEncounterLoadPending;
extern u8 g_GameEncounterRecords[];
extern s32 g_GameHasLoadedWDS;
extern s32 g_GameLoadedWdsBankIndex;
extern s32 g_GameLoadedWdsStreamId;
extern s32 g_GamePartyMemberSkins[MAX_PARTY_MEMBERS];
extern s32 g_GamePartyQueuedSkinKind;
extern s32 g_GamePartySkinsInitialized;
extern s32 g_GamePartyUsesGearSkins;
extern s32 g_GameRequestedWdsBankIndex;
extern u8 g_GameResumeScene;
extern s32 g_GameReusePendingAudioManager;
extern s32 g_GameSceneMapNum;
extern void* g_GameStagedFileBuffer; // File buffer
extern s32 g_GameStagedFileIndex;
extern int g_GameStagedFileSize; // File size
extern s32 g_GameStagedFileSyncCount;
extern s32 g_GameStagedFileTag;
extern void* g_GameUITextureFileBuffer;
extern s32 g_GameUITextureFileStaged;
extern s32 g_GameWdsBankHeaderReadPending;
extern s32 g_GameWdsBankLoadState;
extern void* g_GameWdsEntries[];
extern s32 g_GameWdsEntryFreed;
extern s16 g_GameWdsEntryReleased;
extern SoundWDSEntry* g_GameWdsEntrySlot3;
extern s32 g_GameWdsFileLoadState;
extern s32 g_GameWdsStreamInProgress;
// MovieRequest.section
#define MOVIE_REQUEST_SECTION_MASK 0x7F
#define MOVIE_REQUEST_CUSTOM_LENGTH 0x80 // play g_MovieRequestTotalFrames frames
#define MOVIE_REQUEST_NONE 0xFF

// The movie the next movie state plays, and the game state it goes to afterwards.
typedef struct {
    /* 0x0 */ u8 section; // archive section and MOVIE_REQUEST_CUSTOM_LENGTH, or MOVIE_REQUEST_NONE
    /* 0x1 */ u8 file;
    /* 0x2 */ u8 returnGameState;
    /* 0x3 */ u8 streamMode;
} MovieRequest; // Size: 0x4

extern MovieRequest g_MovieRequest;
extern void* g_PartyDataBuffers[];
extern void* g_PartyStreamDataPointers[];
extern u8 g_ShopIndex;
extern s32 g_WorldMapAudioManagerLoaded;
extern s16 g_FieldPartyGearRideSnapshot[MAX_PARTY_MEMBERS];
extern SoundWDSEntry* g_FieldWdsFileEntry;
extern s32 g_GameAudioManagerVolumeRestorePending;

extern void ArchiveLoadFileToPinnedBuffer(int index);
extern void ArchiveLoadStreamedFilePair(void);
extern void GamePartySignalReinitialize(void);
extern void GamePartyStreamLoadSkinData(int loadCommonFiles);
extern void HeapResetUser();

// Shared by several units.
extern CdlCB CD_cbready;
extern unsigned char CD_com;
extern int CD_debug;
extern unsigned char CD_mode;
extern CdlLOC CD_pos;
extern u8 g_BattleResumeAudioFadePending;
extern char g_CdNoneText; // "none"
extern volatile u_long* g_GpuDma2Chcr;
extern volatile u_long* g_GpuDma2Madr;
extern volatile u_long* g_GpuDmaDpcr;
extern volatile u_long* g_GpuGp0Port; // GP0: commands written here, GPUREAD read here
extern volatile u_long* g_GpuGp1Port; // GP1: status read here, GP1 commands written here
extern u_char g_GpuOpcodeShadow[]; // one byte per GP0 command
extern u_char g_GraphQue;
extern u_char g_GraphReverse;
extern u_char g_GraphType;
extern u16 g_MovieRequestTotalFrames;

#endif
