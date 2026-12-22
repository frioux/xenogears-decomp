#include "common.h"
#include "psyq/libgpu.h"
#include "system/memory.h"
#include "system/archive.h"
#include "battling/actor.h"
#include "battling/option.h"
#include "battling/vblank.h"

// The pixel depth of the TIM a battle quad samples: GetTPage's tp argument, which
// also says how many texels one halfword of the image holds.
#define BATTLE_TEX_DEPTH_4BIT 0
#define BATTLE_TEX_DEPTH_8BIT 1
#define BATTLE_TEX_DEPTH_16BIT 2

// g_BattleControlFlags bit 0: set while the player, not the COM, drives both sides.
#define BATTLE_CONTROL_FLAG_USER 0x1

// The size HeapAlloc gives the 128x128 battle grid the archive decompresses into,
// and the ordering table BattleCreateOrderingTablePair splits in two.
#define BATTLE_GRID_CELLS_SIZE 0x10010
#define BATTLE_ORDERING_TABLE_SIZE 0x1000

// Frames of no button input before the battle hands both sides to the COM, and the
// number of frames C1 may be held on the default text list to skip that wait.
#define BATTLE_IDLE_TIMEOUT 0x4650
#define BATTLE_IDLE_HOLD_COUNT 0x78

// The archive directory an actor's entry is loaded from below, the value
// src/battling/main/misc12.c's BattleInitGraphics selects too;
// include/system/archive.h's ARCHIVE_DIR_* list stops at 0x2C.

// Quarter and three-quarter turn of the 12-bit angle rcos/rsin work in, the space
// src/battling/main/misc2.c names (BATTLE_ANGLE_QUARTER_TURN,
// BATTLE_ANGLE_HALF_TURN).
#define BATTLE_ANGLE_QUARTER_TURN 0x400
#define BATTLE_ANGLE_THREE_QUARTER_TURN 0xC00

// The fill lengths, in bar pixels, at which the gauge bar's first segment
// (barPrim[0]) and its tapered second segment (barPrim[1] at pBase+0x18) are full.
#define BATTLE_GAUGE_BAR_SEGMENT1_END 56
#define BATTLE_GAUGE_BAR_SEGMENT2_END 72

// How far, in bar pixels, the far x of a filled segment sits behind the fill
// value: the first segment's by 4 (the second segment's far x starts from the
// same offset), the third segment's (barPrim[2] at pBase+0x30) by 8.
#define BATTLE_GAUGE_BAR_SEGMENT1_TAPER 4
#define BATTLE_GAUGE_BAR_SEGMENT3_TAPER 8

// The two colour words BattleSetGaugeBarPrimColor stamps into the side meter
// quad: POLY_F4's primitive code 0x28 in the top byte, then the RGB (white, or
// red with only its first channel set).
#define BATTLE_GAUGE_METER_COLOR_WHITE 0x2800FFFF
#define BATTLE_GAUGE_METER_COLOR_RED 0x280000FF

// .sdata/.bss of the overlay (supplied by splat's asm segments)
extern u8 g_BattleDrawBufferIndex;
extern s16 g_BattleEffectFrameTimer;
extern s32 g_BattleScreenMode;
extern s32 g_BattleMode;
extern u8 g_BattleTransitionFlag;
extern u8* g_BattleSlotEntryBuffers[];
extern s32 g_BattleSedsEntryId;
extern s32 g_BattleAudioManagerEnabled;
extern s32 g_BattlingAudioManager;
extern u8 g_BattleSlot1EntryId;
extern u8 g_BattleSlot0EntryId;
extern u8 g_BattleRotatedPartModel[];
extern u8 g_BattleControlFlags;
extern s32 g_BattleMotionSpeedScale;
extern u8* g_BattleRootOrderingTable;
extern u8* g_BattleEffectImageActive;


extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern s32 ArchiveCdDataSync(s32 mode);
extern void BattleEffectStepFire(void);
extern void BattleDrawFighterSelection(void* pOt, s32 arg);
extern void BattleDrawTextPrims(void* pOt);
extern void BattleDrawEffectImage(void* pOt, s32 arg1, s32 arg2);
extern void BattleYieldTask(void);
extern void SoundSetAudioManagerTempoScaleWithFade(s32 arg0, s32 arg1, s32 arg2);
extern void BattleEffectFreeResources(void);
extern void BattleClearScreen(s32 arg);
extern void BattleSetScreenMode(s32 arg);
extern void SoundRemoveSedsEntry(s32 arg);
extern void SoundStopAudioManager(s32 arg);
extern void SoundDestroyAudioManager(s32 arg);
extern void BattlePackOptionWord(void);
extern void ChangeGameState(s32 state);
extern void Vsync(s32 mode);
extern void MainLoop(s32 arg);
extern void* BattleCreateObject(void);
extern void* BattleCreateModelPart(void);
extern void BattleSetNodeModelPart(void* pA, void* pB);
extern void BattleAttachModelPart(void* pA, void* pB);
extern void BattleAppendListEntry(void* pList, void* pNode);
extern void* BattleLoadArchiveEntry(s32 arg);
extern void BattleAttachActorPrims(void* pData);
extern s32 BattleCheckActorBelowBreakThreshold(s32 arg0, s32 arg1);
void BattleAddSharedPrim(void);

// The header at the start of the block pData->pHeader points at, once
// BattleRelocateBlockPointers has fixed up its +0x30 offset. It is the block the
// actor's script pointer (+0x8FC) addresses, so the fields the units that read
// the script name carry their names: src/battling/main/misc2.c's ActorScript (the
// part indices, the two scales, the facing) and misc1.c's BattleActorScriptHeader (the
// render pair).
typedef struct {
    /* 0x00 */ u8 basePartIndex;
    /* 0x01 */ u8 partIndex0;
    /* 0x02 */ u8 partIndex1;
    /* 0x03 */ u8 radius;
    /* 0x04 */ s16 vertexIndex0;
    /* 0x06 */ s16 vertexIndex1;
    /* 0x08 */ s16 baseVertexIndex;
    /* 0x0A */ u8 pad0A[0x2];
    /* 0x0C */ u16 speedScale; // 8.8 speed, copied into the actor's moveSpeed/moveSpeedBase
    /* 0x0E */ u8 visiblePartCount;
    /* 0x0F */ u8 stepScale; // copied into the actor's stepScale by misc2's BattleActorResetForRound
    /* 0x10 */ u8 effectColorR;
    /* 0x11 */ u8 effectColorG;
    /* 0x12 */ u8 effectColorB;
    /* 0x13 */ u8 pad13;
    /* 0x14 */ s16 angleX;
    /* 0x16 */ s16 angleYStep;
    /* 0x18 */ s16 offsetY;
    /* 0x1A */ s16 offsetZ;
    /* 0x1C */ s16 modelColor;
    /* 0x1E */ u16 angleY;
    /* 0x20 */ u16 facing;
    /* 0x22 */ u8 pad22[0x2];
    // The actor's camera rig (misc2's BattleInitCameraAroundActor copies these into the
    // g_BattleRender* globals BattleUpdateCameraPosition feeds to rcos/rsin).
    /* 0x24 */ s16 cameraAngleOffset;
    /* 0x26 */ s16 cameraYOffset;
    /* 0x28 */ s16 cameraTargetYOffset;
    /* 0x2A */ s16 cameraRadius;
    /* 0x2C */ u8 pad2C[0x4];
    /* 0x30 */ s32 visiblePartIndicesOffset; // byte offset of the sprite table from the block start
} Misc10SpriteHeader; // Size: 0x34
STATIC_ASSERT_SIZEOF(Misc10SpriteHeader, 0x34);

// One 4-byte action slot of the block's +0x18 array; only the flag byte is read.
typedef struct {
    /* 0x0 */ u8 modelOffset;
    /* 0x1 */ u8 lunge;
    /* 0x2 */ u8 drawTrail;
    /* 0x3 */ u8 flags;
} Misc10ActionSlot; // Size: 0x4

// One 0x20-byte entry of the g_BattleFighterActionRows table (the same table src/battling/
// main/misc6.c calls BattleFilterEntry); +0xA holds one flag byte per action
// slot and this unit counts 14 of them. The actor's pActionRow (+0x1600) is
// &g_BattleFighterActionRows[typeId] (retail asm, BattleInitActor), so the fields misc2 and
// misc18 read through their own pActionData at that same offset are this one.
typedef struct {
    /* 0x00 */ s16 scale; // the multiplier misc2's BattleActorBeginFrame applies to an action's points byte
    /* 0x02 */ u8 pad02[0x2];
    /* 0x04 */ s16 requiredProgress; // the word src/battling/main/misc6.c reads as the entry's progress gate
    /* 0x06 */ u8 actionChances[0x4]; // one probability byte per action, copied out by misc18's BattleLoadWorkActionChances
    /* 0x0A */ u8 slotFlags[0xE];
    /* 0x18 */ u8 percent; // stored verbatim into the slot gauge's percent byte, and message 3 only swaps in its model while it is non-zero (misc2's BattleActionData)
    /* 0x19 */ u8 pad19[0x7];
} Misc10ActionRow; // Size: 0x20

