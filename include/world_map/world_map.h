#ifndef _XENO_WORLD_MAP_H
#define _XENO_WORLD_MAP_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/libspu_regs.h"
#include "system/model.h"
#include "system/sprite.h"
#include "system/sound.h"
#include "main/game.h"
#include "psyq/libetc.h"
#include "system/animation.h"
#include "system/archive.h"
#include "system/controller.h"
#include "system/graphics.h"
#include "system/menu.h"

// A slot's enter or update handler: it gets the slot's index and returns the next slotState.
typedef s32 (*WorldMapSlotHandler)(s32 index);

// Constants shared by the world_map units.

// A turn is 4096 units; sums of angles are wrapped back into it.
#define WORLD_MAP_ANGLE_FULL_TURN 0x1000
#define WORLD_MAP_ANGLE_HALF_TURN 0x800
#define WORLD_MAP_ANGLE_QUARTER_TURN 0x400

// The values WorldMapUpdateSlots reads in WorldMapSlot.slotState, and a slot handler
// returns: 0 runs the enter handler, 1 the update handler, 2 counts slotStateTimer down
// and falls back to 1, 3 does nothing further.
#define WORLD_MAP_SLOT_STATE_ENTER 0
#define WORLD_MAP_SLOT_STATE_UPDATE 1
#define WORLD_MAP_SLOT_STATE_WAIT 2
#define WORLD_MAP_SLOT_STATE_IDLE 3

// The frame buffer's visible size, and the VRAM position the screen image copied at a
// mode's initialisation goes to.
#define WORLD_MAP_SCREEN_WIDTH 320
#define WORLD_MAP_SCREEN_HEIGHT 216
#define WORLD_MAP_SCREEN_VRAM_X 0x2C0
#define WORLD_MAP_SCREEN_VRAM_Y 0x100
// The screen centre row the slot handlers start their modes with.
#define WORLD_MAP_SCREEN_CENTER_Y 0x78

// The fade the mode initialisers play before the map is drawn: this many frames of
// WorldMapDrawFadeFrames, lifting the shade by the step each frame.
#define WORLD_MAP_INIT_FADE_FRAMES 64
#define WORLD_MAP_INIT_FADE_COLOR_STEP 4

// libgpu's semi-transparency (abr) rates, as passed to GetTPage and kept in
// g_WorldMapTpageAbr: the front drawn whole, halved, or subtracted.
#define WORLD_MAP_TPAGE_ABR_FULL 1
#define WORLD_MAP_TPAGE_ABR_HALF_FRONT 2
#define WORLD_MAP_TPAGE_ABR_SUBTRACTIVE 3

// The mode initialisers spin while ArchiveDataSync reports at least this many reads queued.
#define WORLD_MAP_ARCHIVE_PENDING_BUSY 3

// Frames SoundSetAudioManagerVolumeWithFade takes to reach silence.
#define WORLD_MAP_SOUND_FADE_OUT_FRAMES 240

// The row width of the loaded tile grid.
#define WORLD_MAP_GRID_WIDTH 9
// The grid angle advances by this step every rendered frame.
#define WORLD_MAP_GRID_ANGLE_STEP 64

// The sectors one tile cell is read from.
#define WORLD_MAP_TILE_SECTOR_SIZE 0x710

// GPU primitive codes and the packet length of a POLY_FT4 in words past its tag.
#define WORLD_MAP_PRIM_CODE_POLY_FT4 0x2C
#define WORLD_MAP_PRIM_CODE_SEMI_TRANS 0x2
#define WORLD_MAP_PRIM_CODE_RAW_TEXTURE 0x1 // the texture is not modulated by the primitive colour
#define WORLD_MAP_PRIM_TAG_LEN 9
// The texture page and CLUT of the sprite primitive templates.
#define WORLD_MAP_PRIM_TPAGE_X 0x340
#define WORLD_MAP_PRIM_TPAGE_Y 0x100
#define WORLD_MAP_PRIM_CLUT_X 0x100
#define WORLD_MAP_PRIM_CLUT_Y 0x1FF

// A primitive colour channel that draws the texture unshaded.
#define WORLD_MAP_SHADE_NEUTRAL 0x80

// The channel bounds the model tint ramp is clamped to.
#define WORLD_MAP_TINT_RED_MIN 0x40
#define WORLD_MAP_TINT_GREEN_MIN 0x80
#define WORLD_MAP_TINT_CHANNEL_MAX 0xFF

// The words of one sprite set's parameter record.
#define WORLD_MAP_SPRITE_SET_PARAM_COUNT 14

// a fading slot's two group scale factors grow by this much every frame, up to
// WORLD_MAP_SLOT_SCALE_MAX (WorldMapUpdateGroup9And10Actor and its sibling WorldMapUpdateFadeGroups)
#define WORLD_MAP_SLOT_SCALE_STEP 0x180
#define WORLD_MAP_SLOT_SCALE_MAX 0x7FFF

// The largest scale the scaled group models grow to.
#define WORLD_MAP_SCALE_MAX 0x7F00
#define WORLD_MAP_GROUP_LAYER_COUNT 2

// -1 in either step global: no sprite set / triangle is being resolved.
#define WORLD_MAP_STEP_NONE (-1)

// g_WorldMapMode: on foot, riding the gears; 4 and up are vehicles.
#define WORLD_MAP_MODE_ON_FOOT 1
#define WORLD_MAP_MODE_GEARS 2
#define WORLD_MAP_MODE_FIRST_VEHICLE 4
#define WORLD_MAP_MODE_COUNT 8

// g_WorldMapAreaMode once the map loop ends: leave for a field map or for a battle.
#define WORLD_MAP_AREA_MODE_EXIT_TO_FIELD 0
#define WORLD_MAP_AREA_MODE_BATTLE 1

// WorldMapRect.mode: an area entered by walking into it, without a button press.
#define WORLD_MAP_AREA_RECT_MODE_AUTO_ENTER 1

// g_WorldMapSlots: its capacity, and the fixed slots of the roaming mode: the party on
// foot from the first, their gears from the fourth, then the vehicle.
#define WORLD_MAP_SLOT_COUNT 64
#define WORLD_MAP_ENCOUNTER_TIMER_COUNT 16
#define WORLD_MAP_SLOT_PARTY_FIRST 1
#define WORLD_MAP_SLOT_GEAR_FIRST 4
#define WORLD_MAP_SLOT_VEHICLE 7

// The commands WorldMapUpdateScreenFade takes from its slot, sent to slot 0.
#define WORLD_MAP_FADE_COMMAND_IN 0xC
#define WORLD_MAP_FADE_COMMAND_OUT 0xD

// Where the system's palette is uploaded.
#define WORLD_MAP_SYSTEM_PALETTE_X 0x130
#define WORLD_MAP_SYSTEM_PALETTE_Y 0x1E0

// Frames a reloaded or starting audio manager takes to fade in.
#define WORLD_MAP_SOUND_FADE_IN_FRAMES 240

// What the slot update loop does once with a slot whose sprite is to be destroyed.
#define WORLD_MAP_SLOT_STATE_DESTROY 4

// g_WorldMapAreaRect outside every area.
#define WORLD_MAP_AREA_RECT_NONE ((WorldMapRect *)-1)

// Just past half a turn: the bound an angle difference is tested below to tell the
// half where an actor turns forward from the half where it turns back.
#define WORLD_MAP_ANGLE_HALF_TURN_BOUND 0x801

