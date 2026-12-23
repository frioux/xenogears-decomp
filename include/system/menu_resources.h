#ifndef _XENO_MENU_RESOURCES_H
#define _XENO_MENU_RESOURCES_H

#include "common.h"
#include "psyq/libgpu.h"

#define MENU_RESOURCE_NONE 0xFFFF

#define MENU_TEX_STRING_ATTACK 0xDE

#define MENU_TEX_STRING_DEFENSE 0xE0

#define MENU_TEX_PLUS 0xE3

#define MENU_TEX_MINUS 0xE5

// The "- <==> +" graphics used in shop windows to explain quantities
#define MENU_TEX_QUANTITY_EXPLANATION 0xF2

#define MENU_TEX_WINDOW_BORDER_TOP_LEFT 0xFD
#define MENU_TEX_WINDOW_BORDER_TOP 0xFE
#define MENU_TEX_WINDOW_BORDER_TOP_RIGHT 0xFF
#define MENU_TEX_WINDOW_BORDER_LEFT 0x100
#define MENU_TEX_WINDOW_BORDER_RIGHT 0x101
#define MENU_TEX_WINDOW_BORDER_BOTTOM_LEFT 0x102
#define MENU_TEX_WINDOW_BORDER_BOTTOM 0x103
#define MENU_TEX_WINDOW_BORDER_BOTTOM_RIGHT 0x104

#define MENU_TEX_SCROLL_BAR_ORNAMENT 0x105
#define MENU_TEX_SCROLL_BAR_EMPTY 0x106
#define MENU_TEX_SCROLL_BAR_HANDLE 0x107

#define MENU_TEX_POINTER_CURSOR 0x108

// ':' between the fields of the play time display
#define MENU_TEX_PLAY_TIME_COLON 0xEE

// These are all the same ball cursor texture, the only difference
// is their position on the screen
#define MENU_TEX_BALL_CURSOR_1 0x109
#define MENU_TEX_BALL_CURSOR_2 0x10A
#define MENU_TEX_BALL_CURSOR_3 0x10B
#define MENU_TEX_BALL_CURSOR_4 0x10C
#define MENU_TEX_BALL_CURSOR_5 0x10D
#define MENU_TEX_BALL_CURSOR_6 0x10E
#define MENU_TEX_BALL_CURSOR_7 0x10F
#define MENU_TEX_BALL_CURSOR_8 0x110
#define MENU_TEX_BALL_CURSOR_9 0x111
#define MENU_TEX_BALL_CURSOR_10 0x112
#define MENU_TEX_BALL_CURSOR_11 0x113
#define MENU_TEX_BALL_CURSOR_12 0x114
#define MENU_TEX_BALL_CURSOR_13 0x115
#define MENU_TEX_BALL_CURSOR_1_ACTIVE (0x109 + 0xD)
#define MENU_TEX_BALL_CURSOR_2_ACTIVE (0x10A + 0xD)
#define MENU_TEX_BALL_CURSOR_3_ACTIVE (0x10B + 0xD)
// ... 0x121

#define MENU_TEX_STRING_FILE 0x130
// #define MENU_TEX_STRING_EXIT 0x131 - Same as 0x137, different position
#define MENU_TEX_STRING_SKILLS 0x132
#define MENU_TEX_STRING_ABILITIES 0x133
#define MENU_TEX_STRING_EQUIP 0x134
#define MENU_TEX_STRING_BUY 0x135
#define MENU_TEX_STRING_SELL 0x136
#define MENU_TEX_STRING_EXIT 0x137
#define MENU_TEX_STRING_ITEMS 0x138
// #define MENU_TEX_WEAPONS 0x139 - Same 0x144, but differently positioned
#define MENU_TEX_STEREO 0x140
#define MENU_TEX_WIDE_STEREO 0x141
#define MENU_TEX_MONO 0x142
#define MENU_TEX_STRING_TUNE_UP 0x143
#define MENU_TEX_STRING_WEAPONS 0x144
#define MENU_TEX_STRING_PARTS 0x145
#define MENU_TEX_STRING_FUEL 0x146
#define MENU_TEX_STRING_ENGINE 0x147
#define MENU_TEX_STRING_FRAME 0x148
#define MENU_TEX_STRING_ARMOR 0x149
#define MENU_TEX_PORTRAIT_PARTY_MEMBER_1 0x14B
#define MENU_TEX_PORTRAIT_PARTY_MEMBER_2 0x14C
#define MENU_TEX_PORTRAIT_PARTY_MEMBER_3 0x14D