// The relocated resource block pData points at: the layout
// BattleRelocateBlockPointers in src/battling/main/misc14.c fixes up, so each
// pointer below is a byte offset from the block start before that call. The
// three pointers at 0x00-0x08 are what that file's BattleCreateModelTree walks to
// build the actor's nodes: the part descriptors, the model data they index and
// the per-part animation list.
typedef struct {
    /* 0x00 */ u8* pPartList; // count word followed by 0x10-byte part descriptors
    /* 0x04 */ u8* pModelData; // base of the 0x38-byte model part records
    /* 0x08 */ u8* pAnimList; // count word followed by 0x14-byte entries
    /* 0x0C */ u8* pTimImage; // TIM uploaded with the battle-wide tpage/clut (misc14's BattleRelocateBlockPointers)
    /* 0x10 */ Misc10SpriteHeader* pHeader;
    /* 0x14 */ u8* pPartTimings;
    /* 0x18 */ Misc10ActionSlot* pActions;
    /* 0x1C */ u32 pSelf; // the block's own address, the base every pointer above is rebased against
    /* 0x20 */ u8* pImage;
} Misc10Block; // Size: 0x24

// A 32-bit component vector; the actor's position blocks are this wide.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
    /* 0xC */ s32 w;
} Vec4; // Size: 0x10
STATIC_ASSERT_SIZEOF(Vec4, 0x10);

// One of the actor's eight 0x44-byte effect slots; the layout and the names are
// src/battling/main/misc2.c's, the unit that drives its fields.
typedef struct {
    /* 0x00 */ VECTOR pos;
    /* 0x10 */ VECTOR prevPos;
    /* 0x20 */ SVECTOR velocity;
    /* 0x28 */ SVECTOR direction;
    /* 0x30 */ u8 active;
    /* 0x31 */ u8 scale;
    /* 0x32 */ u8 drawKind;
    /* 0x33 */ u8 mode;
    /* 0x34 */ u8 pad34[0x4];
    /* 0x38 */ s32 key;
    /* 0x3C */ s16 percent;
    /* 0x3E */ s16 dirWeight;
    /* 0x40 */ s16 life;
    /* 0x42 */ u8 pad42[0x2];
} BattleEffectSlot; // Size: 0x44
STATIC_ASSERT_SIZEOF(BattleEffectSlot, 0x44);

// The model chain the actor's +0x5C pointer heads. That node's +0x4 is the
// model record (src/battling/main/misc2.c reads the same field as the model),
// the record's own +0x4 leads to the part data, and the part data's +0x30 is the
// list of part nodes a created draw object joins.
typedef struct {
    /* 0x00 */ u8 unk00[0x30];
    /* 0x30 */ void* pPartList;
} Misc10PartData; // Size: 0x34

typedef struct {
    /* 0x0 */ u32 unk00;
    /* 0x4 */ Misc10PartData* pPartData;
} Misc10ModelRecord; // Size: 0x8

typedef struct {
    /* 0x0 */ u32 state; // which payload the node carries: 1 a model part, 2 an entry list, 5 a work block (misc13's BattleModelNode, whose BattleSetNode* helpers set it)
    /* 0x4 */ Misc10ModelRecord* pModel;
} Misc10ModelNode; // Size: 0x8

// The per-frame display work the actor group owns (the pointer it carries at
// +0x284): one ordering-table pointer per draw buffer. src/battling/main/misc9.c
// declares the same block as Misc9DisplayWork.
typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ u_long* pOt[2];
} Misc10DisplayWork; // Size: 0xC

// A battle participant as this unit drives it. The offsets are those of
// src/battling/main/misc2.c's Actor, and the fields below carry its names.
typedef struct {
    /* 0x000 */ Vec4 position;
    /* 0x010 */ s32 vx;
    /* 0x014 */ s32 vy;
    /* 0x018 */ s32 vz;
    /* 0x01C */ u8 pad1C[0x4];
    /* 0x020 */ s32 pushVx;
    /* 0x024 */ s32 pushVy;
    /* 0x028 */ s32 pushVz;
    /* 0x02C */ u8 pad2C[0x4];
    /* 0x030 */ s32 steerVx;
    /* 0x034 */ s32 steerVy;
    /* 0x038 */ s32 steerVz;
    /* 0x03C */ u8 pad3C[0x4];
    /* 0x040 */ s32 stepDistance;
    /* 0x044 */ s32 steerSpeed;
    /* 0x048 */ s32 distance;
    /* 0x04C */ u8 modelIndex;
    /* 0x04D */ u8 pad4D;
    /* 0x04E */ u8 prevPartIndex;
    /* 0x04F */ u8 animSpeed;
    /* 0x050 */ s16 lastFrame;
    /* 0x052 */ u8 animSpeedBonus;
    /* 0x053 */ u8 pad53;
    /* 0x054 */ s32 angle; // the actor's facing, added to the script's camera angle before rcos/rsin (misc2)
    /* 0x058 */ u8* pTimData;
    /* 0x05C */ Misc10ModelNode* pModelLink;
    /* 0x060 */ u8* pObject;
    /* 0x064 */ u8 pad64[0x8];
    /* 0x06C */ Vec4 prevPosition; // the position x,y,z,pad copied here before the frame's movement
    /* 0x07C */ u8* pPartTimings;
    /* 0x080 */ Misc10ActionSlot* pActions;
    /* 0x084 */ u8* pActionEntry; // the entry the move in progress selected (src/battling/main/misc2.c)
    // Ramped 0..0x100 deflection of one input direction each: misc2's BattleUpdateActorMoveInput
    // charges the direction the input selects and decays the other three.
    /* 0x088 */ s32 inputLeft;
    /* 0x08C */ s32 inputUp;
    /* 0x090 */ s32 inputRight;
    /* 0x094 */ s32 inputDown;
    /* 0x098 */ s32 inputRampStep;
    /* 0x09C */ s32 inputDecayStep;
    /* 0x0A0 */ u8 padA0[0x8];
    /* 0x0A8 */ s32 unkA8;
    /* 0x0AC */ u8 padAC[0x4];
    /* 0x0B0 */ s32 floorY;
    /* 0x0B4 */ s16 gaugeValue;
    /* 0x0B6 */ s16 gaugePoints;
    /* 0x0B8 */ s16 prevGaugeValue;
    /* 0x0BA */ s16 gaugeLevel;
    /* 0x0BC */ s16 gaugeMax;
    /* 0x0BE */ s16 breakThresholdOffset;
    /* 0x0C0 */ u8 gaugeWidth;
    /* 0x0C1 */ u8 prevGaugeWidth;
    /* 0x0C2 */ u8 flashTimer;
    /* 0x0C3 */ u8 actionPhaseTimer;
    /* 0x0C4 */ u8 state;
    /* 0x0C5 */ u8 actionPhase;
    /* 0x0C6 */ u8 prevState;
    /* 0x0C7 */ u8 padC7;
    /* 0x0C8 */ s16 hitReactionTimer;
    /* 0x0CA */ s16 knockbackTimer;
    /* 0x0CC */ u16 sideBaseAngle;
    /* 0x0CE */ s16 facingOffset;
    /* 0x0D0 */ u32 flags;
    /* 0x0D4 */ u32 stateFlags; // masked and tested by the movement code (src/battling/main/misc2.c)
    /* 0x0D8 */ u8* pTarget;
    /* 0x0DC */ u8 unk0DC[0x1A8];
    /* 0x284 */ Misc10DisplayWork* pDisplayWork;
    /* 0x288 */ u8 pad288[0x3BC];
    /* 0x644 */ s32 gaugePercent;
    /* 0x648 */ s32 facingAngle;
    /* 0x64C */ BattleEffectSlot effectSlots[8];
    /* 0x86C */ u8 pad86C[0x90];
    /* 0x8FC */ u8* pScript;
    /* 0x900 */ s16* pModelScriptOffsets; // one script offset per model index, the table right after the header
    /* 0x904 */ u8* pVisiblePartIndices;
    /* 0x908 */ u8 visiblePartCount;
    /* 0x909 */ u8 typeId;
    /* 0x90A */ u8 typeFlags;
    /* 0x90B */ u8 timer; // counted down by the ground-effect pass (src/battling/main/misc2.c)
    /* 0x90C */ s16 actionAngle; // latched when actionPhase 2 starts, copied into `angle` each frame (misc2's BattleActorUpdateVelocity)
    /* 0x90E */ u8 savedModelIndex;
    /* 0x90F */ u8 pad90F;
    /* 0x910 */ u8 soundTimer; // frames left before the gauge sound repeats (src/battling/main/misc2.c)
    /* 0x911 */ u8 flaggedActionCount;
    /* 0x912 */ u8 unflaggedActionCount;
    // 0x914..0x15D0 hold the action timers, the four bound/mid points, the part
    // animation state, the message queue and the 0xC00 state record misc2's
    // BattleActor names; this unit's own code stops at 0x912.
    /* 0x913 */ u8 unk913[0xCC1];
    /* 0x15D4 */ u8 effectColorR;
    /* 0x15D5 */ u8 effectColorG;
    /* 0x15D6 */ u8 effectColorB;
    /* 0x15D7 */ u8 pad15D7;
    /* 0x15D8 */ u8 pad15D8[0x10];
    /* 0x15E8 */ s16 unk15E8;
    /* 0x15EA */ s16 unk15EA;
    /* 0x15EC */ s16 unk15EC; // read as two 16-bit words by misc2's BattleComputeScaledFieldDelta
    /* 0x15EE */ s16 unk15EE;
    /* 0x15F0 */ s16 stepScale; // from the script header's stepScale; multiplies the distance into stepDistance
    /* 0x15F2 */ s16 moveSpeed;
    /* 0x15F4 */ s16 moveSpeedBase;
    /* 0x15F6 */ s16 unk15F6; // the round reset sets 0x100 here and 0 at the next word (misc2)
    /* 0x15F8 */ s16 unk15F8;
    /* 0x15FA */ u8 pad15FA[0x2];
    /* 0x15FC */ void* pWork; // the per-slot work record the state handlers run on (misc17/misc18's pWork)
    /* 0x1600 */ Misc10ActionRow* pActionRow;
} Misc10Actor; // Size: 0x1604
STATIC_ASSERT_SIZEOF(Misc10Actor, 0x1604);

