#ifndef _XENO_BATTLE_WORK_H
#define _XENO_BATTLE_WORK_H

#include "psyq/libgpu.h"
#include "system/sound.h"
#include "system/menu.h"

// BattleWork.panelMode: build the panel, draw it scaled, animate it, or shrink it and then animate.
#define BATTLE_PANEL_MODE_BUILD 0
#define BATTLE_PANEL_MODE_SCALED 1
#define BATTLE_PANEL_MODE_ANIMATE 2
#define BATTLE_PANEL_MODE_SHRINK 3

// BattleWork.primState: the window whose prims BattleAddDisplayStatePrims adds.
#define BATTLE_PRIM_STATE_NONE 0
#define BATTLE_PRIM_STATE_ABILITY_MENU 1
#define BATTLE_PRIM_STATE_COMMAND_GRID 2
#define BATTLE_PRIM_STATE_COMBO_MENU 3
#define BATTLE_PRIM_STATE_COMMAND_LIST 4
#define BATTLE_PRIM_STATE_AMMO_WINDOW 5

// Per-frame battle display state (g_BattleDisplayState): the flags and atlas indices the
// battle draw units read while building the ordering table. misc1's
// BattleRunScene allocates it at exactly this size.
typedef struct {
    /* 0x000 */ RECT texWindowRects[6]; // texture windows the tile draw modes are set with: the whole page, then each tile's texel rect
    /* 0x030 */ u32 sourceWordOffset; // word offset into the sub-image source BattleUploadImageFrame loads, 4 words per upload
    /* 0x034 */ s32 x; // screen x of the sprite the move steps carry
    /* 0x038 */ s32 unk38;
    /* 0x03C */ s32 xTarget; // x the move ramps to; xStep is derived from the distance to it
    /* 0x040 */ s32 unk40;
    /* 0x044 */ s32 y; // screen y of the sprite the move steps carry
    /* 0x048 */ s32 unk48;
    /* 0x04C */ s32 yTarget; // y the move ramps to; yStep is the distance to it and the move ends once y passes it
    /* 0x050 */ s32 unk50;
    /* 0x054 */ s32 xStep; // 8.8 increment xOffset takes per moveStep
    /* 0x058 */ s32 unk58;
    /* 0x05C */ s32 yStep; // 8.8 increment yOffset takes per moveStep
    /* 0x060 */ s32 unk60;
    /* 0x064 */ s32 xOffset; // 8.8 offset added to x, stepped once per moveSteps
    /* 0x068 */ s32 unk68;
    /* 0x06C */ s32 yOffset; // 8.8 offset added to y, stepped once per moveSteps
    /* 0x070 */ u8 unk70[0x4];
    /* 0x074 */ u8 panelPackageCounts[3]; // packages each slot's stat panel appended to its panelPrims
    /* 0x077 */ u8 scaledPanelPackageCount; // the same count for the panel drawn at 1.0 scale, in scaledPanelPrims
    /* 0x078 */ u8 slotPanelPackageCounts[3]; // packages each slot's panel appended to its slotPanelPrims, drawn while panelPending[slot] is set
    /* 0x07B */ u8 actorSpritePackageCount; // packages built in actorSpritePrims
    /* 0x07C */ u8 statRedrawPending[3]; // per slot: its hp, mp or gauge changed, so the next frame redraws the slot's digits
    /* 0x07F */ u8 panelActive[4]; // while set, that gauge bar pair is added to the ordering table: the three slots' bars, then the vertical one
    /* 0x083 */ u8 slotListPrimStart; // prim start of the one package in each slotListPrims row
    /* 0x084 */ u8 panelPrimStart[3]; // prim index each slot's stat panel was built at
    /* 0x087 */ u8 scaledPanelPrimStart; // the same index for the panel drawn at 1.0 scale
    /* 0x088 */ u8 unk88[0x6];
    /* 0x08E */ u8 effectSlotActive; // raised once the char-4 panel has built slot 0's graphics, cleared after freeing that slot's buffers
    /* 0x08F */ u8 learnedSkillActive; // battle_end's window of a skill just learned
    /* 0x090 */ u8 panelMode[3]; // BATTLE_PANEL_MODE_*: which panel the slot draws
    /* 0x093 */ u8 statDigitPrimStart[3]; // prim index each slot's stat digits were built at
    /* 0x096 */ u8 stringTableLoaded; // set while g_BattleEntry3StringTable holds the archive entry 3 string table
    /* 0x097 */ u8 primRowCount; // lines built in gaugeMarks
    /* 0x098 */ u8 primRowStart; // prim index they were built at
    /* 0x099 */ u8 valueSpritePrimStart[3]; // prim index each slot's value digits were built at
    /* 0x09C */ u8 spriteColumnPending; // set when spriteColumnPrims has prims to add
    /* 0x09D */ u8 menuColumnPending; // set when menuColumnPrims has prims to add
    /* 0x09E */ u8 cursorPending; // set when cursorPrims has prims to add
    /* 0x09F */ u8 unk9F;
    /* 0x0A0 */ u8 experiencePageActive; // set while battle_end shows the experience page: BattleUpdateFrameScreenMode0 returns unless set
    /* 0x0A1 */ u8 statPageActive; // battle_end's window of the stats a level-up raised
    /* 0x0A2 */ u8 slotPanelPrimStart; // prim index those slot panel packages were built at
    /* 0x0A3 */ u8 primStart; // prim index tilePrimLists was built at
    /* 0x0A4 */ u8 actorSpritePrimStart; // prim index actorSpritePrims was built at
    /* 0x0A5 */ u8 spriteColumnPrimStart;
    /* 0x0A6 */ u8 menuColumnPrimStart;
    /* 0x0A7 */ u8 cursorPrimStart;
    /* 0x0A8 */ u8 spriteWorkListsPending; // set when g_BattleSpriteColumnWork's lists have prims
    /* 0x0A9 */ u8 moveSteps; // position interpolation steps accumulated, 6 per frame
    /* 0x0AA */ u8 frameCount; // incremented every update; the sub-image upload runs on odd values
    /* 0x0AB */ u8 sizeSteps; // size increment steps accumulated, 1 per frame
    /* 0x0AC */ u8 spoilsActive; // battle_end's gold and item windows
    /* 0x0AD */ u8 gearPanelActive; // set while the gear command panel is up
    /* 0x0AE */ u8 slotStringTableLoaded; // set while g_BattleSlotStringTable holds the slot's archive string table
    /* 0x0AF */ u8 actorSpriteActive; // set while the actor's actorSpritePrims is live
    /* 0x0B0 */ u8 primFlags[7]; // per window (g_BattleSlotGraphics): while set, its prims are drawn; 4 and 5 are the two text windows
    /* 0x0B7 */ u8 primState; // BATTLE_PRIM_STATE_*: which prim set is up
    /* 0x0B8 */ u8 rectExpandActive[7]; // per slot: while set, the slot's rect grows toward its target size
    /* 0x0BF */ u8 rectExpandDone[7]; // per slot: set once w and h reached the target size
    /* 0x0C6 */ u8 pulseTriangleActive; // BattleUpdatePulseTriangles returns unless set
    /* 0x0C7 */ u8 actorPrimListsPending; // set while the actor's prim lists in g_BattleSpriteColumnWork are to be added
    /* 0x0C8 */ u8 packagePending; // set when a package of BattlePrimPool is to be added
    /* 0x0C9 */ u8 stringPending; // set while g_BattleRenderString is to be drawn
    /* 0x0CA */ u8 slotTimersActive; // set to tick the g_BattlePrimPool timers down
    /* 0x0CB */ u8 primListsPending; // set when tilePrimLists has prims to add
    /* 0x0CC */ u8 panelPending[3]; // per slot: set when the slot's panel has packages for the ordering table to add
    /* 0x0CF */ u8 battleMenuOpen; // while zero both pause loops post BATTLE_MENU_EVENT_EXIT; nothing writes it in retail
    /* 0x0D0 */ s32 packageCounts[2]; // packages appended to each list of tilePrimLists
    /* 0x0D8 */ u8 unkD8[0x8];
    /* 0x0E0 */ s32 statSpriteCount[3]; // packages BattleRenderSlotGearHpDigits appended for the slot
    /* 0x0EC */ s32 valueSpriteCount[3]; // packages BattleRenderSlotGaugeDigits appended for the slot
    /* 0x0F8 */ s32 spriteColumnPackageCount;
    /* 0x0FC */ s32 menuColumnPackageCount;
    /* 0x100 */ s32 cursorPackageCount;
    /* 0x104 */ u16 panelScale; // scale the animating panel is drawn at, stepped by 0x66 per sizeStep
    /* 0x106 */ u16 panelAngle; // rotation angle of that draw, stepped by 0x80 per sizeStep
    /* 0x108 */ u8 unk108[0x4];
} BattleWork; // Size: 0x10C