// The bits WorldMapMoveActorTowardTarget returns for each axis that has arrived.
#define WORLD_MAP_ARRIVED_X 1
#define WORLD_MAP_ARRIVED_Z 2
#define WORLD_MAP_ARRIVED (WORLD_MAP_ARRIVED_X | WORLD_MAP_ARRIVED_Z)

// The scale of the party's sprites, the speed their gears move at, and how many trail
// entries behind the leader each follower walks, on foot and in gears.
#define WORLD_MAP_ACTOR_SPRITE_SCALE 0x2000
#define WORLD_MAP_PARTY_GEAR_MOVE_SPEED 12
#define WORLD_MAP_CHARACTER1_TRAIL_DELAY 15
#define WORLD_MAP_CHARACTER2_TRAIL_DELAY 30
#define WORLD_MAP_GEAR1_TRAIL_DELAY 15
#define WORLD_MAP_GEAR2_TRAIL_DELAY 31

// The sprite group a party gear's dust comes from is this plus the gear's slot.
#define WORLD_MAP_GEAR_SPRITE_GROUP_BASE 40

// g_WorldMapZoneProximity: near a zone entry or inside it (0 is neither).
#define WORLD_MAP_ZONE_PROXIMITY_NEAR 1
#define WORLD_MAP_ZONE_PROXIMITY_INSIDE 2
#define WORLD_MAP_ZONE_PROXIMITY_LEVEL_COUNT 3

// Shadow shapes WorldMapAddShadow takes, and the most one frame draws.
#define WORLD_MAP_SHADOW_PLAIN 0
#define WORLD_MAP_SHADOW_ENLARGED 1
#define WORLD_MAP_SHADOW_ELONGATED 2
#define WORLD_MAP_SHADOW_COUNT 16

// What the roaming mode's input handlers return when a button or the ground asks for more
// than movement; 0 is nothing.
#define WORLD_MAP_INPUT_ENTER_AREA 1
#define WORLD_MAP_INPUT_ENTER_ZONE 3
#define WORLD_MAP_INPUT_CROSS 4

// The angles between the pad's diagonals and its axes.
#define WORLD_MAP_ANGLE_EIGHTH_TURN 0x200
#define WORLD_MAP_ANGLE_THREE_EIGHTHS_TURN 0x600

// The radius and height WorldMapFindZoneAtPosition takes for each way of travelling.
#define WORLD_MAP_ON_FOOT_ZONE_RADIUS 0x10
#define WORLD_MAP_ON_FOOT_ZONE_HEIGHT 0x20
#define WORLD_MAP_GEAR_ZONE_RADIUS 0x18
#define WORLD_MAP_GEAR_ZONE_HEIGHT 0x30
#define WORLD_MAP_VEHICLE_ZONE_RADIUS 0x40
#define WORLD_MAP_VEHICLE_ZONE_HEIGHT 0x20

// The side of the square of tiles drawn around the camera.
#define WORLD_MAP_GRID_WINDOW 5

// Rows of the terrain's CLUT image, one per clut.
#define WORLD_MAP_CLUT_COUNT 64

// WorldMapRect.mode: an area that only sets g_WorldMapMode4AreaId.
#define WORLD_MAP_AREA_RECT_MODE_MODE4 4

// WorldMapGetTriangleClipCode sets a bit for each triangle edge the point is past; two bits
// are a point past the corner between those edges.
#define WORLD_MAP_CLIP_INSIDE 0
#define WORLD_MAP_CLIP_PAST_EDGE01 0x1
#define WORLD_MAP_CLIP_PAST_EDGE12 0x2
#define WORLD_MAP_CLIP_PAST_EDGE02 0x4

// The side of one of a terrain tile's sub-cells, in map units.
#define WORLD_MAP_CELL_UNITS 128

// The overlay's texture page in VRAM and the CLUT row its palettes sit in.
#define WORLD_MAP_TEXTURE_VRAM_X 0x380
#define WORLD_MAP_TEXTURE_VRAM_Y 0x100
#define WORLD_MAP_CLUT_VRAM_Y 0x1FE

// The sprites the two sprite primitive buffers hold.
#define WORLD_MAP_SPRITE_COUNT 512

// The waypoints of the waypoint-following model, and the headings in the ring its
// followers read.
#define WORLD_MAP_WAYPOINT_COUNT 8
#define WORLD_MAP_WAYPOINT_HEADING_COUNT 32

// The party sprites' animations on the world map; the last is what a gear that nobody
// rides holds.
#define WORLD_MAP_ANIM_STAND 0
#define WORLD_MAP_ANIM_WALK 1
#define WORLD_MAP_GEAR_ANIM_UNRIDDEN 3

// The screen centre's lower position.
#define WORLD_MAP_SCREEN_CENTER_Y_LOWERED 0x8C

#define WORLD_MAP_TILE_GROUP_COUNT 16
#define WORLD_MAP_SPRITES_PER_GROUP 8

// The view WorldMapBuildPathFrame fills and WorldMapBuildViewMatrix turns into the view
// matrix: the eye, the point looked at, and the up vector.
typedef struct {
    /* 0x00 */ SVECTOR eye;
    /* 0x08 */ SVECTOR at;
    /* 0x10 */ VECTOR up;
} WorldMapPathFrame; // Size: 0x20

// g_GameState.partyActorAngles (declared as bytes) as the three facing angles it holds.
typedef struct {
    u16 angle[3];
} WorldMapPartyAngles; // Size: 0x6