typedef struct {
    /* 0x00 */ u8 unk00[0x44];
    /* 0x44 */ s16 rotX;
    /* 0x46 */ s16 rotY;
    /* 0x48 */ s16 rotZ;
} Misc10Draw; // Size: unknown

typedef struct {
    /* 0x0 */ u16 entryIndex;
    /* 0x2 */ u16 pad2;
    /* 0x4 */ s32 buffer;
} Misc10Resource; // Size: 0x8

typedef struct {
    /* 0x00 */ u8 unk00[0x310];
} Misc10Prim; // Size: 0x310

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
} Misc10Point; // Size: 0x4

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 w;
    /* 0x6 */ u16 h;
} Misc10TexRect; // Size: 0x8

typedef struct {
    /* 0x00 */ u8 mode[0x04];
    /* 0x04 */ Misc10Point* crect;
    /* 0x08 */ u8 caddr[0x04];
    /* 0x0C */ Misc10TexRect* prect;
} Misc10TimRects; // Size: 0x10

// The archive header ResolveArchiveEntryPointers relocates before BattleInitViewOriginRing
// and the rest read it: the message strings and the action-row table are the only
// two pointers this unit takes out of it.
typedef struct {
    /* 0x0 */ u32 pointerCount; // ResolveArchiveEntryPointers fixes up this many relative pointers, the two below them
    /* 0x4 */ u8* pMessageStrings;
    /* 0x8 */ Misc10ActionRow* pActionRows;
} Misc10ArchiveHeader; // Size: 0xC

// The battle texture archive BattleMain decompresses just before it calls the
// TIM loaders; src/battling/main/misc11.c declares the whole 0x94-byte record as
// BattlingTextureArchive and names the entries it loads, and this function takes
// two of the ones it leaves unnamed.
typedef struct {
    /* 0x00 */ s32 pointerCount;
    /* 0x04 */ u_long* unk04[0xD];
    /* 0x38 */ u_long* pQuadTim;
    /* 0x3C */ u_long* unk3C[3];
    /* 0x48 */ u_long* pSpanTim[4];
    /* 0x58 */ u_long* pHudTim[6];
} Misc10TextureArchive; // Size: 0x70, the head of misc11's 0x94-byte archive

extern Misc10ActionRow* g_BattleFighterActionRows;
extern Misc10Actor g_BattleActor1;
extern Misc10Actor g_BattleActor0;
extern Misc10Resource g_BattleLoadResources[];
extern Misc10Prim g_BattleSharedPrimBuffer[];

extern s16 g_BattleDebugFlags;
extern s32* g_BattleGridCells;
extern u8* g_BattleMessageStringTable;
extern s32 g_BattleMultiplyNodeMatrices;
extern u16 g_BattleFrameWaitCount;
extern u8 g_BattleIsEventBattle;
extern u8 g_BattleStageLightIndex;
extern u8 g_BattleRubberBandEnabled;

extern s32 g_BattleStateAdvanceRequested;
extern s32 g_BattleSavedScreenMode;
extern s32 g_BattleFrameCounter;
extern s32 g_BattleActor1PosY;
extern s32 g_BattleActor0PosY;
extern s32 g_BattleActor1PosZ;
extern s32 g_BattleResultSide;
extern s16 g_BattleCombatant0DownCount;
extern s16 g_BattleCombatant1DownCount;
extern u8 g_BattleMessageWindow[];
extern u16 g_C1ButtonState;
extern u16 g_C2ButtonState;
extern u16 g_C1ButtonStateNewlyPressed;
extern u16 g_C1ButtonStatePressRepeat;
extern s32 g_SoundAudioManager;
extern u8 g_BattleRequestedMode;
extern u8 g_BattlingRequestedStartEntry0;
extern u8 g_BattlingRequestedStartEntry1;
extern u8 g_BattleRequestedMatchCount;
extern u8 g_BattleRequestedDifficultyLevel;
extern s32 g_BattleStartEntry0;
extern s32 g_BattleStartEntry1;
extern void* g_BattleSlotEntryBuffer1;
extern s32 g_BattleFloorOutlineArc;
extern void* g_BattleActor0Node;
extern void* g_BattleActor1Node;
extern s32 g_BattleActor0PosZ;

extern void* BattleCreateOrderingTablePair(s32 count);
extern void* BattleCreateLightGroup(void* pParent);
extern void ModelPartResolvePointers(void* pModelPart);
extern void ArchiveStartStreamQueue(void* pQueue, s32 arg1, s32 arg2);
extern void BattleSetScreenResolution(s32 width, s32 height);
extern void BattleClearLineSlots(void);
extern void ModelSetEnvMapUvTransform(s16 a0, s16 a1, s32 a2, s32 a3);
extern void ControllerSetFrameCallback(void (*pCallback)(void));
extern void FontLoadClut(short xDest, u_short yDest);
extern void SystemTransferPaletteToVRAM(short xDest, short yDest);
extern void BattleInitTextLists(void);
extern void BattleInitOptionDefaults(void);
extern void BattleEffectClearResourcePointers(void);
extern void BattleFreeScreenBuffer(s32 arg);
extern void SoundAddSedsEntry(s32 entryId);
extern s32* SoundCreateAudioManagerOnHeap(void* pData);
extern void SoundPlayAudioManager(s32* pManager, s32 volume, s32 frames);
extern void LZSSDecompress(void* pSrc, void* pDst);
extern void* LZSSHeapDecompress(void* pCompressed, s32 flags);
extern void BattleInitDrawResources(void);
extern void ResolveArchiveEntryPointers(void* pHeader);
extern void BattleBuildFighterList(s32 arg);
extern void BattleInitViewOriginRing(u8* pArchive);
extern void BattleEffectInitTextures(void* pArchive);
extern void BattleLoadTextTimImages(void* pArchive);
extern void BattlingLoadTextureArchive(void* pArchive);
extern void BattleInitHudQuads(Misc10TextureArchive* pArchive);
extern void BattleLoadTextureTimAndPrims(u8* pArchive);
extern void BattleInitSpriteRectTable(void);
extern void BattleInitMessageWindow(void);
extern void BattleFreeNodeTree(void* pNode);
extern void BattleInitTextWindow(void);
extern void BattleEffectInitResources(void);
extern void BattleResetState(void);
extern void SystemStringReset(void* pString);
extern void BattleFreeSpriteArchive(void);
extern void BattleLoadSelectionTextures(s32 entry0, s32 entry1);
extern void BattleInitTutorialMessage(void);
extern s32 BattleIsDefaultTextList(void);
extern void BattleReloadSlotEntries(void);
extern void BattleUpdateTextWindow(void);
extern void ControllerMergeStates(void);
extern void BattleYieldTask(void);
extern void SystemStringUpdateAndDraw(void* pString, void* pOt, s32 arg);
extern void BattleUpdateFight(void* pActor1, void* pActor0);
extern void BattleOrbitCameraAroundCombatants(void* pActor1, void* pActor0);
extern void BattleUpdateReplay(void* pActor1, void* pActor0);
extern void BattleUpdateResultScreen(void* pActor1, void* pActor0);
extern void BattleRenderCameraFrame(void* pScene);
extern void BattleRenderLightGroupFrame(void* pScene);
extern void BattleUpdateWinnerStatsScreen(void* pScene);
extern void BattleClearLightGroupOrderingTable(void* pScene);
extern void BattleUpdateTutorialScreen(void);
extern void BattleUpdateSpinCamera(s32 arg);
extern void SetGeomScreen(long distance);
extern void FontSetColor(s32 red, s32 green, s32 blue);
extern void FontSetPositionsByOffsetClamped(s32 offsetX, s32 offsetY);
extern void BattleSetScreenTileBlack(void);
extern void BattleSetScreenTileGrey(void);
extern void BattleClearAndQueueActorPrims(void* pScene);
extern char BattleResetForNextRound(void);
extern void BattleEffectUploadClut(u8* pColor0, u8* pColor1);
extern void BattleInitActor(Misc10Actor* pActor, Misc10Block* pData, s32 side);

extern void BattleSetTpageAndClut(s16 x, s16 y, s16 clutX, s16 clutY);
extern void BattleClearTpageAndClut(void);
extern void* BattleRelocateBlockPointers(void* pData);
extern u8* BattleCreateModelTree(u8* pArg);
extern u8* BattleSetActorSoundTable(Misc10Actor* pActor);