extern BattleWork *g_BattleDisplayState;

// The per-tile texture parameters BattleInitTilePrims feeds to GetTPage and
// GetClut (g_BattleGraphicsWork + 0xA234, stride 0x18).
typedef struct {
    /* 0x00 */ s32 direntCount; // resource directory entry count ResourceHelperGetTexCoords returns for this tile
    /* 0x04 */ s32 tp; // GetTPage depth mode
    /* 0x08 */ s32 clutX;
    /* 0x0C */ s32 clutY;
    /* 0x10 */ s32 texPageX;
    /* 0x14 */ s32 texPageY;
} BattleTileTexture; // Size: 0x18

// The pool g_BattleGraphicsWork->pPacketPrims points at (0x670 bytes): the prims of the
// menu text and cells, a pair per element (one prim for each frame buffer), then the
// buffer each group was last built for and whether it has prims to add.
typedef struct {
    /* 0x000 */ POLY_FT4 textQuads[4][2]; // the name rows' texture in up to four pieces
    /* 0x140 */ POLY_FT4 titleQuads[2];
    /* 0x190 */ POLY_FT4 digitQuads[6]; // three pairs, digitCount of them drawn; the menu cell uses the first for its use counts
    /* 0x280 */ POLY_FT4 lineQuads[2][2]; // the two lines of the description string
    /* 0x320 */ POLY_FT4 rowIconQuads[2];
    /* 0x370 */ POLY_FT4 targetIconQuads[2];
    /* 0x3C0 */ POLY_FT4 cellIconQuads[2];
    /* 0x410 */ POLY_FT4 cellPanelQuads[2];
    /* 0x460 */ POLY_FT4 numberQuads[4][2]; // the tens and ones of the slot's two command counts
    /* 0x5A0 */ POLY_FT4 cellFrameQuads[2]; // the one sprite package of the cell frame
    /* 0x5F0 */ POLY_G4 gouraudQuads[2]; // the gauge's filled part
    /* 0x638 */ POLY_F4 flatQuads[2]; // and its empty part
    /* 0x668 */ u8 textPrimStart; // buffer index textQuads was built at
    /* 0x669 */ u8 textPending; // while set, textQuads has prims to add
    /* 0x66A */ u8 cellPrimStart; // buffer index of titleQuads through targetIconQuads
    /* 0x66B */ u8 cellPending;
    /* 0x66C */ u8 numberPrimStart; // buffer index of cellIconQuads through flatQuads
    /* 0x66D */ u8 labelDrawn; // set by the cell that drew its label string
    /* 0x66E */ u8 digitCount; // digit prims written into digitQuads
    /* 0x66F */ u8 numberPending;
} BattlePacketPool; // Size: 0x670