// The words from 0x50 of a slot, as each enter/update handler pair uses them.
typedef union {
    // State sequences: the next entry of a state-id/frame-count table.
    struct {
        /* 0x50 */ s32 index;
        /* 0x54 */ u16 *pStateIds;
        /* 0x58 */ u16 *pStateFrames;
    } sequence;
    // The party vehicle and its flight controls.
    struct {
        /* 0x50 */ s32 targetX;
        /* 0x54 */ s32 targetZ;
        /* 0x58 */ s32 heading;
        /* 0x5C */ s32 turnRate;
        /* 0x60 */ s32 speed;
        /* 0x64 */ s32 turnState;
        /* 0x68 */ s32 targetY;
        /* 0x6C */ s32 pitchState;
        /* 0x70 */ s32 pitch;
        /* 0x74 */ u32 boardCount;
    } vehicle;
    // The camera that follows the player.
    struct {
        /* 0x50 */ s32 targetYaw;
        /* 0x54 */ s32 orbitStep;
        /* 0x58 */ s32 yaw;
        /* 0x5C */ s32 orbitEndYaw;
        /* 0x60 */ s32 isScrolling;
    } follow;
    // The camera path between height levels.
    struct {
        /* 0x50 */ s32 level;
        /* 0x54 */ s32 targetHeight;
        /* 0x58 */ s32 targetPitch;
        u8 pad5C[0x4];
        /* 0x60 */ s32 pitch;
        /* 0x64 */ s16 *pAngles;
        /* 0x68 */ s16 *pHeights;
    } cameraPath;
    // Cameras easing their height, pitch and yaw toward targets.
    struct {
        /* 0x50 */ s32 height;
        /* 0x54 */ s32 targetPitch;
        /* 0x58 */ s32 pitch;
        /* 0x5C */ s32 targetYaw;
        /* 0x60 */ s32 yaw;
    } cameraEase;
    // Script-driven cameras; read by the WorldMapApproach* helpers.
    struct {
        /* 0x50 */ s32 targetRotX;
        /* 0x54 */ s32 targetRotY;
        /* 0x58 */ s32 targetRotZ;
        /* 0x5C */ s32 cameraHeight;
    } scriptCamera;
    // The scripted scroll camera. The two unused words are only written.
    struct {
        /* 0x50 */ s32 unused50;
        u8 pad54[0x4];
        /* 0x58 */ s32 unused58;
        /* 0x5C */ s32 rate;
        /* 0x60 */ s32 settleRate;
    } scrollCamera;
    // The screen-centre ramp.
    struct {
        /* 0x50 */ s32 centerY;
    } screen;
    // The screen fade.
    struct {
        /* 0x50 */ s32 level;
    } fade;
    // The scanline noise.
    struct {
        /* 0x50 */ s32 amplitude;
    } scanline;
    // Two angles whose rates ramp up and back down.
    struct {
        /* 0x50 */ s32 angleA;
        /* 0x54 */ s32 angleB;
        /* 0x58 */ s32 rateA;
        /* 0x5C */ s32 rateB;
    } ramp;
    // One to three spinning parts: an angle and its step for each.
    struct {
        /* 0x50 */ s32 angle0;
        /* 0x54 */ s32 step0;
        /* 0x58 */ s32 angle1;
        /* 0x5C */ s32 step1;
        /* 0x60 */ s32 angle2;
        /* 0x64 */ s32 step2;
    } spin;
    // The waypoint-following model and the ring of headings its followers read.
    struct {
        /* 0x50 */ s32 index;
        /* 0x54 */ s32 headingWriteIndex;
        /* 0x58 */ s32 headingReadIndex;
    } waypoint;
    // A flight along a point path, 12 fraction bits per point.
    struct {
        /* 0x50 */ s32 position;
        /* 0x54 */ s32 point;
        /* 0x58 */ s32 speed;
    } pathFlight;
    // The cutscene timeline clears these and never reads them.
    struct {
        /* 0x50 */ s32 unused50;
        /* 0x54 */ s32 unused54;
        /* 0x58 */ s32 unused58;
    } cutscene;
    // The shaking camera.
    struct {
        /* 0x50 */ s32 amplitude;
        u8 pad54[0x4];
        /* 0x58 */ s32 baseX;
        /* 0x5C */ s32 baseZ;
    } shake;
    // Sprite groups scaling up.
    struct {
        /* 0x50 */ s32 scale;
        /* 0x54 */ s32 secondScale;
    } groupScale;
    // The group 0 model on its point path.
    struct {
        /* 0x50 */ s32 position;
        /* 0x54 */ s32 roll;
        /* 0x58 */ s32 speed;
    } pathActor;
    // The camera walking a path.
    struct {
        /* 0x50 */ s32 position;
        u8 pad54[0x4];
        /* 0x58 */ s32 speed;
        /* 0x5C */ s32 end;
        /* 0x60 */ s32 decel;
    } pathCamera;
    // Where the group 1 model stops.
    struct {
        /* 0x50 */ s32 x;
        /* 0x54 */ s32 z;
    } stopPoint;
    // A group spreading out while its shade fades.
    struct {
        /* 0x50 */ s32 scale;
        /* 0x54 */ s32 spread;
        /* 0x58 */ s32 shade;
    } burst;
    // A colour fading in.
    struct {
        /* 0x50 */ s32 red;
        /* 0x54 */ s32 green;
        /* 0x58 */ s32 blue;
    } color;
    // Scene script slots.
    struct {
        /* 0x50 */ s16 *pc; // the current command, read in halfwords
        u8 pad54[0x8];
        /* 0x5C */ s32 facing;
    } script;
    // Sprite-set and scaled models.
    struct {
        /* 0x50 */ s32 red;
        /* 0x54 */ s32 green;
        /* 0x58 */ s32 blue;
        /* 0x5C */ s32 redStep;
        /* 0x60 */ s32 greenStep;
        u8 pad64[0x4];
        /* 0x68 */ s32 rotY;
        /* 0x6C */ s32 scaleAngle;
        /* 0x70 */ s32 scale;
        /* 0x74 */ s32 scaleStep;
    } model;
    // Party members on foot or in their gears: where to walk and how far behind the leader.
    struct {
        /* 0x50 */ s32 targetX;
        /* 0x54 */ s32 targetZ;
        /* 0x58 */ s32 trailDelay;
        /* 0x5C */ s32 drawAngle;
    } party;
    // The area name strings: the area whose name the string holds.
    struct {
        /* 0x50 */ s32 areaId;
    } areaName;
    // A model shrinking away.
    struct {
        u8 pad50[0xC];
        /* 0x5C */ s32 scale;
    } slotScale;
} WorldMapSlotWork; // Size: 0x28

// The world map keeps WORLD_MAP_LOAD_QUEUE_SIZE lists of up to WORLD_MAP_LOAD_RECORD_COUNT
// requests, each list ended by an entry whose first word is 0.
#define WORLD_MAP_LOAD_QUEUE_SIZE 16
#define WORLD_MAP_LOAD_RECORD_COUNT 88
#define WORLD_MAP_LOAD_QUEUE_MASK (WORLD_MAP_LOAD_QUEUE_SIZE - 1)

typedef struct {
    /* 0x0 */ s32 sector;
    /* 0x4 */ u32 size;
    /* 0x8 */ u8 *dest;
} WorldMapCdRequest; // Size: 0xC

typedef struct {
    /* 0x0 */ char *pName;
    /* 0x4 */ s32 offset;
    /* 0x8 */ s32 size;
    /* 0xC */ char *pBuffer;
} WorldMapLoadEntry; // Size: 0x10

// A tile cell is four zones of 9x9 sub-cells, each sub-cell a 4-byte record; the zone
// grid is WORLD_MAP_TILE_ZONE_WIDTH wide, which is the row stride WorldMapGetTileEntry
// multiplies the sub-cell row by.
#define WORLD_MAP_TILE_ZONE_COUNT 4
// The quadrant index WorldMapGetTileEntry builds for WorldMapTileCell.zones: the low bit
// selects the far half of the tile in x, bit 1 the far half in z.
#define WORLD_MAP_TILE_ZONE_X_HALF 0x1
#define WORLD_MAP_TILE_ZONE_Z_HALF 0x2
#define WORLD_MAP_TILE_ZONE_WIDTH 9
#define WORLD_MAP_TILE_ZONE_CELLS (WORLD_MAP_TILE_ZONE_WIDTH * WORLD_MAP_TILE_ZONE_WIDTH)
#define WORLD_MAP_TILE_CELL_RECORD_SIZE 4
#define WORLD_MAP_TILE_ZONE_SIZE (WORLD_MAP_TILE_ZONE_CELLS * WORLD_MAP_TILE_CELL_RECORD_SIZE)
// A tile is WORLD_MAP_TILE_SUBCELLS x WORLD_MAP_TILE_SUBCELLS sub-cells, which is the
// row length of WorldMapTileCell.values and the reason WorldMapGetTileValue packs the
// two sub-cell indices into one index as 4-bit fields.
#define WORLD_MAP_TILE_SUBCELLS 16

// World map tile cell: the zone grids, where WorldMapGetTileEntry points into, followed by
// the sub-cell values WorldMapGetTileValue reads.
typedef struct {
    /* 0x000 */ u8 zones[WORLD_MAP_TILE_ZONE_COUNT * WORLD_MAP_TILE_ZONE_CELLS * WORLD_MAP_TILE_CELL_RECORD_SIZE];
    /* 0x510 */ s16 values[WORLD_MAP_TILE_SUBCELLS * WORLD_MAP_TILE_SUBCELLS];
} WorldMapTileCell; // Size: 0x710