s32 BattleQueueActorPrims(Misc10Actor* pActor) {
    Misc10DisplayWork* pWork = pActor->pDisplayWork;

    BattleDrawEffectImage((u8*)pWork->pOt[g_BattleDrawBufferIndex] + 8, 0xC0, 0);
    BattleDrawTextPrims((u8*)pWork->pOt[g_BattleDrawBufferIndex] + 4);
    BattleAttachActorPrims(pWork);
    BattleAddSharedPrim();
    return 0;
}

void BattleDrawEffectFrame(void) {
    if (g_BattleEffectFrameTimer != 0) {
        BattleEffectStepFire();
        BattleDrawFighterSelection(g_BattleRootOrderingTable, 0);
        BattleDrawTextPrims(g_BattleRootOrderingTable);
        BattleDrawEffectImage(g_BattleRootOrderingTable, 0xC0, 1);
        BattleYieldTask();
    }
}

void BattleUpdateEffectTimer(void) {
    s16 timer;

    timer = g_BattleEffectFrameTimer;
    if (timer != 0) {
        timer = timer - 4;
        g_BattleEffectFrameTimer = timer;
        if (timer <= 0) {
            g_BattleEffectFrameTimer = 0;
            g_BattleEffectImageActive = 0;
            SoundSetAudioManagerTempoScaleWithFade(g_BattlingAudioManager, 0x100, 0);
            g_BattleMotionSpeedScale = 0x100;
            BattleEffectFreeResources();
        } else {
            BattleDrawEffectImage(g_BattleRootOrderingTable, timer, 1);
        }
    } else {
        g_BattleEffectImageActive = 0;
    }
}

void BattleActorCreateRotatedPart(Misc10Actor* pActor) {
    void* pPartList;
    Misc10Draw* pObject;
    u8* pModelPart;

    pPartList = pActor->pModelLink->pModel->pPartData->pPartList;
    pObject = BattleCreateObject();
    pModelPart = BattleCreateModelPart();
    BattleSetNodeModelPart(pObject, pModelPart);
    BattleAttachModelPart(pModelPart, g_BattleRotatedPartModel);
    BattleAppendListEntry(pPartList, pObject);
    pObject->rotY = BATTLE_ANGLE_THREE_QUARTER_TURN;
    pObject->rotX = 0;
    pObject->rotZ = BATTLE_ANGLE_QUARTER_TURN;
}

void BattleInitActor(Misc10Actor* pActor, Misc10Block* pData, s32 side) {
    RECT rect;
    Misc10SpriteHeader* pHeader;
    Misc10ActionSlot* pActions;
    u8* pObj;
    u8* pBuf;
    u8* pSrc;
    u8* pRead;
    s32 col;
    s32 i;
    u8* pDst;

    ((ActorFlagBits*)&pActor->flags)->side = side;
    if (side != 0) {
        BattleSetTpageAndClut(0x380, 0, 0, 0x1FE);
        pActor->pTarget = (u8*)&g_BattleActor1;
    } else {
        BattleSetTpageAndClut(0x3C0, 0, 0, 0x1FF);
        pActor->pTarget = (u8*)&g_BattleActor0;
    }
    BattleRelocateBlockPointers(pData);
    pBuf = (u8*)BattleCreateModelTree((u8*)pData);
    pObj = (u8*)BattleCreateObject();
    pActor->pObject = pObj;
    BattleAppendListEntry(pObj, pBuf);
    pActor->pModelLink = (Misc10ModelNode*)pBuf;
    pActor->pActionRow = &g_BattleFighterActionRows[pActor->typeId];
    pActor->typeFlags = 0;
    switch (pActor->typeId) {
    case 36:
    case 37:
        pActor->typeFlags |= 1;
    case 38:
        pActor->typeFlags |= 2;
        break;
    case 3:
    case 14:
    case 27:
    case 34:
    case 35:
    case 39:
    case 41:
    case 42:
        pActor->typeFlags |= 4;
        break;
    case 13:
        BattleClearTpageAndClut();
        BattleActorCreateRotatedPart(pActor);
        break;
    }
    BattleSetActorSoundTable(pActor);
    pHeader = pData->pHeader;
    pActor->pScript = (u8*)pHeader;
    pActor->pPartTimings = pData->pPartTimings;
    pActions = pData->pActions;
    pActor->pModelScriptOffsets = (s16*)&pHeader[1];
    pActor->pActions = pActions;
    pActor->pVisiblePartIndices = (u8*)(pHeader->visiblePartIndicesOffset + (s32)pHeader);
    pActor->visiblePartCount = pHeader->visiblePartCount;
    pActor->effectColorR = pHeader->effectColorR;
    pActor->effectColorG = pHeader->effectColorG;
    pActor->effectColorB = pHeader->effectColorB;
    pActor->flaggedActionCount = 0;
    pActor->unflaggedActionCount = 0;
    for (i = 0; i < 0xE; i++) {
        if (pActor->pActionRow->slotFlags[i] != 0) {
            if (pActor->pActions[i].flags != 0) {
                pActor->flaggedActionCount++;
            } else {
                pActor->unflaggedActionCount++;
            }
        }
    }
    rect.x = 0;
    rect.y = side + 0x1F6;
    rect.w = 0x100;
    rect.h = 1;
    LoadImage(&rect, (u_long*)pData->pImage);
    rect.x = side * 0x10 + 0x380;
    rect.y = 0x100;
    rect.w = 0xB;
    rect.h = 0x16;
    if (side != 0) {
        LoadImage(&rect, (u_long*)(pData->pImage + 0x200));
    } else {
        pSrc = pData->pImage + 0x200;
        pBuf = (u8*)HeapAlloc(0x1E4, 0);
        pDst = pBuf;
        for (i = 0; i < 0x16; i++) {
            for (col = 0; col < 0x16; col++) {
                *pDst++ = pSrc[0x15 - col];
            }
            pSrc += 0x16;
        }
        LoadImage(&rect, (u_long*)pBuf);
        HeapDelayedFree(pBuf, 1);
    }
    rect.x = 0x3A0;
    rect.y = side * 8 + 0x100;
    rect.w = 0x10;
    rect.h = 8;
    LoadImage(&rect, (u_long*)(pData->pImage + 0x3E4));
}






void BattleUpdateEffectImage(void) {
    if (g_BattleEffectImageActive != NULL && (g_PlayTimeVBlanks & 0x1)) {
        BattleEffectStepFire();
    }
}

void BattleSetBothSidesCom(void) {
    g_BattleControlFlags &= ~BATTLE_CONTROL_FLAG_USER;
    BattleClearScreen(0);
    BattleSetScreenMode(5);
    g_BattleOptionBytes.player2ComControlled = 1;
    g_BattleOptionBytes.player1ComControlled = 1;
    g_BattleMode = 6;
}

void BattleSetBothSidesUser(void) {
    u8 flags = g_BattleControlFlags;

    g_BattleOptionBytes.player2ComControlled = 0;
    g_BattleOptionBytes.player1ComControlled = 0;
    g_BattleControlFlags = flags | BATTLE_CONTROL_FLAG_USER;
}

void BattleLoadSlotEntry(s32 slot, s32 entryId) {
    if (slot != 0) {
        g_BattleSlot1EntryId = entryId;
    } else {
        g_BattleSlot0EntryId = entryId;
    }
    if (g_BattleSlotEntryBuffers[slot] != NULL) {
        HeapFree(g_BattleSlotEntryBuffers[slot]);
        g_BattleSlotEntryBuffers[slot] = NULL;
    }
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_ENTRIES, 1);
    g_BattleSlotEntryBuffers[slot] = BattleLoadArchiveEntry(entryId + 2);
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_ENTRIES, 0);
}

void BattleFreeSlotEntry(s32 slot) {
    ArchiveCdDataSync(0);
    if (g_BattleSlotEntryBuffers[slot] != NULL) {
        HeapFree(g_BattleSlotEntryBuffers[slot]);
        g_BattleSlotEntryBuffers[slot] = NULL;
    }
}

void BattleAllocResourceBuffer(Misc10Resource* pResource, u_int allocFlags) {
    pResource->buffer = (s32)HeapAlloc(ArchiveDecodeAlignedSize(pResource->entryIndex), allocFlags);
}

void BattleReturnToMainLoop(void) {
    SoundRemoveSedsEntry(g_BattleSedsEntryId);
    if (g_BattleAudioManagerEnabled != 0) {
        SoundStopAudioManager(g_BattlingAudioManager);
        SoundDestroyAudioManager(g_BattlingAudioManager);
    }
    BattlePackOptionWord();
    ChangeGameState(1);
    DrawSync(0);
    Vsync(2);
    g_BattleTransitionFlag = 1;
    MainLoop(0);
}

s32 BattleCheckModeOver(void) {
    s32 result = 0;

    if (g_BattleScreenMode == 5 || g_BattleScreenMode == 7) {
        result = 1;
    } else if (g_BattleScreenMode == 1 && g_BattleMode == 4 && g_BattleTransitionFlag == 0) {
        result = 1;
    }
    return result;
}



