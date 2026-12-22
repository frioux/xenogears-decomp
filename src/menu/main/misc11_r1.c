#include "common.h"

#include "system/menu.h"


u8 MenuGetGearWeightClassExcess(u8 gearId) {
    GameGear* pGear;
    u_short weightClass;
    s16 value;

    pGear = &g_GameState.gears[gearId];
    weightClass = pGear->weightFromEquipment / MENU_WEIGHT_POINTS_PER_CLASS;
    value = (weightClass - pGear->baseWeightClass) / 2;
    if (value < 0) {
        value = 0;
    }
    return value;
}

// One 0x28-byte action record of pDressingRoom->pGearBlocks[], as far as this unit
// reaches (misc9 walks the same records; battle has them as BattleRow).
typedef struct {
    /* 0x00 */ u8 unk0[0x24];
    /* 0x24 */ u16 fuelCost;
    /* 0x26 */ u8 unk26[0x2];
} MenuEquipmentSlotRecord; // Size: 0x28

// Sets record 37's fuel cost to 1/45 of the gear's maxHp, rounded down to a multiple of ten.
void MenuSetGearHpScaled(MenuDressingRoom* pDressingRoom, u8 gearId) {
    MenuEquipmentSlotRecord* pRecord;

    pRecord = (MenuEquipmentSlotRecord*)pDressingRoom->pGearBlocks[gearId];
    pRecord += 37;
    pRecord->fuelCost = g_GameState.gears[gearId].maxHp / 10 * 2 / 9;
    pRecord->fuelCost = pRecord->fuelCost / 10 * 10;
}