// One of the 64 slots at g_WorldMapSlots. WorldMapUpdateSlots runs the enter handler while
// slotState is 0 and the update handler while it is 1.
typedef struct {
    /* 0x00 */ s16 slotState;
    /* 0x02 */ s16 slotStateTimer;
    /* 0x04 */ s16 command;
    /* 0x06 */ s16 targetSlot;
    /* 0x08 */ u8 pad8[0x10];
    /* 0x18 */ WorldMapSlotHandler pEnterHandler;
    /* 0x1C */ WorldMapSlotHandler pUpdateHandler;
    /* 0x20 */ s16 state; // the handlers' own state machine
    /* 0x22 */ s16 stateTimer;
    /* 0x24 */ s16 hidden; // nonzero: the slot update and draw loops skip the slot's sprite
    /* 0x26 */ u8 pad26[0x2];
    /* 0x28 */ VECTOR pos; // 12 fraction bits
    /* 0x38 */ VECTOR dir; // the step's direction; the scripted cameras' rotation
    /* 0x48 */ s16 angle;
    /* 0x4A */ s16 moveSpeed;
    /* 0x4C */ SpriteData *pSprite;
    /* 0x50 */ WorldMapSlotWork work;
    /* 0x78 */ s32 targetAngle;
    /* 0x7C */ union {
        s32 shakeAmount; // cameras
        s32 routePoint;  // the vehicle's next point on its scripted route
    } last;
} WorldMapSlot; // Size: 0x80

// Where the party leader was: g_WorldMapTrailCursor is the newest of the
// WORLD_MAP_TRAIL_COUNT entries, and the other members follow behind it.
typedef struct {
    /* 0x00 */ VECTOR pos;
    /* 0x10 */ u16 angle;
    /* 0x12 */ u16 pad12;
} WorldMapTrail; // Size: 0x14

// The scratchpad while a sprite group is placed: WorldMapInitSpriteGroupSprites takes the
// position and the rotation.
typedef struct {
    /* 0x00 */ u8 pad0[0xA0];
    /* 0xA0 */ SVECTOR pos;
    /* 0xA8 */ SVECTOR rot;
} WorldMapScreenPos; // Size: 0xB0

// One triangle of a group's mesh: three indices into WorldMapMesh::pVerts.
// A step leaves the triangle it is in through one of its three edges, so each triangle has a
// neighbour index per edge: -1 where it has no neighbour on that side.
typedef struct {
    /* 0x0 */ s16 vert[3];
    /* 0x6 */ s16 next[3];
    /* 0xC */ u16 kind;
} WorldMapTriangle; // Size: 0xE

typedef struct {
    /* 0x0 */ s32 triCount;
    /* 0x4 */ SVECTOR *pVerts;
    /* 0x8 */ WorldMapTriangle tris[1];
} WorldMapMesh;

// One of the models at g_WorldMapGroups.
typedef struct WorldMapGroup {
    /* 0x00 */ s16 hidden; // nonzero: WorldMapDrawSpriteSets skips it
    /* 0x02 */ s16 partIndex; // index into the model's parts
    /* 0x04 */ u16 flags; // indexes g_WorldMapModelRenderModes
    /* 0x06 */ u8 pad6[0x2];
    /* 0x08 */ VECTOR pos;
    /* 0x18 */ SVECTOR rot;
    /* 0x20 */ MATRIX mat;
    /* 0x40 */ ModelPart *pModel;
    /* 0x44 */ WorldMapMesh *pMesh;
    /* 0x48 */ void *pPackets[2]; // one per frame; the second starts as a copy of the first
    /* 0x50 */ struct WorldMapGroup *pParent;
} WorldMapGroup; // Size: 0x54

// One of the two frames that swap: the draw and display environments, the ordering table and
// the buffer the terrain primitives are built in.
typedef struct {
    /* 0x00 */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long *pOt;
    /* 0x74 */ POLY_FT3 *pTilePrims;
} WorldMapGfxEnv; // Size: 0x78

// One area of a list at g_WorldMapRects, in the order the map file holds it. Positions are
// compared in whole units; a mapNum of -1 ends the list.
typedef struct {
    /* 0x0 */ s16 left;
    /* 0x2 */ s16 top;
    /* 0x4 */ s16 width;
    /* 0x6 */ s16 height;
    /* 0x8 */ s16 mapNum;
    /* 0xA */ s16 mapFlags;
    /* 0xC */ u16 value;
    /* 0xE */ s16 mode;
} WorldMapRect; // Size: 0x10

// Header of the decompressed map data block: one offset per sub-block, relative to the start
// of the block.
typedef struct {
    /* 0x00 */ s32 pad0;
    /* 0x04 */ s32 pointTableOffset;
    /* 0x08 */ s32 modelOffset;
    /* 0x0C */ s32 modelRelocOffset;
    /* 0x10 */ s32 spriteSetOffset;
    /* 0x14 */ s32 primBlocksOffset;
    /* 0x18 */ s32 spriteGroupOffset;
    /* 0x1C */ s32 stringTableOffset;
    /* 0x20 */ s32 tileAnimOffset;
    /* 0x24 */ s32 frameAnimOffset;
    /* 0x28 */ s32 pad28;
    /* 0x2C */ s32 tileGroupOffsets[WORLD_MAP_TILE_GROUP_COUNT];
} WorldMapMapDataHeader; // Size: 0x6C

// Header of an animation set: a count followed by one offset per entry,
// relative to the header itself.
typedef struct {
    /* 0x0 */ s32 count;
    /* 0x4 */ s32 offsets[1];
} WorldMapAnimSet; // Size: 0x8

// One sprite set definition inside the block g_WorldMapSpriteSetTable points at.
typedef struct {
    /* 0x0 */ u16 partIndex; // index into ModelFileHeader::modelParts
    /* 0x2 */ u16 flags;
    /* 0x4 */ s16 x;
    /* 0x6 */ s16 y;
    /* 0x8 */ s16 z;
    /* 0xA */ u16 rot[3];
} WorldMapSpriteSetDef; // Size: 0x10

typedef struct {
    /* 0x0 */ u16 count;
    /* 0x2 */ WorldMapSpriteSetDef defs[0];
} WorldMapSpriteSetTable; // Size: 0x2

typedef struct {
    /* 0x00 */ u32 lifeTimerInit; // what lifeTimer is armed with when the slot is claimed
    /* 0x04 */ u32 lifeTimer;
    /* 0x08 */ s16 maxCount;
    /* 0x0A */ s16 count;
    /* 0x0C */ s16 trailCount;
    /* 0x0E */ s16 trailActive;
    /* 0x10 */ u16 interval;
    /* 0x12 */ s16 timer;
    /* 0x14 */ s16 x;
    /* 0x16 */ s16 y;
    /* 0x18 */ s16 z;
    /* 0x1A */ undefined16 pad1A;
    /* 0x1C */ u16 rotX;
    /* 0x1E */ u16 rotY;
    /* 0x20 */ u16 rotZ;
    /* 0x22 */ undefined16 pad22;
    /* 0x24 */ SVECTOR trailStart; // local point a trail is emitted from; rotated by rot, added to x/y/z
    /* 0x2C */ SVECTOR trailEnd; // local point a trail heads for; (trailEnd - trailStart) is its direction
    /* 0x34 */ s32 speed;
    /* 0x38 */ s16 accelX;
    /* 0x3A */ s16 accelY;
    /* 0x3C */ s16 accelZ;
    /* 0x3E */ undefined16 pad3E;
    /* 0x40 */ u16 trailStartSpread; // random spread of trailStart; WORLD_MAP_SPRITE_FLAG_TRAIL_START_SPREAD_UNRANDOMIZED uses it unrandomized
    /* 0x42 */ u16 trailEndSpread; // random spread of trailEnd; WORLD_MAP_SPRITE_FLAG_TRAIL_END_SPREAD_UNRANDOMIZED uses it unrandomized
    /* 0x44 */ u32 scale;
    /* 0x48 */ u32 scaleStep;
    /* 0x4C */ u8 color[0x3];
    /* 0x4F */ u8 flags;
    /* 0x50 */ u32 colorStep;
} WorldMapSprite; // Size: 0x54