#define MENU_TEX_CHARACTER_PORTRAITS_SMALL 0x14E
#define MENU_TEX_FEI_PORTRAIT_SMALL 0x14E
#define MENU_TEX_ELLY_PORTRAIT_SMALL 0x14F
#define MENU_TEX_CITAN_PORTRAIT_SMALL 0x150
#define MENU_TEX_BART_PORTRAIT_SMALL 0x151
#define MENU_TEX_BILLY_PORTRAIT_SMALL 0x152
#define MENU_TEX_RICO_PORTRAIT_SMALL 0x153
#define MENU_TEX_EMERALDA_YOUNG_PORTRAIT_SMALL 0x154
#define MENU_TEX_CHU_CHU_PORTRAIT_SMALL 0x155
#define MENU_TEX_MARIA_PORTRAIT_SMALL 0x156
#define MENU_TEX_UNUSED_PORTRAIT_SMALL 0x157 // Possibly intended for Margie?
#define MENU_TEX_EMERALDA_ADULT_PORTRAIT_SMALL 0x158

// Start of arrow cursor frames, 5 frames total: 0x15B, 0x15C, 0x15D, 0x15E, 0x15F
#define MENU_TEX_ARROW_CURSOR 0x15B

#define MENU_TEX_L1_RED_ARROW 0x164
#define MENU_TEX_R1_RED_ARROW 0x165

/* String IDs */
#define MENU_STRING_NONE 0xFF
#define MENU_STRING_CANCEL_ALL_PURCHASES 0x8C
#define MENU_STRING_NOT_AN_UPGRADE 0xAF
#define MENU_STRING_BUY_ANYWAY 0xB2
#define MENU_STRING_CONFIRM_PURCHASE 0xA3
#define MENU_STRING_CONFIRM_SELL 0x95

/*
 * Menu Resource type definitions
 */

/**
 * This maps to the header of the file. The actual length of offsets[] is contained in count.
 *
 * The 0-length array is a workaround to not having C99 features like Flexible Array Member (FAM) that allows
 * you to write 'u16 offsets[];'
 */
typedef struct {
    u32 count;
    u16 offsets[0];
} MenuResourceDirectory; /* size: (2 * count) + 4 */

/* This is the actual record structure */
typedef struct {
    /* 0x00 */ u16 u;
    /* 0x02 */ s16 v;
    /* 0x04 */ u16 width;
    /* 0x06 */ u16 height;
    /* 0x08 */ u16 x;
    /* 0x0A */ s16 y;
    /* 0x0C */ s16 unkC;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ s16 texPageId;
    /* 0x12 */ s16 clutX;
    /* 0x14 */ s16 clutY;
    /* 0x16 */ u16 texPageX;
    /* 0x18 */ s16 texPageY;
    /* 0x1A */ u8 flipX;
    /* 0x1B */ u8 flipY;
} MenuResourceTextureMetadata;

/*
 * Menu Resource Directory Entries (dirent)
 */

typedef struct {
    s16 count;
    s16 pad;
    MenuResourceTextureMetadata data[0];
} MenuResourceDirentTextureMetadata; /* size: (count * sizeof(MenuResourceTextureMetadata)) + 4 */

// One sprite of a menu resource dirent, converted to screen space with its
// tpage/clut resolved. x/y stay unsigned: they are added to a screen offset.
typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 y;
    /* 0x04 */ u8 u;
    /* 0x05 */ u8 v;
    /* 0x06 */ u8 width;
    /* 0x07 */ u8 height;
    /* 0x08 */ u16 unk8;
    /* 0x0A */ u16 tpage;
    /* 0x0C */ u16 clut;
    /* 0x0E */ u8 unkE[0xA];
} MenuResourceSprite; // Size: 0x18

extern void GfxDrawResourceSprites(MenuResourceDirectory* dir, u32 index, s32 x, s32 y, u_long* ot);
extern void ResourceHelperGetTexCoords(MenuResourceDirectory *dir, u32 index, s32* outDirentCount, s32* outtexPageId, s32* outClutX, s32* outClutY, s32* outTexPageX, s32* outTexPageY);

extern s32 ResourceHelperGetSpriteList(MenuResourceDirectory* dir, u32 index, MenuResourceSprite* out, s16 x, s16 y);

// Menu resource id of the 'E' drawn over the portrait of a character that can equip the item
#define MENU_TEX_EQUIP_MARK 0xE

#endif