// BattleDigitPanel.status: the saved gauge (the first list) or the gear's fuel (the second).
#define BATTLE_DIGIT_PANEL_NONE 0
#define BATTLE_DIGIT_PANEL_GAUGE 1
#define BATTLE_DIGIT_PANEL_FUEL 2

// One party slot's gauge digits: a list per gauge they can show, storedGauge then fuel.
typedef struct {
    /* 0x000 */ POLY_FT4 lists[2][4];
    /* 0x140 */ u8 unk140[0xA0];
    /* 0x1E0 */ u8 primStart;
    /* 0x1E1 */ u8 status; // BATTLE_DIGIT_PANEL_*: which of the two lists is drawn
    /* 0x1E2 */ u8 packageCount[2];
} BattleDigitPanel; // Size: 0x1E4

// The battle draw work block (g_BattleGraphicsWork), which misc1 allocates at exactly this size.
// A POLY_FT4 list holds sprite packages: two prims each, one per render context.
typedef struct {
    /* 0x0000 */ POLY_FT4 slotPanelPrims[3][12];
    /* 0x05A0 */ POLY_GT4 gaugeBars[8]; // a pair per render context: the three slots' bars, then the vertical one
    /* 0x0740 */ POLY_G4 gauges[6];
    /* 0x0818 */ POLY_FT4 slotListPrims[3][2];
    /* 0x0908 */ LINE_F2 gaugeMarks[12];
    /* 0x09C8 */ POLY_FT4 actorSpritePrims[12];
    /* 0x0BA8 */ POLY_FT4 spriteColumnPrims[120];
    /* 0x1E68 */ POLY_FT4 menuColumnPrims[60];
    /* 0x27C8 */ POLY_FT4 cursorPrims[40];
    /* 0x2E08 */ POLY_FT4 panelPrims[3][20]; // each slot's stat panel
    /* 0x3768 */ POLY_FT4 scaledPanelPrims[20]; // and the one panel that is moving
    /* 0x3A88 */ POLY_FT4 statPrims[3][80];
    /* 0x6008 */ POLY_FT4 valuePrims[3][8];
    /* 0x63C8 */ POLY_F4 turnMarkerPolys[2]; // the quad that pulses at the acting slot, one per render context
    /* 0x63F8 */ DR_MODE turnMarkerModes[2]; // and its draw modes
    /* 0x6410 */ s32 turnMarkerShade; // its grey level, stepped by 4 up to 0x81 and back down to 0
    /* 0x6414 */ u8 turnMarkerPrimStart; // render context the marker was built for
    /* 0x6415 */ u8 turnMarkerVisible;
    /* 0x6416 */ u8 turnMarkerDir; // 0 while the shade counts up, 1 while it counts down
    /* 0x6417 */ u8 unk6417[0x5];
    /* 0x641C */ POLY_FT4 tilePrimLists[2][100];
    /* 0x835C */ BattleDigitPanel digitPanels[3];
    /* 0x8908 */ DR_MODE drawModes[4]; // a pair with the tile atlas as texture window, then a pair with the whole page
    /* 0x8938 */ u8 unk8938[0x18];
    /* 0x8950 */ RECT uploadRect[4]; // VRAM destinations of the four sub-image uploads
    /* 0x8970 */ u8 subImages[0x18C0]; // the four sub-images BattleUploadImageFrame streams to VRAM, 0x630 bytes each
    /* 0xA230 */ BattlePacketPool *pPacketPrims;
    /* 0xA234 */ BattleTileTexture tiles[5];
    /* 0xA2AC */ u16 gaugeCluts[4]; // cluts of the slot gauge bars
} BattleGraphicsWork; // Size: 0xA2B4