// g_WorldMapSpriteGroups holds WORLD_MAP_SPRITES_PER_GROUP sprites per group
// (0x2A0 = 8 * 0x54).
typedef struct {
    /* 0x000 */ WorldMapSprite sprites[WORLD_MAP_SPRITES_PER_GROUP];
} WorldMapSpriteGroup; // Size: 0x2A0

typedef struct {
    /* 0x0 */ s32 offset;
    /* 0x4 */ s32 count;
} WorldMapPrimBlock; // Size: 0x8

// The 9 x 9 tile ids of the loaded grid, copied whole.
typedef struct {
    /* 0x0 */ s16 ids[81];
} WorldMapTileIdGrid; // Size: 0xA2

// The unit the primitive buffers are copied in.
typedef struct {
    /* 0x0 */ s32 w[4];
} WorldMapBlock16; // Size: 0x10

typedef struct {
    /* 0x00 */ s16 id;
    /* 0x02 */ undefined16 pad02;
    /* 0x04 */ s32 x;
    /* 0x08 */ s32 y;
    /* 0x0C */ s32 z;
    /* 0x10 */ s32 height;
    /* 0x14 */ s16 radius;
    /* 0x16 */ undefined16 pad16;
} WorldMapZoneEntry; // Size: 0x18

// The two GTE scale vectors the fade groups are scaled by, in the scratchpad. The
// address is a literal on purpose: naming a symbol here makes gcc materialise %hi/%lo
// through a saved register where the original stores through a bare lui $at.
typedef struct {
    /* 0x00 */ VECTOR first;
    /* 0x10 */ VECTOR second;
} WorldMapScaleVectors; // Size: 0x20

#define WORLD_MAP_SCALE_VECTORS ((WorldMapScaleVectors *)0x1F800000)

// The scratchpad while a slot places its sprite group: the position handed to the group calls.
typedef struct {
    /* 0x00 */ u8 unk0[0xA0];
    /* 0xA0 */ SVECTOR pos;
} WorldMapSpriteScratch; // Size: 0xA8

extern WorldMapSlot *g_WorldMapSlots;
extern WorldMapGroup *g_WorldMapGroups;
extern WorldMapTrail g_WorldMapTrail[];

extern WorldMapGfxEnv g_WorldMapGfxEnvs[2];
// The frame being built.
extern WorldMapGfxEnv *g_WorldMapRenderContext;

// Primitive buffers, one per frame; the second starts as a copy of the first.
extern POLY_FT4 *g_WorldMapSpritePrims[2];
extern POLY_FT4 *g_WorldMapCloudPrims[2];
extern POLY_FT4 *g_WorldMapPrimTemplateBuffer[2];
extern POLY_FT4 *g_WorldMapShadowPrims[2];

// Positions are x/y/z with 12 fraction bits.
extern VECTOR g_WorldMapScroll;
// Pitch (vx), yaw (vy) and roll (vz) of the camera.
extern SVECTOR g_WorldMapCameraRot;
extern WorldMapPathFrame g_WorldMapPathFrame;
extern VECTOR g_WorldMapCameraTarget;
extern VECTOR g_WorldMapPlayerPosition;
// The grid tile column (vx) and row (vz) the loaded grid starts at.
extern SVECTOR g_WorldMapGridOrigin;
extern VECTOR g_WorldMapScrollTarget;

// The area the player stands in, or (WorldMapRect *)-1.
extern WorldMapRect *g_WorldMapAreaRect;
extern WorldMapRect **g_WorldMapRects;
extern WorldMapRect g_WorldMapMode4AreaRect[];
// Control points of paths; a pad of -1 marks the end of a path.
extern SVECTOR g_WorldMapCameraPathPoints[];
extern SVECTOR g_WorldMapGroup0PathPoints[];
// The fog colour: SetFarColor takes it, and WorldMapBuildFadedCluts multiplies the texture
// colours by the same three factors.
extern u8 g_WorldMapColorFactors[3];
extern void *g_WorldMapDecompressedMapData;
extern WorldMapAnimSet *g_WorldMapFrameAnimSet;
extern WorldMapAnimSet *g_WorldMapTileAnimSet;
extern ModelFileHeader *g_WorldMapModelData;
extern s32 *g_WorldMapModelRelocs;
extern WorldMapPrimBlock *g_WorldMapPrimBlocks;
extern WorldMapSpriteGroup *g_WorldMapSpriteGroups;
extern WorldMapSpriteSetTable *g_WorldMapSpriteSetTable;
extern u8 *g_WorldMapStringTable;
extern u8 *g_WorldMapTileGroupData[WORLD_MAP_TILE_GROUP_COUNT];
extern WorldMapTileIdGrid g_WorldMapGridTileIds;
extern s16 g_WorldMapGridWrapFlags;
extern s16 g_WorldMapPlayerAngle;
extern void *g_WorldMapMode7SoundBankBuffer;
extern void *g_WorldMapSoundBankBuffer;
extern void *g_WorldMapTexturePackData;
extern s32 g_WorldMapExitFlag;
extern s32 g_WorldMapRotationMatrixValid;
extern s32 g_WorldMapScreenCenterY;
// The tile position (vx, vz) and tile shape (vy) of each shadow to draw.
extern SVECTOR *g_WorldMapShadows;
extern u16 g_WorldMapSlotStateIds[];
extern s16 g_WorldMapTrailCursor;
// Both read paths zero these two before a read; nothing reads them.
extern s32 D_8009BE48;
extern s32 D_8009CCB0;

// The next chunk of the CD request being read. WorldMapStartCdRead sets it and
// WorldMapCdReadyCallback, which runs in the CD interrupt, advances it.
extern WorldMapCdRequest *volatile g_WorldMapCdRequestCursor;