s32 BattleMain(void) {
    void* pScene;
    Misc10ArchiveHeader* pArchive;
    Misc10Resource* pRes;
    u8* pBuf;
    u8* pAudioBlock;
    s32 state;
    s32 idleTimer;
    s32 holdFrames;
    u8 count;

    g_BattleDebugFlags = 0;
    g_BattleControlFlags |= BATTLE_CONTROL_FLAG_USER;
    g_BattleGridCells = HeapAlloc(BATTLE_GRID_CELLS_SIZE, 0);
    pScene = BattleCreateLightGroup(BattleCreateOrderingTablePair(BATTLE_ORDERING_TABLE_SIZE));
    ModelPartResolvePointers(g_BattleRotatedPartModel);
    pRes = g_BattleLoadResources;
    BattleAllocResourceBuffer(&pRes[0], 0);
    BattleAllocResourceBuffer(&pRes[1], 0);
    BattleAllocResourceBuffer(&pRes[2], 1);
    BattleAllocResourceBuffer(&pRes[3], 1);
    BattleAllocResourceBuffer(&pRes[4], 1);
    ArchiveStartStreamQueue(pRes, 0, 0);
    g_BattleSedsEntryId = g_BattleLoadResources[1].buffer;
    pAudioBlock = (u8*)g_BattleLoadResources[0].buffer;
    BattleSetScreenResolution(0x140, 0xDA);
    BattleClearLineSlots();
    ModelSetEnvMapUvTransform(1, 1, 0x40, 0x40);
    g_BattleEffectImageActive = NULL;
    ControllerSetFrameCallback(BattleUpdateEffectImage);
    FontLoadClut(0x7FFF, 0x8000);
    SystemTransferPaletteToVRAM(0x140, 0xFF);
    BattleInitTextLists();
    BattleInitOptionDefaults();
    BattleEffectClearResourcePointers();
    g_BattleSlotEntryBuffer1 = NULL;
    g_BattleSlotEntryBuffers[0] = NULL;
    g_BattleActor0Node = NULL;
    g_BattleActor1Node = NULL;
    BattleFreeScreenBuffer(1);
    ArchiveCdDataSync(0);
    SoundAddSedsEntry(g_BattleSedsEntryId);
    if (g_BattleAudioManagerEnabled == 0) {
        goto sharedAudioManager;
    }
    g_BattlingAudioManager = SoundCreateAudioManagerOnHeap(pAudioBlock);
    SoundPlayAudioManager(g_BattlingAudioManager, 0x7F, 0);
    goto audioManagerReady;

screenRelease:
    g_C1ButtonStateNewlyPressed = 0;
    g_C1ButtonStatePressRepeat = 0;
    BattleSetBothSidesUser();
    g_BattleFrameWaitCount = 0;
    BattleSetScreenTileBlack();
    BattleYieldTask();
    goto reinit;

sharedAudioManager:
    g_BattlingAudioManager = g_SoundAudioManager;

audioManagerReady:
    LZSSDecompress((void*)g_BattleLoadResources[3].buffer, g_BattleGridCells);
    HeapFree((void*)g_BattleLoadResources[3].buffer);
    BattleInitDrawResources();
    pArchive = LZSSHeapDecompress((void*)g_BattleLoadResources[2].buffer, 0);
    HeapFree((void*)g_BattleLoadResources[2].buffer);
    ResolveArchiveEntryPointers(pArchive);
    g_BattleMessageStringTable = pArchive->pMessageStrings;
    g_BattleFighterActionRows = pArchive->pActionRows;
    BattleBuildFighterList(g_BattleTransitionFlag == 1);
    pArchive = LZSSHeapDecompress((void*)g_BattleLoadResources[4].buffer, 1);
    HeapFree((void*)g_BattleLoadResources[4].buffer);
    ResolveArchiveEntryPointers(pArchive);
    BattleInitViewOriginRing((u8*)pArchive);
    BattleEffectInitTextures(pArchive);
    BattleLoadTextTimImages(pArchive);
    BattlingLoadTextureArchive(pArchive);
    BattleInitHudQuads((Misc10TextureArchive*)pArchive);
    BattleLoadTextureTimAndPrims((u8*)pArchive);
    HeapFree(pArchive);
    BattleInitSpriteRectTable();
    BattleInitMessageWindow();
    BattleYieldTask();
    g_BattleMultiplyNodeMatrices = 0;

reinit:
    HeapFreeAllDelayedBlocks();
    idleTimer = BATTLE_IDLE_TIMEOUT;
    BattleFreeNodeTree(g_BattleActor1Node);
    BattleFreeNodeTree(g_BattleActor0Node);
    HeapFreeAllDelayedBlocks();
    BattleInitTextWindow();
    g_BattleEffectFrameTimer = 0xFF;
    g_BattleEffectImageActive = NULL;
    BattleEffectInitResources();
    BattleResetState();
    SystemStringReset(g_BattleMessageWindow);
    g_BattleScreenMode = -1;
    g_BattleIsEventBattle = 0;
    g_BattleStageLightIndex = 0;
    if (g_BattleTransitionFlag == 1) {
        g_BattleFrameWaitCount = 0;
        state = 0;
        goto runLoop;
    }
    state = 2;
    if (g_BattleTransitionFlag == state) {
        g_BattleIsEventBattle = 1;
        g_BattleRubberBandEnabled = 0;
    }
    g_BattleOptionBytes.difficultyLevel = g_BattleRequestedDifficultyLevel;
    g_BattleOptionBytes.matchCount = g_BattleRequestedMatchCount;
    g_BattleTransitionFlag = 0;
    BattleFreeSpriteArchive();
    g_BattleStartEntry0 = g_BattlingRequestedStartEntry0;
    g_BattleStartEntry1 = g_BattlingRequestedStartEntry1;
    g_BattleOptionBytes.player1ComControlled = 0;
    switch (g_BattleRequestedMode) {
    case 0:
        g_BattleOptionBytes.player2ComControlled = 1;
        BattleSetScreenMode(1);
        g_BattleMode = 1;
        BattleLoadSelectionTextures(g_BattleStartEntry0, g_BattleStartEntry1);
        if (g_BattleStartEntry1 == 5) {
            g_BattleStageLightIndex = 1;
        }
        break;
    case 1:
        g_BattleOptionBytes.player2ComControlled = 1;
        BattleSetScreenMode(1);
        g_BattleMode = 4;
        break;
    case 2:
        g_BattleOptionBytes.player2ComControlled = 0;
        BattleSetScreenMode(7);
        g_BattleMode = 5;
        BattleInitTutorialMessage();
        break;
    }
    BattleLoadSlotEntry(0, g_BattleStartEntry0);
    state = 1;
    BattleLoadSlotEntry(1, g_BattleStartEntry1);
    g_BattleStateAdvanceRequested = 0;
    g_BattleFrameWaitCount = 2;

runLoop:
    if (BattleCheckModeOver()) {
        ArchiveCdDataSync(0);
        state = 10;
    }
    while (state != 10) {
        if ((g_C1ButtonState & ~1) != 0 || (g_C2ButtonState & ~1) != 0) {
            idleTimer = BATTLE_IDLE_TIMEOUT;
        }
        if ((g_C1ButtonState & 1) != 0 && BattleIsDefaultTextList() != 0) {
            holdFrames++;
            if (holdFrames == BATTLE_IDLE_HOLD_COUNT) {
                idleTimer = 0;
            }
        } else {
            holdFrames = 0;
        }
        if (idleTimer != 0) {
            idleTimer--;
        } else if (g_BattleEffectFrameTimer != 0) {
            BattleReloadSlotEntries();
            g_BattleEffectFrameTimer = 0;
            ArchiveCdDataSync(0);
            BattleSetBothSidesCom();
            goto done;
        }
        BattleClearLightGroupOrderingTable(pScene);
        switch (state) {
        case 0:
            BattleUpdateTextWindow();
            if (g_BattleStateAdvanceRequested != 0) {
                g_BattleFrameWaitCount = 2;
                state = 1;
            }
            if ((g_BattleFrameCounter & 1) != 0) {
                BattleEffectStepFire();
            }
            break;
        case 1:
            ControllerMergeStates();
            if (BattleCheckModeOver() == 0) {
                BattleEffectStepFire();
                BattleDrawFighterSelection(g_BattleRootOrderingTable, 0);
            }
            if (ArchiveCdDataSync(1) == 0) {
                state = 10;
            }
            break;
        }
        BattleQueueActorPrims((Misc10Actor*)pScene);
        BattleYieldTask();
    }

done:
    g_BattleFrameWaitCount = 0;
    if (BattleCheckModeOver()) {
        g_BattleEffectFrameTimer = 0;
        g_BattleEffectImageActive = NULL;
        BattleEffectFreeResources();
        BattleFreeSpriteArchive();
    }
    pBuf = LZSSHeapDecompress(g_BattleSlotEntryBuffers[0], 0);
    HeapFree(g_BattleSlotEntryBuffers[0]);
    g_BattleSlotEntryBuffers[0] = pBuf;
    BattleDrawEffectFrame();
    pBuf = LZSSHeapDecompress(g_BattleSlotEntryBuffer1, 0);
    HeapFree(g_BattleSlotEntryBuffer1);
    g_BattleSlotEntryBuffer1 = pBuf;
    BattleDrawEffectFrame();
    BattleInitActor(&g_BattleActor1, (Misc10Block*)g_BattleSlotEntryBuffers[0], 0);
    BattleDrawEffectFrame();
    BattleInitActor(&g_BattleActor0, (Misc10Block*)g_BattleSlotEntryBuffer1, 1);
    BattleDrawEffectFrame();
    BattleEffectUploadClut(&g_BattleActor1.effectColorR, &g_BattleActor0.effectColorR);
    BattleSetScreenTileGrey();
    if (g_BattleEffectFrameTimer != 0) {
        g_BattleEffectImageActive = (u8*)1;
        SoundSetAudioManagerTempoScaleWithFade(g_BattlingAudioManager, 0x158, 0);
        g_BattleMotionSpeedScale = 0x200;
    }
    g_BattleResultSide = 2;

newRound:
    BattleResetForNextRound();
    g_BattleActor1.position.x = 0x3E80;
    g_BattleActor1PosY = 0;
    g_BattleActor1PosZ = 0x3F80;
    g_BattleActor0.position.x = 0x4080;
    g_BattleActor0PosY = 0;
    g_BattleActor0PosZ = 0x3F80;
    for (;;) {
        FontSetColor(0, 0xFF, 0);
        g_BattleFrameWaitCount = 2;
        g_BattleFloorOutlineArc = 0;
        g_BattleSavedScreenMode = g_BattleScreenMode;
        BattleUpdateEffectTimer();
        SystemStringUpdateAndDraw(g_BattleMessageWindow, g_BattleRootOrderingTable, g_BattleDrawBufferIndex);
        switch (g_BattleSavedScreenMode) {
        case 1:
            BattleUpdateFight(&g_BattleActor1, &g_BattleActor0);
            SetGeomScreen(0xC0);
            if (g_BattleScreenMode == 1) {
                BattleOrbitCameraAroundCombatants(&g_BattleActor1, &g_BattleActor0);
            }
            BattleRenderCameraFrame(pScene);
            break;
        case 6:
            BattleUpdateWinnerStatsScreen(pScene);
            break;
        case 7:
            BattleUpdateTutorialScreen();
            SetGeomScreen(0xC0);
            BattleRenderCameraFrame(pScene);
            if (g_BattleScreenMode == 3) {
                g_BattleFrameWaitCount = 0;
                BattleYieldTask();
                goto case3;
            }
            break;
        case 4:
            SetGeomScreen(0x800);
            BattleUpdateReplay(&g_BattleActor1, &g_BattleActor0);
            if (g_BattleScreenMode != 8) {
                BattleUpdateSpinCamera(1);
                g_BattleFloorOutlineArc = 1;
            }
            BattleRenderCameraFrame(pScene);
            break;
        case 8:
            SetGeomScreen(0x200);
            BattleUpdateResultScreen(&g_BattleActor1, &g_BattleActor0);
            BattleRenderCameraFrame(pScene);
            break;
        case 0:
            BattleUpdateTextWindow();
            BattleClearAndQueueActorPrims(pScene);
            g_BattleFrameWaitCount = 0;
            break;
        case 5:
            ControllerMergeStates();
            if (g_C1ButtonStateNewlyPressed != 0) {
                goto screenRelease;
            }
            BattleUpdateFight(&g_BattleActor1, &g_BattleActor0);
            SetGeomScreen(0xC0);
            BattleOrbitCameraAroundCombatants(&g_BattleActor1, &g_BattleActor0);
            BattleRenderLightGroupFrame(pScene);
            break;
        case3:
        case 3:
            if (g_BattleTransitionFlag == 0) {
                BattleReturnToMainLoop();
            }
            BattleSetScreenTileBlack();
            goto reinit;
        case 2:
            count = g_BattleOptionBytes.matchCount;
            if (count == 0) {
                goto romMatchOver;
            }
            if (g_BattleCombatant1DownCount == count) {
                count = g_BattleOptionBytes.player1ComControlled;
            } else if (g_BattleCombatant0DownCount == count) {
                count = g_BattleOptionBytes.player2ComControlled;
            } else {
                goto romMatchOver;
            }
            if (count != 0) {
                goto case3;
            }
            BattleSetScreenMode(6);
            break;
        romMatchOver:
            BattleSetScreenMode(1);
            goto newRound;
        }
        FontSetPositionsByOffsetClamped(0x9E, 0);
        FontSetColor(0xFF, 0xFF, 0);
        BattleYieldTask();
    }

}