extern BattleGraphicsWork *g_BattleGraphicsWork;

// The bytes one drawn package occupies in the display state's package block: the block's
// package counter times this is where the next package is drawn (misc14.c, misc17.c).
#define BATTLE_SPRITE_PACKAGE_SIZE 80

// The per-slot draw block (g_BattleSlotGraphics[slot]): the tile primitives
// BattleInitTilePrims fills, the two greyscale quads and their draw modes.
typedef struct {
    /* 0x000 */ POLY_FT4 packagePrims[4][2]; // the slot's sprite packages, one per corner
    /* 0x140 */ POLY_FT4 tilePrims[4][4];
    /* 0x3C0 */ POLY_G4 prims[2];
    /* 0x408 */ DR_MODE drawModes[2];
    /* 0x420 */ u8 unk420[0x180];
    /* 0x5A0 */ s32 packageCount; // packages BattleDrawSpriteQuad appended to the pool at +0x0
    /* 0x5A4 */ u8 packagePrimStart; // prim index those packages were built at
    /* 0x5A5 */ u8 unk5A5[0x3];
} BattleSlotGraphics; // Size: 0x5A8

// Records of the prim pool's head table (g_BattlePrimPool): the pause menu counts one timer
// down per record, and BattleSetActorFlag34 raises the flag at +0x34 of the record it is given.
#define BATTLE_PRIM_POOL_SLOT_COUNT 16
// How many scripts the event overlay can stack on one actor.
#define BATTLE_EVENT_LEVEL_COUNT 8
// The record is one event actor of the battle_event overlay's script VM, which runs the script of
// the highest level in use.
// BattlePrimPoolSlot.commandState: the event overlay queues the command, BattleSetActorFlag34 marks it done.
#define BATTLE_SLOT_COMMAND_IDLE 0
#define BATTLE_SLOT_COMMAND_DONE 1
#define BATTLE_SLOT_COMMAND_QUEUED 2