// Globals and functions shared by several of the overlay's units.
extern void WorldMapAddShadow(s16 shape, VECTOR* pPosition);
extern void WorldMapAllocCloudBuffers(void);
extern void (*g_WorldMapMoveCloudsCallback)(void);
extern void WorldMapUpdateGridOrigin(VECTOR *pScroll);
extern void WorldMapBuildTileIdGrid(VECTOR *pPos);
extern void WorldMapSetGridPosition(VECTOR *pPos);
extern void WorldMapRefreshGrid(VECTOR *pPos);
extern void WorldMapClipGridCells(VECTOR *pPos);
extern void WorldMapDrawTerrain(u_long *pOt, POLY_FT3 *pPrims, VECTOR *pPos);
extern void WorldMapBuildViewMatrixFromRotation(WorldMapPathFrame *pFrame);
extern void WorldMapExtractRotationFromMatrix(MATRIX *pMtx, SVECTOR *pRot);
extern s32 WorldMapInitGroup12Actor(s32 index);
extern s32 WorldMapUpdateGroup12Actor(s32 index);
extern s32 WorldMapInitGroup13Actor(s32 index);
extern s32 WorldMapUpdateGroup13Actor(s32 index);
extern s32 WorldMapInitGroup16Actor(s32 index);
extern s32 WorldMapUpdateGroup16Actor(s32 index);
extern void WorldMapAllocCloudPrimBuffers(void);
extern void WorldMapBuildFadedCluts(u8 *pSrc, u8 *pDst, s32 count, u8 *pFactors);
extern void WorldMapDrawBackdrop(void);
extern void WorldMapDrawSky(void);
extern void WorldMapDrawTrailEntries(void);
extern void WorldMapFreeCloudBuffers(void);
extern void WorldMapFreeCloudPrimBuffers(void);
extern void WorldMapInitBackdropPrims(void);
extern void WorldMapInitEncounterTimers(void);
extern s32 WorldMapInitSceneScriptCamera(s32);
extern void WorldMapMoveClouds(void);
extern s32 WorldMapSelectCameraHeightLevel(s32 nLimit, u16 *pIn, s16 *pOfs);
extern s32 WorldMapSetSlotSceneScript(s32);
extern void WorldMapSetupSkyPrims(void);
extern int WorldMapUpdateGroupModeSequence(int idx);
extern void WorldMapUpdateEncounterTimers(void);
extern void WorldMapUpdateGridCells(void);
extern int WorldMapUpdatePathCamera(int idx);
extern s32 WorldMapUpdateSceneScriptCamera(s32);
extern s16 g_WorldMapCandidateTriangles[];
extern MATRIX g_WorldMapColorMatrix;
extern s32 g_WorldMapExpiredEncounterTimerCount;
extern s32 g_WorldMapFadeStep;
extern s16 g_WorldMapGearSpriteClutX[];
extern s16 g_WorldMapGearSpriteClutY[];
extern s16 g_WorldMapGearSpriteTexX[];
extern s16 g_WorldMapGearSpriteTexY[];
extern s16 g_WorldMapModelRenderModes[];
extern s32 g_WorldMapSceneId;
extern s16 g_WorldMapSceneScript[];
extern s32 g_WorldMapShadowCount;
extern s16 g_WorldMapSpriteSetParams1[];
extern s16 g_WorldMapSpriteSetParams2[];
extern s16 g_WorldMapSpriteSetParams4[];
extern s32 g_WorldMapWaveAngle;
extern s32 g_WorldMapWavePhase;
extern u16 g_WorldMapZone15AreaId;
extern u16 g_WorldMapZone16AreaId;
extern u32 g_WorldMapZone16AreaRect[3];

// Declarations shared by the world_map units.
extern s32 g_WorldMapMode;
extern void* g_WorldMapLoadedFileData;
extern s32 g_WorldMapReloadFileIndex;
extern s32 g_WorldMapPlayerRotation;
extern void* g_WorldMapCompressedMapData;
extern s32 g_WorldMapQueuedCharacterCount;
extern s32 g_WorldMapPrimPacketIndex;
extern s32 g_WorldMapLoopActive;
extern u16 g_WorldMapPad1Held;
extern u16 g_WorldMapPad1PressRepeat;
extern u16 g_WorldMapPad1NewlyPressed;
extern u16 g_WorldMapPad2PressRepeat;
extern u16 g_WorldMapPad2NewlyPressed;
extern u16 g_WorldMapPad2Held;
extern s32 g_WorldMapL2R2PressEdge;
extern s32 g_WorldMapFadeActive;
extern s32 g_WorldMapMode4EntryTriggered;
extern s16 g_WorldMapAreaId;
extern s16 g_WorldMapMode4AreaId;
extern s32 g_WorldMapAreaMode;
extern void WorldMapWaitForQueuedLoads(void);
extern s32 g_WorldMapAreaIndex;
// The eight waypoint tiles of the current world map zone, in 1/4096 tile units
extern u16 g_WorldMapWaypointTileX[WORLD_MAP_WAYPOINT_COUNT];
extern u16 g_WorldMapWaypointTileZ[WORLD_MAP_WAYPOINT_COUNT];
extern void WorldMapEmitSpriteTrailEntries(void);
extern void WorldMapDrawGridSprites(void);
extern void WorldMapDrawSpriteSets(void);
extern void WorldMapWaitForLoadSlotFree(void);
extern void WorldMapDrawClouds(void);
extern s32 g_WorldMapLevelIndex;
extern s32 g_WorldMapSoundBankFileIndex;
extern s32 g_WorldMapMode7SoundBankFileIndex;
extern s32 g_WorldMapTileCellFileIndex;
extern s32 g_WorldMapTileRows;
extern s32 g_WorldMapTileColumns;
extern s32 g_WorldMapTileCellColumnFileIndex;
extern void* g_WorldMapWdsFileBuffer;
extern MATRIX g_WorldMapIdentityMatrix;
extern MATRIX g_WorldMapModeMatrix;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapL2R2Pressed;
extern s32 g_WorldMapL2R2PressedLast;
extern void WorldMapDecompressMapTables(void);
extern void WorldMapAllocSlotPool(void);
extern void WorldMapComputeClipPlaneVectors(void);
extern void WorldMapLoadTextureClut(void);
extern void WorldMapLoadClutAndTpageIds(void);
extern void WorldMapRelocateMapEntryOffsets(void);
extern void WorldMapInitTileAnimEntries(void);
extern void WorldMapInitFrameAnimEntries(void);
extern void WorldMapInitSpriteGroupTables(void);
extern void WorldMapInitTilePrimBuffers(void);
extern void WorldMapInitPrimTemplateBuffers(void);
extern void WorldMapAllocSpritePrimBuffers(void);
extern void WorldMapFreeSpriteSets(void);
extern void WorldMapFreeSpritePrimBuffers(void);
extern void WorldMapFreeTileAnimEntries(void);
extern void WorldMapFreeFrameAnimEntries(void);
extern void WorldMapFreeSpriteGroupTable(void);
extern void WorldMapFreePrimTemplateBuffers(void);
extern void WorldMapFreeTileCells(void);
extern void WorldMapFreeSlotPool(void);
extern s32 g_WorldMapProjectionDistance;
extern MATRIX g_WorldMapViewMatrix;
extern s16 g_WorldMapZoneEntryCount;
// The sprite animation files of the three party members, on foot and in their gears.
extern void *g_WorldMapPartyActorAnimFiles[3];
extern void *g_WorldMapActorAnimFiles[3];
extern u16 g_WorldMapZoneTrailFlags[];
extern u8 g_WorldMapZoneId;
extern u8 g_WorldMapZoneProximity;
extern s32 g_WorldMapPathPointHeights[];
extern u8 *WorldMapGetTileEntry(s32 x, s32 z);
extern u32 g_WorldMapZoneAreaRects[3];
extern s32 g_WorldMapCameraHeight;
extern s16 g_WorldMapCameraPathAnglesModes1To5[];
extern s16 g_WorldMapCameraPathAnglesMode7[];
extern s16 g_WorldMapCameraPathHeightsModes1To5[];
extern s16 g_WorldMapCameraPathHeightsMode7[];
extern s32 g_WorldMapLoadQueueHead;
// The lists of requests queued for reading, from the CD or, on a development unit, from files.
extern WorldMapCdRequest *g_WorldMapCdRequestQueue[WORLD_MAP_LOAD_QUEUE_SIZE];
extern WorldMapLoadEntry *g_WorldMapFileLoadRequestQueue[WORLD_MAP_LOAD_QUEUE_SIZE];
extern WorldMapCdRequest *g_WorldMapCdRequestRecords;
extern WorldMapLoadEntry *g_WorldMapFileLoadRecords;
// What a request's last sector holds past the request's size is read here.
extern u8 *g_WorldMapCdSectorRemainder;
extern s32 g_WorldMapStepSpriteSet;
extern s32 g_WorldMapStepTriangleIndex;
extern s32 g_WorldMapCdReadState;
extern s32 g_WorldMapCdRetryCount;
extern s32 g_WorldMapCdReadErrorCount;
extern MATRIX g_WorldMapGridMatrix;
extern u16 g_WorldMapTileClutIds[];
extern u16 g_WorldMapTpageIds[];
extern s32 WorldMapAddCdRequest(s32 sector, u32 size, void *dest);
extern s32 WorldMapAddFileLoadRequest(char *pName, s32 offset, s32 size, void *pBuffer);
extern void WorldMapReadFileEntries(WorldMapLoadEntry *pEntry);
extern s32 WorldMapSubmitCdRequests(void);
extern s32 WorldMapSubmitFileLoads(void);
extern s16 g_WorldMapGridCellClipResult[];
extern WorldMapTileCell *g_WorldMapTileCellPointers[];
extern void WorldMapInitGfxEnv(void);
extern MATRIX g_WorldMapLightMatrix;
extern void WorldMapDecompressMapData(void);
extern void WorldMapLoadSedsBank(void);
extern void WorldMapInitSpriteSets(void);
extern u16 g_WorldMapSlotStateFrames[];
extern void WorldMapInterpolateQuadraticVector(s32, s16 *, s16 *, s16 *, s32 *);
extern u16 g_WorldMapGroupModeStateIds[];
extern u16 g_WorldMapGroupModeStateFrames[];
extern s16 g_WorldMapSpriteGroup9Rotation[];
extern int WorldMapStartGroupModeSequence(int idx);
extern int WorldMapSnapCameraToPlayer(int idx);
extern int WorldMapInitGroup4Actor(int idx);
extern int WorldMapUpdateGroup4Actor(int idx);
extern int WorldMapInitGroup5Actor(int idx);
extern int WorldMapUpdateGroup5Actor(int idx);
extern int WorldMapInitGroup9Actor(int idx);
extern int WorldMapUpdateGroup9Actor(int idx);
extern int WorldMapInitGroup10Actor(int idx);
extern int WorldMapUpdateGroup10Actor(int idx);
extern u16 g_WorldMapScriptStateIds[];
extern u16 g_WorldMapScriptStateFrames[];
extern void WorldMapQueueFileLoads(void);
extern void WorldMapQueueZoneEntry(s32 slotIndex, VECTOR *pPosition, s16 radius, s16 height);
extern s16 g_WorldMapSpriteSetCount;
extern s16 g_WorldMapModelPointerCount;
extern u16 g_WorldMapTextureClutIds[];
extern s32 WorldMapInitSlotSpriteGroups(s32);
extern s32 WorldMapUpdateSlotSpriteGroups(s32);