void BattleCopyVertexOffsetAdd(u16* pSrc, u16* pDst) {
    pDst[0] = pSrc[0] + 0x18;
    pDst[1] = pSrc[1] + 0x6;
    pDst[0] += 0x4F;
}

void BattleCopyVertexOffsetFlip(u16* pSrc, u16* pDst) {
    pDst[0] = 0x8B - pSrc[0];
    pDst[1] = 0x20 - pSrc[1];
    pDst[0] += 0x4F;
}

void BattleSetVertexXForFlipped(s32 isFlipped, s16* pDst, s32 value) {
    if (isFlipped != 0) {
        *pDst = 0xDA - value;
    } else {
        *pDst = 0x67 + value;
    }
}

void BattleSetVertexYForFlipped(s32 isFlipped, s16* pDst, s32 value) {
    if (isFlipped != 0) {
        *pDst = 0x20 - value;
    } else {
        *pDst = 0x6 + value;
    }
}

// Packet word store, as include/system/font.h's setXY0Fast / setUV0Fast family.
#define Misc10SetXY0(p, _x0, _y0) *(s32*)&(p)->x0 = (_x0) | ((_y0) << 0x10)
#define Misc10SetXY1(p, _x1, _y1) *(s32*)&(p)->x1 = (_x1) | ((_y1) << 0x10)
#define Misc10SetXY2(p, _x2, _y2) *(s32*)&(p)->x2 = (_x2) | ((_y2) << 0x10)
#define Misc10SetXY3(p, _x3, _y3) *(s32*)&(p)->x3 = (_x3) | ((_y3) << 0x10)
#define Misc10SetUV0(p, _u0, _v0) *(u16*)&(p)->u0 = (_u0) | ((_v0) << 0x8)
#define Misc10SetRGBC(p, _r0, _g0, _b0, _code) \
    *(s32*)&(p)->r0 = (_r0) | ((_g0) << 0x8) | ((_b0) << 0x10) | ((_code) << 0x18)

// The two 0x310-byte gauge draw environments that src/battling/main/misc11.c's
// BattleInitDrawEnvPair fills through BattleInitGaugeEnv and then swaps between. Every
// entry is a GPU packet template: the DMA word count in tag byte 3, the colour and
// primitive code word, then the vertex pairs the offset table g_BattleGaugeVertexOffsets fills in.
typedef struct {
    /* 0x00 */ u8 pad00[0x3];
    /* 0x03 */ u8 len;
    /* 0x04 */ u8 r0, g0, b0, code;
    /* 0x08 */ u16 x0, y0;
    /* 0x0C */ u16 x1, y1;
    /* 0x10 */ u16 x2, y2;
    /* 0x14 */ u16 x3, y3;
} Misc10Quad; // Size: 0x18

// A gauge segment: the same packet with three vertex pairs.
typedef struct {
    /* 0x00 */ u8 pad00[0x3];
    /* 0x03 */ u8 len;
    /* 0x04 */ u8 r0, g0, b0, code;
    /* 0x08 */ u16 x0, y0;
    /* 0x0C */ u16 x1, y1;
    /* 0x10 */ u16 x2, y2;
} Misc10Triangle; // Size: 0x14

// A background quad followed by the dummy word setLineF4 stamps: the init code
// gives each one len 6 and code 0x4C (a four-point line), then MargePrim joins
// them in pairs.
typedef struct {
    /* 0x00 */ Misc10Quad quad;
    /* 0x18 */ u32 pad;
} Misc10BackgroundQuad; // Size: 0x1C

typedef struct {
    /* 0x000 */ DR_TPAGE tpage[2];
    /* 0x010 */ Misc10BackgroundQuad background[4];
    /* 0x080 */ Misc10Quad barPrim[6];
    /* 0x110 */ DR_TPAGE barTpage;
    /* 0x118 */ Misc10Quad barFront[6];
    /* 0x1A8 */ Misc10Quad barBack[6];
    /* 0x238 */ Misc10Triangle gauge[3];
    /* 0x274 */ Misc10Triangle gaugeMirror[3];
    /* 0x2B0 */ Misc10Quad meter[4];
} Misc10GaugeEnv; // Size: 0x310

// The vertex offsets the packets above are filled from: eight halfword pairs.
extern u16 g_BattleGaugeVertexOffsets[];