typedef struct {
    /* 0x00 */ u16 scriptOffsets[BATTLE_EVENT_LEVEL_COUNT]; // per level: the next opcode, from the event's code
    /* 0x10 */ u8 priorities[BATTLE_EVENT_LEVEL_COUNT]; // per level: the priority it was requested at, 0xFF when free
    /* 0x18 */ u8 scripts[BATTLE_EVENT_LEVEL_COUNT]; // per level: the script of the actor's that runs on it
    /* 0x20 */ u8 level; // the running level
    /* 0x21 */ u8 script; // and its script
    /* 0x22 */ u8 orderMode; // what the run-order opcode was last given
    /* 0x23 */ u8 waitScript; // the script requested of another actor that this one waits for
    /* 0x24 */ u8 speaker; // what BattleEventShowMessage is given for the actor's lines
    /* 0x25 */ u8 unk25;
    /* 0x26 */ s16 timer; // counts down to 0 while timerActive
    /* 0x28 */ u8 timerActive;
    /* 0x29 */ u8 unk29[0x3];
    /* 0x2C */ void* pSpriteData; // the decompressed sprite package of pSprite
    /* 0x30 */ void* pSprite;
    /* 0x34 */ u8 commandState; // BATTLE_SLOT_COMMAND_* of the slot's tracked command
    /* 0x35 */ u8 spriteLoaded;
    /* 0x36 */ u8 unk36[0x2];
} BattlePrimPoolSlot; // Size: 0x38

// One line of battle text: its two quads, one per frame buffer, and the string they show. Slot 0 is
// the acting enemy's name at the top of the screen, slot 7 the action message, and the slots between
// them the lines a script says.
#define BATTLE_TEXT_SLOT_COUNT 8
typedef struct {
    /* 0x00 */ POLY_FT4 polys[2];
    /* 0x50 */ RECT rect; // the VRAM rect the slot's text texture is loaded into
    /* 0x58 */ u_long *pBuf; // the slot's text buffer, rendered into then loaded through rect
    /* 0x5C */ u8 palette; // index & 1: picks g_SystemPalette2 over g_SystemPalette1, as the menu records' palette
    /* 0x5D */ u8 enabled;
    /* 0x5E */ u8 textWidth; // what SystemRenderStringEntry returns for the slot's string
    /* 0x5F */ u8 unk5F;
} BattleTextSlot; // Size: 0x60

extern BattleTextSlot g_BattleTextSlots[BATTLE_TEXT_SLOT_COUNT];