extern s32 WorldMapModeInitNop(s32 index);
extern s32 WorldMapUpdateRoamingFrame(s32 index);
extern void WorldMapQueueTwoFileLoads(void);
extern void WorldMapDrawFadeFrames(s32 count, s32 color, s32 colorStep, s32 abr);
extern void WorldMapFreeShadowBuffers(void);
extern void WorldMapDrawShadows(void);
extern void WorldMapUpdateTileAnimEntries(void);
extern void WorldMapUpdateFrameAnimEntries(void);
extern void WorldMapSaveState(void);
extern void WorldMapLoadState(void);
extern void WorldMapEnterMenuMode(void);
extern void WorldMapExitMenuMode(void);
extern void WorldMapSyncGearRideActors(void);
extern s32 WorldMapRollEncounter(VECTOR* pPosition, s32 progress);
extern void WorldMapFlushDrawAndCache(void);
extern void WorldMapPause(void);
extern void WorldMapWaitForControllerConnected(void);
extern void WorldMapPlayBgmFromBuffer(u8* pSrc, s32 index);
extern s32 WorldMapInitNop(s32 index);
extern s32 WorldMapUpdateFrame(s32 index);
extern s32 WorldMapRunSlotScript(s32 index);
extern void WorldMapApproachViewRotation(WorldMapSlot* pPlayer, VECTOR* pDelta);
extern void WorldMapApproachHeight(WorldMapSlot* pPlayer, VECTOR* pDelta);
extern void WorldMapApproachScrollTarget(WorldMapSlot* pPlayer, VECTOR* pDelta);
extern s32 WorldMapApproachValue(s32 current, s32 target, s32 step);
extern s32 WorldMapInitCameraPathFlight(s32 index);
extern s32 WorldMapUpdateCameraPathFlight(s32 index);
extern s32 WorldMapInitActorAtScrollPosition(s32 index);
extern s32 WorldMapUpdateActorScrollAndGroupRotations(s32 index);
extern s32 WorldMapEnterNop(s32 index);
extern s32 WorldMapUpdateFrameWithoutGridSprites(s32 index);
extern int WorldMapSetupPrimTemplates(WorldMapGroup *pEntry, POLY_FT4 *pPrim, s32 count);
extern s32 WorldMapUpdateActorState(s32 idx);
extern int WorldMapInitShakingCamera(int idx);
extern int WorldMapUpdateShakingCamera(s32 idx);
extern int WorldMapSetupGroup4And5ScaledPrims(int idx);
extern int WorldMapUpdateGroup4And5Scale(int idx);
extern int WorldMapSetupGroup6And7ScaledPrims(int idx);
extern int WorldMapUpdateGroup6And7Scale(int idx);
extern s32 WorldMapInitSpriteGroup9Timed(s32 index);
extern int WorldMapActivateSpriteGroup9Timed(int idx);
extern int WorldMapInitGroup0Actor(int idx);
extern s32 WorldMapUpdateGroup0Actor(s32 idx);
extern int WorldMapUpdateSlotActorScriptState(int index);
extern int WorldMapInitCameraTargetsAtPlayerPosition(int index);
extern int WorldMapUpdateCameraSlot(int index);
extern s32 WorldMapInitSlotAtScrollPosition(s32 index);
extern s32 WorldMapStartSpriteGroupsAtSlotPosition(s32 index);
extern void WorldMapSetPrimColors(POLY_FT4 *pPrim, s32 count, s32 a, s32 b, s32 c);
extern s32 WorldMapInitFadeGroups(s32 index);
extern s32 WorldMapUpdateFadeGroups(s32 index);
extern s32 WorldMapSetupSpriteSetPrims(s32 slotIndex);
extern s32 WorldMapUpdateSpriteSetPrims(s32 slotIndex);
extern s32 WorldMapInitGridReload(s32 index);
extern s32 WorldMapUpdateGridReload(s32 slotIndex);
extern void WorldMapSetSpriteSetParent(s32 parentIndex, s32 childIndex);
extern s32 WorldMapFindSpriteSet(void *pArg, s16 *pOut);
extern void WorldMapProjectTriangleNormal(VECTOR *pPos, VECTOR *pOut, VECTOR *pNormal, u16 setIndex, u16 triIndex);
extern s32 WorldMapCheckTriangleEdgeSide(VECTOR *pPos, s32 yOffset, u16 setIndex, u16 triIndex);
extern s32 WorldMapGetTriangleClipCode(VECTOR *pPos, VECTOR *pRef, s32 setIndex, s32 triIndex);
extern void WorldMapDrawSlotSprites(void);
extern s32 WorldMapInitSlotAngleStep8(s32 index);
extern s32 WorldMapUpdateSlotRotationMatrices(s32 index);
extern s32 WorldMapSetSceneLayerTPages(s32 index);
extern s32 WorldMapSetWaypointModelParents(s32 index);
extern s32 WorldMapSetDriftModelParents(void);
extern s32 WorldMapHideSpriteSetGroups(s32 index);
extern void WorldMapInitSpriteGroupSprites(s32 groupIndex, SVECTOR* pPos, SVECTOR* pRot);
extern void WorldMapDeactivateSpriteGroup(s32 groupIndex);
extern void WorldMapExpireGroupTrailEntries(s32 groupIndex);
extern s32 WorldMapInitPartyActorSlotSprite(s32 slotIndex);
extern void WorldMapInitActorSpriteBySlot(WorldMapSlot *pActor, int index);
extern int WorldMapModeInitCharacterSprite1(int index);
extern int WorldMapModeInitCharacterSprite2(int index);
extern int WorldMapMoveActorTowardTarget(WorldMapSlot *pActor);
extern void WorldMapFindZoneAtPosition(VECTOR *pPos, s32 radius, s32 height, u8 *pProximity, u8 *pZoneId);
extern void WorldMapUpdateSpriteGroupFromActor(s32 groupIndex, WorldMapSlot *pActor, WorldMapScreenPos *pPos);
extern int WorldMapModeInitPartyActor0(int index);
extern int WorldMapModeInitPartyActor1(int index);
extern int WorldMapModeInitPartyActor2(int index);
extern void WorldMapGetGameStatePosition(VECTOR *pOut);
extern s32 WorldMapModeInitVehicle(s32 idx);
extern s32 WorldMapModeInitSpriteSets2And3(s32 index);
extern void WorldMapUpdateL2R2PressEdge(void);
extern s32 WorldMapUpdateSlotTurnAndAreaEntry(WorldMapSlot *pPlayer);
extern s32 WorldMapUpdateSlotTurnAndZoneEntry(WorldMapSlot *pPlayer);
extern s32 WorldMapUpdateSlotTurnAndPressEntry(WorldMapSlot *pPlayer);
extern s32 WorldMapUpdateFlightControls(WorldMapSlot *pPlayer);
extern s32 WorldMapModeInitFadeRect(s32 idx);
extern s32 WorldMapUpdateScreenFade(s32 idx);
extern s32 WorldMapInitAreaNameString(s32 index);
extern void WorldMapFreeAreaNameString(void);
extern s32 WorldMapInitMode4AreaNameString(s32 index);
extern void WorldMapFreeMode4AreaNameString(void);
extern void WorldMapWrapPosition(VECTOR* p);
extern void WorldMapWrapDelta(VECTOR* p);
extern void WorldMapWrapDeltaScaled(VECTOR* p);
extern s32 WorldMapInterpolatePlaneHeight(VECTOR* p0, VECTOR* p1, VECTOR* p2);
extern void WorldMapBuildTilePlaneNormal(VECTOR* pNormal, s32 x, s32 z);
extern s32 WorldMapGetTilePlaneHeight(s32 x, s32 z);
extern s32 WorldMapGetWaveHeight(s32 x, s32 z);
extern s16 WorldMapGetTileHalfIndex(VECTOR* p);
extern s32 WorldMapGetTileGroup(VECTOR* p);
extern s16 WorldMapGetTileKindValue(s16 row, s16 col);
extern s32 WorldMapGetTileShapeAxisDirection(VECTOR* p, VECTOR* pPos, VECTOR* pOut);
extern s32 WorldMapGetTileDistance(VECTOR* p0, VECTOR* p1);
extern void WorldMapBuildDirectionFromPositions(VECTOR* p0, VECTOR* p1, VECTOR* pVector, s16* pAngle);
extern s32 WorldMapSelectAreaAtPosition(VECTOR* p, s32 index);
extern s32 WorldMapFindAreaOfModeAtPosition(VECTOR* p, s32 index, s32 mode);
extern s32 WorldMapResolveStep(VECTOR* pBase, VECTOR* pDelta, VECTOR* pOut, s32 scale, s32 kind);
extern s32 WorldMapResolveFlightStep(VECTOR* pBase, VECTOR* pDelta, VECTOR* pOut, s32 scale, s32 kind);
extern void WorldMapInitLoadQueues(void);
extern void WorldMapFreeLoadQueues(void);
extern s32 WorldMapGetQueuedLoadCount(void);
extern s32 WorldMapUpdateLoadQueue(void);
extern void WorldMapBuildPathFrame(WorldMapPathFrame *pOut, VECTOR *pTarget, s32 height, SVECTOR *pAngles);
extern void WorldMapBuildViewMatrix(WorldMapPathFrame *p);
extern s32 WorldMapStartSlot(s32 index, s32 value);
extern void WorldMapSetSlotEnterHandler(WorldMapSlotHandler pHandler, s32 index);
extern void WorldMapAddSlot(WorldMapSlotHandler pEnterHandler, WorldMapSlotHandler pUpdateHandler);
extern void WorldMapUpdateSlots(void);