void BattleInitGaugeEnv(Misc10GaugeEnv* pEnv) {
    s32 i;

    SetDrawTPage(&pEnv->tpage[0], 0, 1, (u16)GetTPage(0, 2, 0, 0));
    SetDrawTPage(&pEnv->tpage[1], 0, 0, (u16)GetTPage(0, 1, 0, 0));

    pEnv->background[0].quad.len = 6;
    Misc10SetRGBC(&pEnv->background[0].quad, 0, 0, 0, 0x4C);
    pEnv->background[0].pad = 0x55555555;
    pEnv->background[1].quad.len = 6;
    Misc10SetRGBC(&pEnv->background[1].quad, 0, 0, 0, 0x4C);
    pEnv->background[1].pad = 0x55555555;
    pEnv->background[2].quad.len = 6;
    Misc10SetRGBC(&pEnv->background[2].quad, 0, 0, 0, 0x4C);
    pEnv->background[2].pad = 0x55555555;
    pEnv->background[3].quad.len = 6;
    Misc10SetRGBC(&pEnv->background[3].quad, 0, 0, 0, 0x4C);
    pEnv->background[3].pad = 0x55555555;

    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0], &pEnv->background[0].quad.x0);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[2], &pEnv->background[0].quad.x1);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[4], &pEnv->background[0].quad.x2);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[6], &pEnv->background[0].quad.x3);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[6], &pEnv->background[1].quad.x0);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[8], &pEnv->background[1].quad.x1);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xA], &pEnv->background[1].quad.x2);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0], &pEnv->background[1].quad.x3);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0], &pEnv->background[2].quad.x0);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[2], &pEnv->background[2].quad.x1);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[4], &pEnv->background[2].quad.x2);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[6], &pEnv->background[2].quad.x3);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[6], &pEnv->background[3].quad.x0);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[8], &pEnv->background[3].quad.x1);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xA], &pEnv->background[3].quad.x2);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0], &pEnv->background[3].quad.x3);

    MargePrim(&pEnv->background[0], &pEnv->background[1]);
    MargePrim(&pEnv->background[2], &pEnv->background[3]);

    pEnv->background[0].quad.x0 = 0x1D;
    pEnv->background[2].quad.x0 = 0x121;

    pEnv->barPrim[0].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[0], 0xFF, 0, 0, 0x28);
    pEnv->barPrim[1].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[1], 0xFF, 0, 0, 0x28);
    pEnv->barPrim[2].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[2], 0xFF, 0, 0, 0x28);
    pEnv->barPrim[3].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[3], 0xFF, 0, 0, 0x28);
    pEnv->barPrim[4].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[4], 0xFF, 0, 0, 0x28);
    pEnv->barPrim[5].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[5], 0xFF, 0, 0, 0x28);

    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0], &pEnv->barPrim[0].x0);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xE], &pEnv->barPrim[0].x1);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xA], &pEnv->barPrim[0].x2);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[8], &pEnv->barPrim[0].x3);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xE], &pEnv->barPrim[1].x0);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xC], &pEnv->barPrim[1].x1);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[8], &pEnv->barPrim[1].x2);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[6], &pEnv->barPrim[1].x3);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xC], &pEnv->barPrim[2].x0);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[2], &pEnv->barPrim[2].x1);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[6], &pEnv->barPrim[2].x2);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[4], &pEnv->barPrim[2].x3);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0], &pEnv->barPrim[3].x0);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xE], &pEnv->barPrim[3].x1);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xA], &pEnv->barPrim[3].x2);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[8], &pEnv->barPrim[3].x3);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xE], &pEnv->barPrim[4].x0);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xC], &pEnv->barPrim[4].x1);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[8], &pEnv->barPrim[4].x2);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[6], &pEnv->barPrim[4].x3);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xC], &pEnv->barPrim[5].x0);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[2], &pEnv->barPrim[5].x1);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[6], &pEnv->barPrim[5].x2);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[4], &pEnv->barPrim[5].x3);

    SetDrawTPage(&pEnv->barTpage, 0, 1, (u16)GetTPage(0, 1, 0, 0));
    BattleCopyWords(&pEnv->barFront[0], &pEnv->barPrim[0], 0x90);
    BattleCopyWords(&pEnv->barBack[0], &pEnv->barPrim[0], 0x90);

    for (i = 0; i < 6; i++) {
        pEnv->barFront[i].len = 5;
        Misc10SetRGBC(&pEnv->barFront[i], 0x60, 0x60, 0x80, 0x28);
    }
    for (i = 0; i < 6; i++) {
        pEnv->barBack[i].len = 5;
        Misc10SetRGBC(&pEnv->barBack[i], 0xFF, 0, 0, 0x28);
    }

    Misc10SetXY0(&pEnv->gauge[0], 0x14, 0x20);
    Misc10SetXY1(&pEnv->gauge[0], 0x1C, 0x20);
    Misc10SetXY2(&pEnv->gauge[0], 0x1C, 0x28);
    Misc10SetXY0(&pEnv->gauge[1], 0x13, 0x20);
    Misc10SetXY1(&pEnv->gauge[1], 0x13, 0x29);
    Misc10SetXY2(&pEnv->gauge[1], 0x1B, 0x29);
    Misc10SetXY0(&pEnv->gauge[2], 0x13, 0x32);
    Misc10SetXY1(&pEnv->gauge[2], 0x13, 0x2A);
    Misc10SetXY2(&pEnv->gauge[2], 0x1B, 0x2A);

    // Six iterations: retail's own loop writes three mirrored segments past the
    // end of the array, into the empty meter slots below it.
    for (i = 0; i < 6; i++) {
        pEnv->gaugeMirror[i].y0 = pEnv->gauge[i].y0;
        pEnv->gauge[i].len = 4;
        Misc10SetRGBC(&pEnv->gauge[i], 0, 0xFF, 0, 0x20);
        pEnv->gaugeMirror[i].len = 4;
        Misc10SetRGBC(&pEnv->gaugeMirror[i], 0, 0xFF, 0, 0x20);
        pEnv->gaugeMirror[i].y1 = pEnv->gauge[i].y1;
        pEnv->gaugeMirror[i].y2 = pEnv->gauge[i].y2;
        pEnv->gaugeMirror[i].x0 = 0x140 - pEnv->gauge[i].x0;
        pEnv->gaugeMirror[i].x1 = 0x140 - pEnv->gauge[i].x1;
        pEnv->gaugeMirror[i].x2 = 0x140 - pEnv->gauge[i].x2;
    }

    Misc10SetRGBC(&pEnv->meter[0], 0, 0, 0, 0x28);
    Misc10SetRGBC(&pEnv->meter[1], 0, 0, 0, 0x28);
    pEnv->meter[0].len = 5;
    pEnv->meter[1].len = 5;
    pEnv->meter[2].len = 5;
    pEnv->meter[0].x1 = 0x63;
    pEnv->meter[0].x3 = 0x5E;
    pEnv->meter[0].y0 = pEnv->meter[0].y1 = 9;
    pEnv->meter[0].y2 = pEnv->meter[0].y3 = 0x14;
    pEnv->meter[0].x0 = pEnv->meter[0].x2 = 0x1E;
    pEnv->meter[1].x0 = pEnv->meter[1].x2 = 0x122;
    pEnv->meter[1].x1 = 0xE3;
    pEnv->meter[1].x3 = 0xDE;
    pEnv->meter[1].y0 = pEnv->meter[1].y1 = 0x13;
    pEnv->meter[1].y2 = pEnv->meter[1].y3 = 0x1E;
    pEnv->gaugeMirror[1].y0--;
    pEnv->gaugeMirror[1].x2--;
    Misc10SetRGBC(&pEnv->meter[2], 0xFF, 0, 0, 0x28);
    Misc10SetXY0(&pEnv->meter[2], 6, 0x32);
    Misc10SetXY1(&pEnv->meter[2], 0xA, 0x36);
    Misc10SetXY2(&pEnv->meter[2], 6, 0x4C);
    Misc10SetXY3(&pEnv->meter[2], 0xA, 0x48);
    pEnv->meter[3].len = 5;
    Misc10SetRGBC(&pEnv->meter[3], 0xFF, 0, 0, 0x28);
    Misc10SetXY0(&pEnv->meter[3], 0x13A, 0x32);
    Misc10SetXY1(&pEnv->meter[3], 0x136, 0x36);
    Misc10SetXY2(&pEnv->meter[3], 0x13A, 0x4C);
    Misc10SetXY3(&pEnv->meter[3], 0x136, 0x48);
}











void BattleBuildTexturedQuad(Misc10TimRects* pTim, s32 x, s32 y, POLY_FT4* pPoly, s32 texDepth) {
    s32 texelsPerWord;
    s32 right;

    switch (texDepth) {
    case BATTLE_TEX_DEPTH_4BIT:
        texelsPerWord = 4;
        break;
    case BATTLE_TEX_DEPTH_8BIT:
        texelsPerWord = 2;
        break;
    case BATTLE_TEX_DEPTH_16BIT:
        texelsPerWord = 1;
        break;
    }

    setlen(pPoly, 9);
    pPoly->code = 0x2D;
    pPoly->clut = GetClut(pTim->crect->x, pTim->crect->y);
    pPoly->tpage = GetTPage(texDepth, 0, pTim->prect->x, pTim->prect->y);
    pPoly->x0 = pPoly->x2 = x;
    right = x + pTim->prect->w * texelsPerWord;
    if (texelsPerWord == 2) {
        pPoly->x3 = right + 1;
    } else {
        pPoly->x3 = right;
    }
    pPoly->y0 = pPoly->y1 = y;
    pPoly->x1 = pPoly->x3 = pPoly->x3;
    pPoly->y2 = pPoly->y3 = y + pTim->prect->h;
    pPoly->u0 = pPoly->u2 = pTim->prect->x * texelsPerWord;
    pPoly->u1 = pPoly->u3 = (pTim->prect->x + pTim->prect->w) * texelsPerWord;
    pPoly->v0 = pPoly->v1 = pTim->prect->y;
    pPoly->v2 = pPoly->v3 = pTim->prect->y + pTim->prect->h;
    pPoly[1] = pPoly[0];
}