// The sprite column draw buffer g_BattleSpriteColumnWork points at
// (0x5DA4 bytes, allocated by BattleAllocDrawBuffer). 0x0000-0x5D70 is prim data:
// one area per prim list, 0x50 bytes per package of that list, in the order the
// lists were laid out. Each list's package count and prim start are then read from
// a pair at 0x5D70 (statusIconPrims and randomGlyphPrims have their own),
// plus the counter that gates statusIconPrims. A list's count and start are indexed
// independently: the lists are appended in a different order than declared here.
typedef struct {
    /* 0x0000 */ POLY_FT4 spriteA8Prims[24]; // sprite 0xA8
    /* 0x03C0 */ POLY_FT4 cursorColumnPrims[60]; // the frame the wandering cursor's x picks
    /* 0x0D20 */ POLY_FT4 cursorSpriteB9Prims[16]; // sprite 0xB9 at the cursor
    /* 0x0FA0 */ POLY_FT4 cursorSprite82Prims[48]; // sprite 0x82 at the cursor
    /* 0x1720 */ POLY_FT4 columnAddPrims[90];
    /* 0x2530 */ POLY_FT4 columnSubPrims[86];
    /* 0x32A0 */ POLY_FT4 cursorRowPrims[52]; // the frame the cursor's y picks
    /* 0x3AC0 */ POLY_FT4 boosterPrims[22]; // the booster on or off sprite
    /* 0x3E30 */ POLY_FT4 unk3E30[2];
    /* 0x3E80 */ POLY_FT4 attackLevelAddPrims[34];
    /* 0x43D0 */ POLY_FT4 attackLevelSubPrims[18];
    /* 0x46A0 */ POLY_FT4 randomGlyphPrims[40]; // two rows of ten random glyphs, redrawn while the cursor moves
    /* 0x4CE0 */ POLY_FT4 statusIconPrims[10];
    /* 0x4E70 */ POLY_FT4 attackDigitPrims[8];
    /* 0x4FB0 */ POLY_FT4 hyperChanceDigitPrims[6];
    /* 0x50A0 */ POLY_FT4 penaltyDigitPrims[8];
    /* 0x51E0 */ POLY_FT4 agilityDigitPrims[4];
    /* 0x5280 */ POLY_FT4 fuelDigitPrims[8];
    /* 0x53C0 */ POLY_FT4 maxFuelDigitPrims[10];
    /* 0x5550 */ POLY_FT4 textRowPrims[6];
    /* 0x5640 */ POLY_FT4 commandRowPrims[40];
    /* 0x5C80 */ POLY_FT4 statusPrims[6];
    /* 0x5D70 */ u8 packageCount[0x13]; // packages each list holds
    /* 0x5D83 */ u8 primStart[0x13];    // prim index each list was built at
    /* 0x5D96 */ u8 animPackageCount;   // package count of cursorRowPrims
    /* 0x5D97 */ u8 animPrimStart;      // prim index of cursorRowPrims
    /* 0x5D98 */ u8 panelPrimStart;     // prim index of randomGlyphPrims
    /* 0x5D99 */ u8 unk5D99[0x3];
    /* 0x5D9C */ u16 x; // where the wandering cursor is
    /* 0x5D9E */ u16 y;
    /* 0x5DA0 */ u8 listPrimStart;      // prim index statusIconPrims was built at
    /* 0x5DA1 */ u8 listPackageCount;   // packages that list holds
    /* 0x5DA2 */ u16 columnCounter;     // blink counter: statusIconPrims are drawn for 14 of every 21 frames
} BattleSpriteColumnWork; // Size: 0x5DA4

extern BattleSpriteColumnWork *g_BattleSpriteColumnWork;

// The four direction triangles that pulse around a target choice (g_BattlePulseTrianglePrims).
typedef struct {
    /* 0x00 */ POLY_G3 prims[8]; // a pair per direction, one per frame buffer
    /* 0xE0 */ union {
        s32 value; // the ramp: stepped by 4 between 0x40 and 0xFC
        u8 level;  // the shade written into the triangle vertices
    } fade;
    /* 0xE4 */ u8 firstPrim; // index of the first triangle drawn this frame
    /* 0xE5 */ u8 fading;    // 1 while fading down, 0 while fading up
    /* 0xE6 */ u8 enabled[4];
} BattlePulseWork; // Size: 0xEC

extern BattlePulseWork *g_BattlePulseTrianglePrims;