// The arrays the save copies whole.
typedef struct {
    /* 0x0 */ WorldMapSlot slots[WORLD_MAP_SLOT_COUNT];
} WorldMapSlotBlock; // Size: 0x2000

typedef struct {
    /* 0x0 */ s16 timers[WORLD_MAP_ENCOUNTER_TIMER_COUNT];
} WorldMapEncounterTimerBlock; // Size: 0x20

typedef struct {
    /* 0x0 */ WorldMapTrail entries[WORLD_MAP_TRAIL_COUNT];
} WorldMapTrailBlock; // Size: 0x280

// The world-map save slot at g_WorldMapSaveBlock: the actor block followed by the small
// world-map globals. Each field is the save slot's copy of the world-map global of the
// same name (WorldMapSaveState writes it, WorldMapLoadState restores it); the save
// writes cameraRot and gridOrigin as two words each.
typedef struct {
    /* 0x0000 */ WorldMapSlotBlock actors;
    /* 0x2000 */ VECTOR scrollTarget;
    /* 0x2010 */ s32 playerAngle;
    /* 0x2014 */ s32 randomTimerPeriod;
    /* 0x2018 */ s32 randomTimerCount;
    /* 0x201C */ s32 randomTimerCountdown;
    /* 0x2020 */ WorldMapEncounterTimerBlock randomTimers;
    /* 0x2040 */ WorldMapTrailBlock trail;
    /* 0x22C0 */ s32 trailCursor;
    /* 0x22C4 */ SVECTOR cameraRot;
    /* 0x22CC */ s32 cameraHeight;
    /* 0x22D0 */ s32 fadeLevel;
    /* 0x22D4 */ VECTOR scroll;
    /* 0x22E4 */ SVECTOR gridOrigin;
    /* 0x22EC */ VECTOR cameraTarget;
} WorldMapSaveData; // Size: 0x22FC

extern WorldMapSaveData g_WorldMapSaveBlock;

#endif