void BattleBuildFlippedTexturedQuad(Misc10TimRects* pTim, s32 x, s32 y, POLY_FT4* pPoly, s32 texDepth) {
    s32 texelsPerWord;

    switch (texDepth) {
    case BATTLE_TEX_DEPTH_4BIT:
        texelsPerWord = 4;
        break;
    case BATTLE_TEX_DEPTH_8BIT:
        texelsPerWord = 2;
        break;
    case BATTLE_TEX_DEPTH_16BIT:
        texelsPerWord = 1;
        break;
    }

    setlen(pPoly, 9);
    pPoly->code = 0x2D;
    pPoly->clut = GetClut(pTim->crect->x, pTim->crect->y);
    pPoly->tpage = GetTPage(texDepth, 0, pTim->prect->x, pTim->prect->y);
    pPoly->x0 = pPoly->x2 = x + pTim->prect->w * texelsPerWord;
    pPoly->x1 = pPoly->x3 = x;
    pPoly->u0 = pPoly->u2 = pTim->prect->x * texelsPerWord - 1;
    pPoly->u1 = pPoly->u3 = (pTim->prect->x + pTim->prect->w) * texelsPerWord - 1;
    pPoly->y0 = pPoly->y1 = y;
    pPoly->y2 = pPoly->y3 = y + pTim->prect->h;
    pPoly->v0 = pPoly->v1 = pTim->prect->y;
    pPoly->v2 = pPoly->v3 = pTim->prect->y + pTim->prect->h;
    pPoly[1] = pPoly[0];
}

extern POLY_FT4 g_BattleHudQuads[16];
extern DR_TPAGE g_BattleHudTpagePrims[4];
extern u8 g_BattleHudClut[];
extern u8 g_BattleBarTexV;
extern u8 g_BattleMirroredBarTexV;

void BattleInitHudQuads(Misc10TextureArchive* pArchive) {
    TIM_IMAGE tim;
    RECT rect;
    s16* pClut;
    POLY_FT4* pPoly;

    OpenTIM(pArchive->pHudTim[0]);
    ReadTIM(&tim);
    pClut = (s16*)tim.caddr;
    pClut[0] = 0;
    pClut[1] = -0x8000;
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    BattleBuildTexturedQuad((Misc10TimRects*)&tim, 6, 7, &g_BattleHudQuads[0], 0);
    BattleBuildFlippedTexturedQuad((Misc10TimRects*)&tim, 0x13A - tim.prect->w * 4, 7, &g_BattleHudQuads[2], 0);
    SetDrawTPage(&g_BattleHudTpagePrims[0], 0, 1, GetTPage(1, 0, 0x380, 0x100));
    g_BattleHudTpagePrims[1] = g_BattleHudTpagePrims[0];
    SetDrawTPage(&g_BattleHudTpagePrims[2], 0, 1, GetTPage(0, 0, 0x380, 0x100));
    g_BattleHudTpagePrims[3] = g_BattleHudTpagePrims[2];


    // The 0x65 packets are Psy-Q SPRTs in POLY_FT4-sized slots, hence the word at xy1 (w, h).
    pPoly = &g_BattleHudQuads[4];
    setlen(pPoly, 4);
    pPoly->code = 0x65;
    Misc10SetXY0(pPoly, 7, 9);
    Misc10SetUV0(pPoly, 0, 0);
    Misc10SetXY1(pPoly, 0x16, 0x16);
    pPoly->clut = GetClut(0, 0x1F6);
    g_BattleHudQuads[6] = g_BattleHudQuads[5] = *pPoly;
    pPoly = &g_BattleHudQuads[6];
    pPoly->x0 = 0x123;
    pPoly->u0 = 0x20;
    pPoly->clut = GetClut(0, 0x1F7);
    g_BattleHudQuads[7] = *pPoly;

    OpenTIM(pArchive->pHudTim[1]);
    ReadTIM(&tim);
    LoadImage(tim.prect, tim.paddr);
    BattleBuildTexturedQuad((Misc10TimRects*)&tim, 6, 0x20, &g_BattleHudQuads[12], 0);
    BattleBuildFlippedTexturedQuad((Misc10TimRects*)&tim, 0x13A - tim.prect->w * 4, 0x20, &g_BattleHudQuads[14], 0);
    pPoly = &g_BattleHudQuads[8];
    setlen(&g_BattleHudQuads[12], 9);
    Misc10SetRGBC(&g_BattleHudQuads[12], 0x80, 0, 0, 0x2C);
    setlen(&g_BattleHudQuads[13], 9);
    Misc10SetRGBC(&g_BattleHudQuads[13], 0x80, 0, 0, 0x2C);
    setlen(&g_BattleHudQuads[14], 9);
    Misc10SetRGBC(&g_BattleHudQuads[14], 0x80, 0, 0, 0x2C);
    setlen(&g_BattleHudQuads[15], 9);
    Misc10SetRGBC(&g_BattleHudQuads[15], 0x80, 0, 0, 0x2C);
    setlen(pPoly, 4);
    pPoly->code = 0x65;
    Misc10SetXY1(pPoly, 0x40, 8);
    Misc10SetUV0(pPoly, 0x80, 0);
    g_BattleBarTexV = g_BattleHudQuads[12].v0;
    g_BattleMirroredBarTexV = g_BattleHudQuads[14].v0;
    g_BattleHudQuads[12].clut = g_BattleHudQuads[13].clut = g_BattleHudQuads[0].clut;
    g_BattleHudQuads[14].clut = g_BattleHudQuads[15].clut = g_BattleHudQuads[0].clut;
    pPoly->clut = GetClut(0x3A0, 0x110);
    Misc10SetXY0(pPoly, 0x1E, 0xB);
    g_BattleHudQuads[10] = *pPoly;
    pPoly = &g_BattleHudQuads[10];
    Misc10SetUV0(pPoly, 0x80, 8);
    Misc10SetXY0(pPoly, 0xE3, 0x15);
    g_BattleHudQuads[9] = g_BattleHudQuads[8];
    g_BattleHudQuads[11] = g_BattleHudQuads[10];

    setRECT(&rect, 0x3A0, 0x110, 0x10, 1);
    LoadImage(&rect, (u_long*)g_BattleHudClut);
}














void BattleAddSharedPrim(void) {
    AddPrim(g_BattleRootOrderingTable, &g_BattleSharedPrimBuffer[g_BattleDrawBufferIndex]);
}

void BattleQueueGaugeBarPrims(u8* pOt, POLY_F4* pBase, s32 value, s32 isFlipped) {
    s16* pTaper;
    s32 edge;

    if (value >= BATTLE_GAUGE_BAR_SEGMENT1_END) {
        BattleSetVertexXForFlipped(isFlipped, &pBase[0].x1, BATTLE_GAUGE_BAR_SEGMENT1_END);
        BattleSetVertexXForFlipped(isFlipped, &pBase[0].x3, BATTLE_GAUGE_BAR_SEGMENT1_END - BATTLE_GAUGE_BAR_SEGMENT1_TAPER);
        AddPrim(pOt, pBase);
    } else {
        BattleSetVertexXForFlipped(isFlipped, &pBase[0].x1, value);
        BattleSetVertexXForFlipped(isFlipped, &pBase[0].x3, value - BATTLE_GAUGE_BAR_SEGMENT1_TAPER);
        AddPrim(pOt, pBase);
        return;
    }
    if (value >= BATTLE_GAUGE_BAR_SEGMENT2_END) {
        BattleSetVertexXForFlipped(isFlipped, &pBase[1].x1, BATTLE_GAUGE_BAR_SEGMENT2_END);
        BattleSetVertexXForFlipped(isFlipped, &pBase[1].x3, 0x40);
        BattleSetVertexYForFlipped(isFlipped, &pBase[1].y3, 0x10);
        AddPrim(pOt, &pBase[1]);
    } else {
        BattleSetVertexXForFlipped(isFlipped, &pBase[1].x1, value);
        pTaper = &pBase[1].x3;
        edge = value - BATTLE_GAUGE_BAR_SEGMENT1_TAPER;
        BattleSetVertexXForFlipped(isFlipped, pTaper, edge - (value - BATTLE_GAUGE_BAR_SEGMENT1_END) / 4);
        BattleSetVertexYForFlipped(isFlipped, &pBase[1].y3, (value - BATTLE_GAUGE_BAR_SEGMENT1_END) / 2 + 8);
        AddPrim(pOt, &pBase[1]);
        return;
    }
    BattleSetVertexXForFlipped(isFlipped, &pBase[2].x1, value);
    BattleSetVertexXForFlipped(isFlipped, &pBase[2].x3, value - BATTLE_GAUGE_BAR_SEGMENT3_TAPER);
    AddPrim(pOt, &pBase[2]);
}

s32 BattleSetGaugeBarPrimColor(s32 actor, POLY_F4* pPrim) {
    u32 color;

    if (BattleCheckActorBelowBreakThreshold(actor, 0) != 0) {
        return 0;
    }
    if (BattleCheckActorBelowBreakThreshold(actor, 1) != 0) {
        color = BATTLE_GAUGE_METER_COLOR_WHITE;
        setlen(pPrim, 5);
    } else {
        color = BATTLE_GAUGE_METER_COLOR_RED;
        setlen(pPrim, 5);
    }
    *(u32*)&pPrim->r0 = color;
    return 1;
}