// Prim pool for the sprite package drawn by BattleAddPackagePrimAndString
// (g_BattlePrimPool): prims holds the two POLY_FT4 primIndex selects between.
typedef struct {
    /* 0x000 */ BattlePrimPoolSlot slots[BATTLE_PRIM_POOL_SLOT_COUNT];
    /* 0x380 */ u16 args[8]; // the operands of the event opcode being run
    /* 0x390 */ u8* pCode; // the event's script bytes
    /* 0x394 */ u16 workWords[0x200]; // the battle VM's word array, indexed by the script's operand; word 0 and words 0x10 to 0x12 also tell the overlay the battle's outcome (0xFF) and which party slots are down
    /* 0x794 */ u8 runOrder[BATTLE_PRIM_POOL_SLOT_COUNT]; // the event actors in the order their scripts run
    /* 0x7A4 */ POLY_FT4 prims[2];
    /* 0x7F4 */ u8 primIndex;
    /* 0x7F5 */ u8 unk7F5;
    /* 0x7F6 */ u16 textWindow[5]; // the event message window: x, y, columns, rows and flags
    /* 0x800 */ u8 scriptsDisabled; // the event overlay runs no script while set; cleared before the disc change overlay runs
    /* 0x801 */ u8 exitCountdown; // once set, counts script passes down; reaching 1 ends the run
    /* 0x802 */ u8 textOpen; // the message window is up
    /* 0x803 */ u8 unk803;
    /* 0x804 */ u8 actorBusy[BATTLE_PRIM_POOL_SLOT_COUNT]; // per actor slot: set while an event moves it, cleared when its animation ends
    /* 0x814 */ u8* pMusicFile;
    /* 0x818 */ SoundFile* pSoundFile; // the event's sound effect bank
    /* 0x81C */ s16 musicId;
    /* 0x81E */ u8 musicVolume;
    /* 0x81F */ u8 musicLoaded;
    /* 0x820 */ u8 soundLoaded;
    /* 0x821 */ u8 unk821[0x7];
} BattlePrimPool; // Size: 0x828

extern BattlePrimPool *g_BattlePrimPool;

// VRAM x of the text texture page the battle text slots are loaded into and drawn from.
#define BATTLE_TEXT_TEX_PAGE_X 0x3C0
// Height of one text-slot row in VRAM, which is also the row pitch (slot / 2) * this.
#define BATTLE_TEXT_ROW_HEIGHT 13
// Bytes of a text buffer BattleAllocTextBuffer hands out, cleared ahead of the render.
#define BATTLE_TEXT_BUFFER_BYTES 0x30C
// The ids BattlePollMenuEvent posts to g_BattleMenuEvent for a cursor move and for each of the
// face buttons, then for the frame in which no key produced one.
#define BATTLE_MENU_EVENT_CURSOR_RIGHT 0
#define BATTLE_MENU_EVENT_CURSOR_DOWN 1
#define BATTLE_MENU_EVENT_CURSOR_LEFT 2
#define BATTLE_MENU_EVENT_CURSOR_UP 3
#define BATTLE_MENU_EVENT_CIRCLE 4
#define BATTLE_MENU_EVENT_CROSS 5
#define BATTLE_MENU_EVENT_SQUARE 6
#define BATTLE_MENU_EVENT_TRIANGLE 7
#define BATTLE_MENU_EVENT_IDLE 8

// Further g_BattleMenuEvent ids: the debug keys, SELECT and START, no key and leaving the menu.
#define BATTLE_MENU_EVENT_DEBUG_PAGE 0xB
#define BATTLE_MENU_EVENT_DEBUG_SLOT 0xC
#define BATTLE_MENU_EVENT_SELECT 0xD
#define BATTLE_MENU_EVENT_START 0xE
#define BATTLE_MENU_EVENT_NONE 0xFE
#define BATTLE_MENU_EVENT_EXIT 0xFF

// Sizes of the text slot, item description and command cell buffers.
#define BATTLE_TEXT_SLOT_BUFFER_SIZE 0x39
#define BATTLE_STATUS_DIGIT_WIDTH 8
#define BATTLE_COMMAND_CELL_COUNT 48

#endif
