#ifndef _XENO_BATTLE_ACTOR_H
#define _XENO_BATTLE_ACTOR_H

// An mp value is worth this much hp when it is turned into damage (BattleRollFormulaDamage), and an
// item's mp power is multiplied by it.
#define BATTLE_MP_SCALE 10
// A row's action power is a rate in units of 1/BATTLE_ACTION_POWER_FULL of full power.
#define BATTLE_ACTION_POWER_FULL 20
// Clamp for a slot's agility once equipment bonuses have been added; the stat's cap.
#define BATTLE_AGILITY_MAX 16
// accessoryEffectFlags5 bit that doubles every condition timer the slot starts.
#define BATTLE_ACCESSORY_TIMER_DOUBLE_FLAG 0x40
// The accessoryEffectFlags5 bit that makes an action's amount be halved instead of
// raised by half (BattleResolveGearSlotActionState).
#define BATTLE_ACCESSORY_AMOUNT_HALVE_FLAG 0x80

#include "psyq/libgte.h"
#include "field/actor.h"
#include "main/game.h"
#include "main/action_row.h"
#include "libgear/main.h"

// Shared by the battle units that read the structures below.
// slotStates and slotAmounts hold one entry per battle slot.
#define BATTLE_SLOT_COUNT 12
// The per-slot command codes: the slot's text index maps to the first of its four.
#define BATTLE_SLOT_COMMAND_COUNT 4
// rand() % BATTLE_PERCENT_ROLL_RANGE is the 0..99 percent a chance is rolled against.
#define BATTLE_PERCENT_ROLL_RANGE 100
// The actor slots the u16 slot mask walks one bit apiece (BattleCollectMaskedSlotActors;
// the per-slot byte tables in misc12/misc32 hold this many entries).
#define BATTLE_ACTOR_SLOT_COUNT 11
// byte stride of one slot record, sizeof(BattleSlotPlace)
#define BATTLE_ACTOR_SLOT_STRIDE 0x1C
// activeSlotMask holds one bit per actor slot, low bit first: the low MAX_PARTY_MEMBERS bits are
// the party slots and the bits above them up to bit 10 are the other actors. A row runs for one
// group only, so BattleWidenSlotMaskToGroup narrows the mask within whichever group it touches.
#define BATTLE_PARTY_SLOT_MASK 0x7
#define BATTLE_OTHER_SLOT_MASK 0x7F8
// The condition timer BattleApplyScriptConditionTimer arms instead of the row's power when the
// row's actionFlags has 0x4000, and the one BattleApplyActorConditionTimer always arms.
#define BATTLE_CONDITION_TIMER_FIXED_COUNT 5
// The element bits of an element byte (the row's, the work block's copy of it, and the
// slot's): bit 0x40 above them raises the affinity multiplier from 15 to 18.
#define BATTLE_ELEMENT_MASK 0x3F
// The slotStates byte that means no state at all: what BattleClearAllSlotStates fills.
#define BATTLE_SLOT_STATE_CLEARED 0xFF
// What a slot's slotAmounts entry is (BattleWorkBlock.slotStates), and the same codes in a queued
// command's kinds, which adds the two over-time losses.
#define BATTLE_SLOT_STATE_HP_DAMAGE 0
#define BATTLE_SLOT_STATE_MP_DAMAGE 1
#define BATTLE_SLOT_STATE_HP_HEAL 2
#define BATTLE_SLOT_STATE_MP_HEAL 3
#define BATTLE_SLOT_STATE_MISS 4
#define BATTLE_SLOT_STATE_GUARDED 5
#define BATTLE_SLOT_STATE_COUNTER 7
#define BATTLE_SLOT_STATE_HP_OVER_TIME 8
#define BATTLE_SLOT_STATE_MP_OVER_TIME 9
#define BATTLE_SLOT_STATE_FUEL_LOSS 10
#define BATTLE_SLOT_STATE_FUEL_GAIN 11
// The slotStates entry a slot is left in when its action does not run: the condition roll failed,
// an effect on the target cancelled it, or its amount source has nothing to apply.
#define BATTLE_SLOT_STATE_SKIPPED 6
// A digit table entry that leaves its position blank.
#define BATTLE_VALUE_DIGIT_NONE 0xFF
// The digit positions BattleParseNumberToDigits fills g_BattleValueDigitSpriteIds
// with, and the number BattleBuildGearFuelDigits draws.
#define BATTLE_VALUE_DIGIT_COUNT 4
// The digit positions of the status number BattleDrawAbilityTitle draws: one glyph
// per entry of g_BattleValueDigits, an entry that is blank is skipped.
#define BATTLE_STATUS_DIGIT_COUNT 3
// The first of the action rows the actor's 42-row block holds (rows 0x25..0x28), read
// by both the action-row tables and the gear table's icon rows.
#define BATTLE_ACTION_ROW_FIRST 0x25
// Byte stride of one actor's block in the character action-row table (actorRows
// and the class/gear row tables next to it): indexed by the actor slot.
#define BATTLE_ACTOR_ROW_STRIDE 0x5F0
// Byte stride of one actor's block in the gear action-row table (gearRows).
#define BATTLE_GEAR_ROW_STRIDE 0x690
// Byte offsets of the two row tables in the battle work block; the gear one holds the party's
// blocks first.
#define BATTLE_CHAR_ROW_OFFSET 0x1058
#define BATTLE_GEAR_ROW_OFFSET 0x2228
// Byte stride of one icon record in the action-row icon tables.
#define BATTLE_ACTION_ROW_ICON_STRIDE 4
// Byte stride of BattleSlotMenuStatus, for the loops that step a byte offset.
#define BATTLE_SLOT_FLAGS_STRIDE 8
// One slot's record at g_BattleSlotMenuStatus.
typedef struct {
    /* 0x0 */ u8 storedGauge; // the saved gauge points, drawn as the slot's bar
    /* 0x1 */ u8 inGear;      // non-zero while the slot is in its gear (calling it sets 2)
    /* 0x2 */ u8 unk2[2];
    /* 0x4 */ u8 gaugeMax;    // the command menu's gauge at the start of a turn
    /* 0x5 */ u8 level;       // the character's levels as the battle began: battle_end shows these
    /* 0x6 */ u8 etherLevel;  // until it has counted the experience up
    /* 0x7 */ u8 unk7;
} BattleSlotMenuStatus; // Size: 0x8

extern BattleSlotMenuStatus g_BattleSlotMenuStatus[];
// The low nibble of an action row's flags is the id of the icon in the row's second icon
// slot: BattleDrawAbilityIcons and BattleDrawActionRowIcons switch on it to pick the
// icon out of the icon tables, and an id with no case of its own draws the first icon.
#define BATTLE_ACTION_ROW_ICON_MASK 0xF
// characterIds of the work block holds this in a slot no character occupies.
#define BATTLE_SLOT_CHARACTER_NONE 0x7F
// What BattleRollFormulaDamage clamps maxHp to when the maximum itself is the damage.
#define BATTLE_HP_MAX 9999
// state.flags bit that selects the gear-side status word over the actor's.
#define BATTLE_SLOT_GEAR_STATUS_FLAG 0x80
// state.flags bit of a slot that is guarding: a hit on it is mostly guarded.
#define BATTLE_SLOT_GUARD_FLAG 0x1
// The gear hp of character 7, who fights at gear size without a gear, per point of its own hp.
#define BATTLE_ACTOR_HP_SCALE 50
// BattleSlotState.hp and .maxHp are clamped to it once the scaled stat overflows.
#define BATTLE_SCALED_HP_MAX 99999
// A computed action amount (BattleComputeActionAmount*) is clamped to it before it is stored.
#define BATTLE_ACTION_AMOUNT_MAX 9999
// Bit of the BattleGetActorActionConditionMask result set while hp is under an eighth of maxHp.
#define BATTLE_ACTION_CONDITION_LOW_HP 0x2
// disabledCommands as BattleResetActorStats sets it.
#define BATTLE_DISABLED_COMMANDS_RESET 0x1FBF
// The effect that makes the slot's next ether action reach the whole party: while it is set,
// BattleSetEtherRowsTargetParty widens the target flags of the slot's ether rows, and
// BattleRestoreEtherRowTargets narrows them again and takes the effect off when one is used.
// It is a bit of state.activeEffectFlags2 in a gear and of activeEffectFlags4 on foot.
#define BATTLE_GEAR_EFFECT2_PARTY_ETHER 0x2000
#define BATTLE_EFFECT4_PARTY_ETHER 0x400
// The target flags the two store in those rows (BattleSelectTargetCandidates reads them).
#define BATTLE_ROW_TARGETS_PARTY 1
#define BATTLE_ROW_TARGETS_ANY_ONE 0x2000
// activeEffectFlags2 bit of a slot that acts on its own (BattleRunAutoSlotCommand): being hit clears it
// most of the time.
#define BATTLE_EFFECT2_AUTO_COMMAND 0x2000
// accessoryEffectFlags4 bit that doubles the mp cost of every row, the ether value and the timers
// of the conditions the slot inflicts.
#define BATTLE_ACCESSORY4_DOUBLE_ETHER 0x2000
// The row's actionFlags bit that makes the action an ether one: its amount is scaled from the
// slot's ether (or its etherDefense), and the two active slots are left unswapped for it.
#define BATTLE_ROW_FLAG_ETHER_ACTION 0x100
// More actionFlags bits. The first four: the condition the row leaves behind is the actor's weapon's
// or the row's own, the row clears status words, or its amount is taken at full power.
#define BATTLE_ROW_FLAG_ACTOR_CONDITION_TIMER 0x800
#define BATTLE_ROW_FLAG_SCRIPT_CONDITION_TIMER 0x4000
#define BATTLE_ROW_FLAG_CLEAR_STATUS_WORDS 0x4
#define BATTLE_ROW_FLAG_FULL_POWER 0x400
// The hit roll is skipped: the row always misses, or always hits.
#define BATTLE_ROW_FLAG_ALWAYS_MISS 0x1000
#define BATTLE_ROW_FLAG_ALWAYS_HIT 0x8000
// The row misses a target that is in a gear.
#define BATTLE_ROW_FLAG_MISSES_GEARS 0x40

// A queued movement/rotation command, allocated by BattleAllocJointObject and linked
// into one of the owning sprite's three tween slots.
typedef struct {
    /* 0x0 */ u8 inUse; // BattleAllocJointObject hands out blocks with this clear; BattleFreeJointObject clears it
    /* 0x1 */ u8 flags;
    /* 0x2 */ u8 opcode; // the command code plus 3
    /* 0x3 */ u8 tag; // 0xFF = no tag; BattleReleaseSkeletonObjectsByType matches it
    /* 0x4 */ s16 startX; // the component's value when the command was queued
    /* 0x6 */ s16 startY;
    /* 0x8 */ s16 startZ;
    /* 0xA */ s16 targetX; // where the tween ends, or the per-frame step when the absolute bit is clear
    /* 0xC */ s16 targetY;
    /* 0xE */ s16 targetZ;
    /* 0x10 */ s16 curFrame; // counted up to endFrame by the interpolation
    /* 0x12 */ s16 endFrame; // frame the interpolation runs to
} BattleBlock; // Size: 0x14

// The blocks BattleAllocJointObject hands out.
typedef struct {
    /* 0x0 */ BattleBlock* pBlocks;
    /* 0x4 */ u16 freeIndex; // lowest index that may be free: the search starts here
    /* 0x6 */ u16 capacity;
} BattleBlockPool; // Size: 0x8

// The g_BattleActors slot past the slots' own that BATTLE_ACTOR_SELECT_EXTRA names.
#define BATTLE_EXTRA_ACTOR_SLOT 31

// The actor slot the sprite script's extra-actor opcodes load, command and free.
#define BATTLE_SCRIPT_ACTOR_SLOT 11

// The conditionTimers entry that counts hyper mode's turns, and the turns it starts with.
#define BATTLE_CONDITION_TIMER_HYPER 7
#define BATTLE_HYPER_TURNS 3
// The gear action rows the action work keeps a fuel cost for.
#define BATTLE_GEAR_ROW_COST_COUNT 15
// The largest gaugeMax, the command menu's gauge at the start of a turn.
#define BATTLE_GAUGE_MAX 7

// The g_BattleActors entries a command's 16-bit actor mask is walked over.
#define BATTLE_MASKED_ACTOR_COUNT 13

// A joint's draw mode (BattleSprite.scale.pad): this one turns it to the viewer but keeps the
// view's vertical column.
#define BATTLE_JOINT_DRAW_UPRIGHT 1

// The tween slots BattleReleaseJointObjects frees, as bits of its flags argument.
#define BATTLE_JOINT_TWEEN_ROTATION 0x1
#define BATTLE_JOINT_TWEEN_POSITION 0x2
#define BATTLE_JOINT_TWEEN_SCALE 0x4

// One part of an actor's model: its own transform plus the command queue, and
// the element type of a battle actor's sprite array (stride 0x7C). Element 0 is
// the root, which owns the skeleton and the per-part queue heads; the rest link
// back to it through pParent.
typedef struct {
    /* 0x00 */ void* pParent;
    /* 0x04 */ u8 doTransform;
    /* 0x05 */ u8 doRotate;
    /* 0x06 */ u8 rotationOrder; // nonzero: the rotation is applied Y, X, Z (RotMatrixYXZ), else X, Y, Z
    /* 0x07 */ u8 isVisible; // the draw loop skips a part with this clear; the root and a freed part are 0
    /* 0x08 */ u16 jointIndex;
    /* 0x0A */ u16 count; // number of elements in the array, this one included
    /* 0x0C */ MATRIX localTransform;
    /* 0x2C */ MATRIX globalTransform;
    /* 0x4C */ SVECTOR scale; // pad is a draw mode: 1 and 2 turn the part to the camera, and the stage model has more
    /* 0x54 */ s16 rot[3];
    /* 0x5A */ u16 pad5A;
    /* 0x5C */ s32 pos[3];
    /* 0x68 */ void* pModelPacketBuffer; // what ModelAllocatePackets hands back
    /* 0x6C */ void* pCurModelPacket; // the packet being built, initialised from the buffer
    /* 0x70 */ BattleBlock* pRotTween;
    /* 0x74 */ BattleBlock* pPosTween;
    /* 0x78 */ BattleBlock* pScaleTween;
} BattleSprite; // Size: 0x7C

// A 16.16 fixed-point vector as battle code reads it: the integer part of each
// component is the high half of the word, so reading one is a halfword load at
// +2/+6/+A.
typedef struct {
    /* 0x0 */ s16 xFrac;
    /* 0x2 */ s16 xWhole;
    /* 0x4 */ s16 yFrac;
    /* 0x6 */ s16 yWhole;
    /* 0x8 */ s16 zFrac;
    /* 0xA */ s16 zWhole;
} BattleFixed16Vector; // Size: 0xC

// A battle actor's 16.16 position, read as whole words by the code that moves
// the actor and as integer halfwords by the code that projects it.
typedef union {
    /* 0x0 */ IVEC3 value;
    /* 0x0 */ BattleFixed16Vector parts;
} BattleActorPosition; // Size: 0xC

// The 0xAC flag word: its low two bits are the high half of the actor slot and its top
// byte is the animation id the callers compare against 0x15/0x16.
typedef union {
    /* 0x0 */ u32 flags;
    struct {
        /* 0x0 */ u8 unk0;
        /* 0x1 */ u8 unk1;
        /* 0x2 */ u8 unk2;
        /* 0x3 */ s8 animId;
    } bytes;
} BattleActorFlagWord; // Size: 0x4

// Battle-side view of a battle actor's SpriteData (include/field/actor.h). Battle code reads the
// integer half of the 16.16 position and does a whole-word read-modify-write on the 0x3C flag
// word, which the shared header's IVEC3 and bitfield spelling cannot express; that spelling is
// left alone because other units' matches depend on it. The fields from 0x28 down keep the
// spelling SpriteData gives the same bytes of the record.
typedef struct BattleActorSprite {
    /* 0x00 */ BattleActorPosition position;
    /* 0x0C */ IVEC3 step;
    /* 0x18 */ s32 moveSpeed;
    /* 0x1C */ u32 gravity;
    /* 0x20 */ SpriteDataI1* pBase;
    /* 0x24 */ void* pVramData; // the SpriteAnimPackage whose pFrames the animation test reads
    /* 0x28 */ u8 red;
    /* 0x29 */ u8 green;
    /* 0x2A */ u8 blue;
    /* 0x2B */ u8 prim;
    /* 0x2C */ s16 scale;
    /* 0x2E */ s16 otDepth; // the sprite's projected depth, 0 when the projection clips
    /* 0x30 */ s16 otDepthOffset; // added to that depth
    /* 0x32 */ s16 direction;
    /* 0x34 */ s16 curSpriteFrame;
    /* 0x36 */ u16 height; // BattleGetActorHeight for this sprite
    /* 0x38 */ u16 halfHeight; // height >> 1
    /* 0x3A */ u16 unk3A;
    /* 0x3C */ u32 flags;
    /* 0x40 */ u8 frameCountAndFlags; // >> 2 is the number of frame records BattleScriptOffsetFrameCluts offsets, so its low two bits are flags
    /* 0x41 */ u8 unk41[0x3];
    /* 0x44 */ void* pCurAnimFile; // the animation package being played, at the offset SpriteData keeps the field of this name at
    /* 0x48 */ void* pDefaultAnimFile;
    /* 0x4C */ void* pSpecialAnimFile; // used when the animation id is negative
    /* 0x50 */ u32 pSedsFile; // the SEDS bank BattleLoadActorArchiveChunks hands this sprite (src/battle/main/misc30.c)
    /* 0x54 */ u32 unk54;
    /* 0x58 */ void* pCurAnimation; // the SpriteAnimPackageFileAnimationsData entry the animation id selected
    /* 0x5C */ u32 unk5C;
    /* 0x60 */ u32 unk60;
    /* 0x64 */ void* pSpriteBytecode; // the animation script instruction pointer
    /* 0x68 */ void* pCallback; // the slot SpriteSetCallback stores into
    /* 0x6C */ void* pAnimTask; // the AnimTask that owns the sprite
    /* 0x70 */ void* pLinkedSprite; // the sprite script op 0x98 waits on
    /* 0x74 */ struct BattleActorSprite* pTargetEntitySprite; // the sprite this one is pointed at
    /* 0x78 */ u32 groundTriangleIndex; // the stage triangle it stands on
    /* 0x7C */ SpriteDataI3* pAnimState; // the sprite's animation state record
    /* 0x80 */ s16 facingAngle;
    /* 0x82 */ s16 motionScale; // 4.12 factor of its step speeds
    /* 0x84 */ s16 groundY; // the y the sprite settles against: its position is clamped to groundY << 16
    /* 0x86 */ u16 allocatedDataSize;
    /* 0x88 */ u32 unk88;
    /* 0x8C */ u8 stackIndex;
    /* 0x8D */ u8 linkedAnimId; // the animation of pLinkedSprite script op 0x98 waits for
    /* 0x8E */ u8 stack[0x10];
    /* 0x9E */ s16 animScriptWaitTimer;
    /* 0xA0 */ SVEC targetPosition;
    /* 0xA6 */ u8 unkA6[0x2];
    /* 0xA8 */ u32 flags_0xA8; // its top two bits are the low half of the actor slot; see SPRITE_SLOT in system/sprite.h
    /* 0xAC */ BattleActorFlagWord flags_0xAC;
    /* 0xB0 */ s8 animId; // animation id SpritePlayAnimation is handed
    /* 0xB1 */ u8 unkB1[0x3];
} BattleActorSprite; // Size: 0xB4

// A battle participant. g_BattleActors[] holds one pointer per slot. Only the
// fields read by src/battle/main/misc24 and misc25 are named. The size is the one
// BattleRunActorScript allocates and copies when it clones an actor. The gear
// side's Model (include/libgear/main.h) is the same layout and names the
// height/attach/position fields below the same way.
typedef struct {
    /* 0x000 */ ModelMesh* pMesh; // the actor's mesh; BattleFreeModelMesh frees it
    /* 0x004 */ BattleSprite* pSprites;
    /* 0x008 */ s32 pScriptTable; // address of the s32 table of scripts a queued command id indexes
    /* 0x00C */ s32 pBuffer; // the block BattleFreeActorBuffer HeapFree()s; its +4 holds a pointer into the action-value table
    /* 0x010 */ s32 pScript; // the action script the queued command id selects; BattleRunActorScript resumes here
    /* 0x014 */ s32 pActionTableLow; // the s32 table BattleGetActorActionEntry reads for action codes below 0x40 (indexed code + 1)
    /* 0x018 */ s32 pActionTableHigh; // and from 0x40 up (indexed code - 0x3F)
    /* 0x01C */ s16 scale;
    /* 0x01E */ s16 groundTriangleIndex; // the ground search's last hit, handed back to it as the next hint
    /* 0x020 */ u8 actorSlot; // this actor's own g_BattleActors slot: target ids 0xFD/0xF9 resolve to it and the slot tables are indexed with it
    /* 0x021 */ u8 linkedActorSlot; // the g_BattleActors slot whose sprites this actor shares: command 0x16 hides the shared parts and forwards its command there
    /* 0x022 */ u8 isFromArchive; // the actor was built by BattleCreateActorFromArchive
    /* 0x023 */ u8 isModelLoading; // set once the model file command has read the archive, cleared when ArchiveDataSync reports the load finished
    /* 0x024 */ s16 height;
    /* 0x026 */ s16 width;
    /* 0x028 */ s16 depth;
    /* 0x02A */ u8 defaultAnimation; // the animation ids 0xFE and 0xFF stand for: low 7 bits index the action entry tables, bit 7 is a flag
    /* 0x02B */ u8 commandCount; // as in libgear's Model: 0 starts an animation at once, 1 has them queued, and each one queued adds 1
    /* 0x02C */ u8 queuedActorSlots[LIBGEAR_MODEL_COMMAND_QUEUE_LENGTH]; // g_BattleActors slot whose script table the queued animation is from
    /* 0x030 */ u8 queuedAnimIds[LIBGEAR_MODEL_COMMAND_QUEUE_LENGTH];
    /* 0x034 */ u8 doUpdate; // gates the per-frame animation update and the drawing; inherited from the parent actor
    /* 0x035 */ u8 isCountdownPending; // the actor script waits on the countdown, then clears it
    /* 0x036 */ u8 skipGroundSnap; // non-zero: BattleSnapActorToGround leaves the sprite's y alone
    /* 0x037 */ u8 useScaledMatrices; // non-zero: the step runs BattleComputeScaledJointMatrices, which folds each part's scale into its parent matrix (libgear's Model.useScaledMatrices)
    /* 0x038 */ u8 isBusy; // keeps BattleWaitAndFreeActorBuffers and BattleRemoveOtherPartyActors waiting while it is set
    /* 0x039 */ u8 depthShade; // set from the OT depth every frame (BattleDrawActor), and BattleRunActorStepScript scales it into the actor's sound volume
    /* 0x03A */ s16 savedActorMask; // command 0x6F stores g_BattleCommandActorMask here (-1 when its operand is 0); command 0x70 branches only while it still matches
    /* 0x03C */ u16 blockTag; // BattleUpdateJointObjects compares it with each queued block's tag and sets that block's result bits
    /* 0x03E */ u16 swingOffsetY; // vy of the swing vector BattleDrawActor displaces every trail point by; an actor script opcode stores it, as in libgear's Model at this offset
    /* 0x040 */ u16 frameTimer; // the wait opcode's frame counter: incremented by the frame count and reset when it reaches the operand
    /* 0x042 */ u16 repeatCount; // the repeat opcode's counter: incremented per re-entry and reset when it reaches the operand
    /* 0x044 */ u16 waitTimer; // frames elapsed of the wait that resumes at pWaitScript
    /* 0x046 */ u16 waitFrames; // that wait's length: pWaitScript resumes once waitTimer reaches it
    /* 0x048 */ s16 arrivalDistance; // command 0x2E copies moveDistance here; pArrivalScript resumes once BattleGetActorTargetDistance is within it
    /* 0x04A */ u16 flags4A;
    /* 0x04C */ s32 pArrivalScript; // script offset resumed when the actor is within arrivalDistance
    /* 0x050 */ s32 pWaitScript; // script offset resumed when waitTimer reaches waitFrames
    /* 0x054 */ s32 pGroundScript; // script offset resumed when the ground projection puts the sprite lower than its gravity
    /* 0x058 */ s16 followTargetId; // target id BattleUpdateActorFollowTarget resolves every frame to write targetX/Y/Z from that actor's position; 0 = none
    /* 0x05A */ s16 followJointIndex; // which of that actor's sprites the composed matrix comes from
    /* 0x05C */ u8 parentActorSlot; // g_BattleActors slot of the actor whose transform this one inherits; 0xFF = none
    /* 0x05D */ u8 isAttached;
    /* 0x05E */ s16 parentJointIndex; // which of the parent's sprites this one hangs off
    /* 0x060 */ s16 groundY; // height of the ground point BattleSnapActorToGround projected onto
    /* 0x062 */ u8 hasSedsEntry1; // a SEDS entry is open for pSoundBank1; BattleFreeActor removes it
    /* 0x063 */ u8 hasSedsEntry2; // and one for pSoundBank2; BattleRunActorScript opens it and BattleFreeActorBuffer removes it
    /* 0x064 */ u16 targetOffsetX; // the parent-relative position the parent matrix rotates into targetX/Y/Z, as in libgear's Model
    /* 0x066 */ u16 targetOffsetY;
    /* 0x068 */ u16 targetOffsetZ;
    /* 0x06A */ u16 attachOffsetX;
    /* 0x06C */ u16 attachOffsetY;
    /* 0x06E */ u16 attachOffsetZ;
    /* 0x070 */ u16 rotOffset[3]; // added to the sprite's rot[0..2] every frame, >>3
    /* 0x076 */ u16 rotStep[3]; // added to rotOffset every frame
    /* 0x07C */ u16 posOffset[3]; // scaled by the sprite's scale and rotated into its position every frame
    /* 0x082 */ u16 posStep[3]; // added to posOffset every frame
    /* 0x088 */ s16 targetX;
    /* 0x08A */ s16 targetY;
    /* 0x08C */ s16 targetZ;
    /* 0x08E */ s16 moveDistance; // the distance a move command stops at: the distance commands scale its operand by the actor's size, and command 0x2E copies it into arrivalDistance
    /* 0x090 */ s16 textureOffsetX; // added to the material records' texture x, as in libgear's Model; negative = no offset
    /* 0x092 */ u16 textureOffsetY;
    /* 0x094 */ u16 blendOffsetX; // added to the command's x, as in libgear's Model (BattleRunActorStepScript)
    /* 0x096 */ u16 blendOffsetY; // and to its y
    /* 0x098 */ s16 frame; // frame of the animation script; -1 = stopped
    /* 0x09A */ s16 frameCount; // frame the script restarts at; -1 = never
    /* 0x09C */ s16 commandIndex; // commands of the current frame already run
    /* 0x09E */ s16 numCommands; // commands the script holds
    /* 0x0A0 */ mem_addr pScriptCursor; // the command being run; BattleRunActorStepScript advances it
    /* 0x0A4 */ mem_addr pScriptStart; // where pScriptCursor restarts each loop
    /* 0x0A8 */ mem_addr pModelFile; // the loaded model file; freed just before BattleFreeModelMesh(pMesh)
    /* 0x0AC */ mem_addr pModelSource; // the model's source record; BattleFreeActor releases it, as LibGearFreeModel does
    /* 0x0B0 */ ResolvedArchive* pSoundBank1; // the archive block whose entries[1] is the SEDS file of battle sound bank 1
    /* 0x0B4 */ ResolvedArchive* pSoundBank2; // and of bank 2
    /* 0x0B8 */ POLY_FT4 polys[2]; // the screen quads BattleDrawActor fills, one per double-buffered frame: quadIndex picks one
    /* 0x108 */ u8 unk108[0x2];
    /* 0x10A */ u16 modelBitMask;
    /* 0x10C */ u8 numTrails;
    /* 0x10D */ u8 numCloths; // 0x24-byte records at pCloths
    /* 0x10E */ u8 numTextures; // 0x30-byte upload records at pTextures
    /* 0x10F */ u8 unk10F;
    /* 0x110 */ LibGearTrail* pTrails; // numTrails of them
    /* 0x114 */ LibGearCloth* pCloths; // numCloths entries, freed one by one with BattleFreeCloth
    /* 0x118 */ LibGearTextureAnimation* pTextures; // the libgear texture-upload records of the model: freed one by one with BattleFreeTextureAnimation
} BattleActor; // Size: 0x11C

// Which of the inventory's lists a dropped item goes into (BattleWorkBlock.droppedItemKinds).
#define DROP_KIND_WEAPON 0
#define DROP_KIND_ACCESSORY 1
#define DROP_KIND_ITEM 2
#define DROP_KIND_GEAR_WEAPON 3
#define DROP_KIND_GEAR_PART 4

// An enemy slot's drops: the second is rolled when the first is missed.
typedef struct {
    /* 0x0 */ u8 chances[2]; // percent
    /* 0x2 */ u8 itemIds[2];
    /* 0x4 */ u8 kinds[2]; // DROP_KIND_*
} BattleEnemyDrops; // Size: 0x6

// The per-slot action state a slot entry carries at +0xA4 (0xCC bytes): the
// status words, the scaled stats and the slot's copy of the equipped weapon
// records. g_BattleCurSlotState and g_BattleActingSlotState point at the acting and the defending
// slot's copy of it. Only the fields read by src/battle/main's misc18, misc19 and
// misc20 are named.
// The 0xA4 bytes from +0 up hold the gear record's layout: the equipped weapon records, hp/maxHp,
// the int16 stats, the effect flag words and the equipment bonuses sit at the offsets GameGear
// (include/main/game.h) declares them at, and misc18's BattleInitPartyStats adds each bonus into the stat
// it names.
typedef struct {
    /* 0x00 */ u8 unk00[0x2];
    /* 0x02 */ u8 frameId;
    /* 0x03 */ u8 engineId;
    /* 0x04 */ u8 extraWeaponIds[4]; // the gearAmmo record equipped in each weapon slot, as in GameGear
    /* 0x08 */ u8 armorId;
    /* 0x09 */ u8 accessorySlots[3];
    /* 0x0C */ u8 weaponId[4];
    /* 0x10 */ GearWeaponData weaponData[3]; // sel == 3 lands in unk28, as in retail
    /* 0x28 */ u8 unk28[0x10];
    // The fuel gauge, at the offsets GameGear keeps it at: a battle start writes 9900 into both,
    // and BattleBuildGearActionWork reads fuel < maxFuel >> 3 as the low-hp condition.
    /* 0x38 */ u16 fuel;
    /* 0x3A */ u16 maxFuel;
    /* 0x3C */ u8 engineOutput; // multiplied by attack to give the gear's attack (misc19's BattleBuildGearActionWork)
    /* 0x3D */ u8 unk3D;
    /* 0x3E */ u8 unk3E; // attackPower plus the accessory bonus, as attack
    /* 0x3F */ u8 attack; // the gear's attack is engineOutput times this (BattleComputeActionAttackValue)
    /* 0x40 */ u16 defenseFromEquipment;
    /* 0x42 */ u16 etherDefenseFromEquipment;
    /* 0x44 */ u16 weightFromEquipment;
    /* 0x46 */ u16 additionalWeight; // added into weight with weightFromEquipment (BattleInitPartyStats)
    /* 0x48 */ u16 accessoryEffectFlags9; // the type-9 accessory flag word, as in GameGear
    /* 0x4A */ u8 weightPenalty; // subtracted from agility when the slot's stats are built (BattleInitPartyStats), as in GameGear
    /* 0x4B */ u8 unk4B;
    /* 0x4C */ u8 guardReductionFromEquipment; // added into guardReduction when the slot's stats are built
    /* 0x4D */ u8 responsivenessFromEquipment; // added into responsiveness (0x9F) when the slot's stats are built
    /* 0x4E */ u8 agilityFromEquipment; // added into agility, minus weightPenalty
    /* 0x4F */ u8 accessoryHealTenths; // tenths of maxHp the gear's repair row restores (BattleComputeGearAccessoryHealAmount); BattleInitPartyStats prices that row in fuel by it
    /* 0x50 */ u8 agilityPenaltyOffsets[4]; // each offsets the agilityPenalties[] entry of the same index
    /* 0x54 */ u8 etherAmplificationFromEquipment; // added to etherAmplification
    // By GEAR_ACCESSORY_BONUS_*, as in GameGear: [ATTACK] is added to attack and unk3E, [CHARGE] is the
    // fuel the charge command restores, in units of the first row's cost.
    /* 0x55 */ u8 accessoryBonuses[GEAR_ACCESSORY_BONUS_COUNT];
    /* 0x58 */ u8 unk58[0x4];
    // From the weapon the gear carries: which of the gear's extra archive files it needs (one-based, 0 for
    // none; BattleLoadActorFiles), then per weapon slot the one-based animation index a step
    // script's animation numbers count from (BattleRunActorStepScript).
    /* 0x5C */ u8 weaponFileIndex;
    /* 0x5D */ u8 weaponAnimIndexBase[3];
    /* 0x60 */ u32 hp; // scaled current hp
    /* 0x64 */ u32 maxHp; // scaled max hp
    /* 0x68 */ u16 weight; // weightFromEquipment and additionalWeight are added to it
    /* 0x6A */ u16 unk6A;
    /* 0x6C */ u16 unk6C; // the script's word variable 12 (BattleSlotWordVarGetSet)
    /* 0x6E */ u16 accessoryEffectFlags4; // one bit per accessory attribute, as in GameGear
    /* 0x70 */ u16 baseDefense; // defenseFromEquipment is added to it
    /* 0x72 */ u16 baseEtherDefense; // etherDefenseFromEquipment is added to it; added to the pilot's own against ether
    /* 0x74 */ u8 attackPower; // copied into unk3E and attack
    /* 0x75 */ u8 baseWeightClass; // as in GameGear
    /* 0x76 */ u8 unk76[0x6];
    // The active/accessory effect word grid, at the same offsets as in GameCharacter
    // and GameGear (include/main/game.h). Battle code reads these three pairs where
    // the actor record's activeEffectFlags4 and activeEffectFlags7 are tested.
    /* 0x7C */ u16 activeEffectFlags1;
    /* 0x7E */ u16 accessoryEffectFlags1;
    /* 0x80 */ u16 activeEffectFlags2;
    /* 0x82 */ u16 accessoryEffectFlags2;
    /* 0x84 */ u16 activeEffectFlags3;
    /* 0x86 */ u16 accessoryEffectFlags3;
    /* 0x88 */ u8 accessoryResistances[0x10]; // twentieths taken off an action whose ActionRow.statusMask has the bit, one entry per bit from the highest
// An accessoryResistances entry at or above this takes an action's whole amount away.
#define BATTLE_ACCESSORY_RESISTANCE_FULL 20
    /* 0x98 */ u8 agility; // copied from the slot entry's agility and clamped the same way: BattlePatchInitialPartyStats keeps it at most 0x10
    /* 0x99 */ u8 defensePenaltyPercent; // taken off both gear defenses (BattleComputeGearDefenseValue); a condition and an item add to it
    /* 0x9A */ u8 unk9A[0x2];
    /* 0x9C */ u8 guardReduction; // a guarded hit deals (10 - it) / 20 of its amount; counts up to 9
    /* 0x9D */ u8 unk9D; // the script's byte variable 22 (BattleSlotByteVarGetSet)
    /* 0x9E */ u8 etherAmplification; // quarters an ether action's value is multiplied by, 4 = unchanged, as in GameGear
    /* 0x9F */ s8 responsiveness; // the attacker adds all of it to its hit, the defender half of it to its evade
    /* 0xA0 */ u8 unkA0[0x4];
    /* 0xA4 */ u8 attackLevel; // the gear's attack level, 0-3: the plain attacks raise it and the special ones spend it. 4 is hyper mode, a chance rolled at level 3 that lasts three turns
    /* 0xA5 */ u8 attackLevelMax; // how far plain attacks can raise it: the highest group of gear commands the pilot has
    /* 0xA6 */ u8 unkA6[0x2];
    // Set by four script ops for the non-party slots (BattleSlotStoreWord0 and the three after it):
    // what battle_end gives the party for an enemy slot it defeated.
    /* 0xA8 */ u32 experience;
    /* 0xAC */ BattleEnemyDrops drops;
    /* 0xB2 */ u16 gold;
    // How the overlay that ends a battle splits what it earned between the character's two
    // experience counts: each gets its share out of the sum of both. BattleInitPartyStats sets 5 and 5.
    /* 0xB4 */ u8 experienceShare;
    /* 0xB5 */ u8 etherExperienceShare;
    /* 0xB6 */ u8 flags; // bit 0x80 selects the gear-side status words (activeEffectFlags2) over the actor's (activeEffectFlags4)
    /* 0xB7 */ u8 conditionTimers[0x15]; // one countdown byte per armed condition flag bit; the flag clears when its timer runs out
} BattleSlotState; // Size: 0xCC

// One slot of the per-battle-slot table family (stride 0x170). Three of them
// open the battle work block (g_BattleCurWorkBlock->slots); g_BattleActingSlot/g_BattleTargetSlotEntry point
// at the acting slot and its target. The first 0xA4 bytes are the character's
// GameCharacter record (its stats, accessory effect flag words and gear id sit
// at these offsets) and the 0xCC after them are the battle copy of it.
// Only the fields read by src/battle/main/misc18 and misc19 are named.
typedef struct {
    // BattleTryApplySlotCondition is given the weapon's chance, a percentage, and conditionKind, whose
    // bits pick the condition word to clear. Character 4 is the one with four guns:
    // BattleInitPartyStats sums the attack of guns 0 and 3 into its snapshot attack.
    /* 0x000 */ CharacterWeaponData weaponData[4];
    /* 0x020 */ u8 unk20[0x8]; // GameCharacter.unk20: no code reads or writes it
    // The equipment bonuses of the character record these 0xA4 bytes are (include/main/game.h,
    // GameCharacter at the same offsets): misc18's BattleInitPartyStats adds each to the stat it names.
    /* 0x028 */ u8 attackFromEquipment;
    /* 0x029 */ u8 defenseFromEquipment;
    /* 0x02A */ u8 agilityFromEquipment;
    /* 0x02B */ u8 etherFromEquipment;
    /* 0x02C */ u8 etherDefenseFromEquipment;
    /* 0x02D */ u8 defenseFromAccessories;
    /* 0x02E */ u8 equipmentPercents[0x2]; // hit and evade from equipment, in that order
    /* 0x030 */ u8 hpBonusTwentieths; // twentieths of maxHp added to hp and maxHp at battle start: the sum of the type-8 accessories
    /* 0x031 */ u8 mpBonusTwentieths; // the same for mp and maxMp
    /* 0x032 */ u16 accessoryEffectFlags5; // the type-5 accessory flag word, as in GameCharacter: bit 0x40 doubles the condition timer, the 0x400/0x200 pair picks a drop rate
    /* 0x034 */ u16 blockFlags; // 0x4000/0x8000: the action is nullified; the row's actionFlags 0x100 picks which bit is tested
    /* 0x036 */ u16 affinityFlags; // element affinity: 0x8000 swaps damage and healing
    /* 0x038 */ u16 element; // the slot's own element mask in the low 6 bits, as the row's element: bit 0x40 raises the affinity multiplier from 15 to 18
    /* 0x03A */ u16 exactKillCount; // actions that dealt exactly the hp the target had left; stops at 65000
    /* 0x03C */ u32 experience; // these four as in GameCharacter
    /* 0x040 */ u32 etherExperience;
    /* 0x044 */ s32 experienceToNextLevel;
    /* 0x048 */ s32 etherExperienceToNextLevel;
    /* 0x04C */ u16 hp;
    /* 0x04E */ u16 maxHp;
    /* 0x050 */ u16 mp;
    /* 0x052 */ u16 maxMp;
    /* 0x054 */ u8 hyperChanceBonus; // raised by every special gear attack; the hyper mode chance is (tenths of hp lost) * (5 + it) percent
    /* 0x055 */ u8 rowUseCountBonus; // added into rowUseCounts[rowIndex] beside accessoryEffectFlags10
    /* 0x056 */ u8 characterId; // indexes the per-character g_GameState table
    /* 0x057 */ u8 unk57;
    /* 0x058 */ u8 attack;
    /* 0x059 */ u8 defense;
    /* 0x05A */ u8 agility;
    /* 0x05B */ u8 ether; // the ether action's amount is ether * row->power
    /* 0x05C */ u8 etherDefense;
    /* 0x05D */ u8 unk5D; // the script's byte variable 8 (BattleSlotByteVarGetSet)
    /* 0x05E */ u8 hit;   // percent: raises the chance of the slot's own actions landing
    /* 0x05F */ u8 evade; // percent: lowers that of actions aimed at the slot
    /* 0x060 */ u8 conditionChance; // what chanceSource 0 reads: rolled against rand() % 100 in place of the row's own chance
    /* 0x061 */ u8 unk61; // the script's byte variable 14
    /* 0x062 */ u8 level; // hyper mode needs 50
    /* 0x063 */ u8 etherLevel;
    /* 0x064 */ u8 scriptVars[4]; // the script's byte variables 15 to 18, which nothing else uses
    /* 0x068 */ u8 unk68[0x2];
    /* 0x06A */ u8 weaponId[5]; // as in GameCharacter, with the fields up to 0x79
    /* 0x06F */ u8 extraWeaponIds[5]; // the ammo record index of each extra weapon slot, as in GameCharacter: BattleSpendAmmo spends the gear part count of [0] and [3]
    /* 0x074 */ u8 accessorySlots[3];
    /* 0x077 */ u8 weightBase;
    /* 0x078 */ u8 weightBonus;
    /* 0x079 */ u8 weightTenths;
    // The effect words run in pairs: each activeEffectFlags word holds one bit per effect the slot
    // currently has, and the accessoryEffectFlags word right after it holds those same bits as
    // granted permanently by a worn accessory. Battle code ORs the two (the pair answers "already
    // has this effect"), and BattleDecrementSlotConditionTimers counts a timer in
    // BattleSlotState.conditionTimers down only for a bit the accessory word lacks, so an effect
    // the accessory grants never expires. BattleComputeReviveAmount clears all five active words.
    /* 0x07A */ u16 disabledCommands; // one bit per menu command (g_BattleCommandBitMasks): a set bit disables it
    /* 0x07C */ u16 activeEffectFlags1;
    /* 0x07E */ u16 accessoryEffectFlags1; // the accessory effect flag words of GameCharacter sit at these same offsets: a set bit makes the slot refuse the condition
    /* 0x080 */ u16 activeEffectFlags2;
    /* 0x082 */ u16 accessoryEffectFlags2;
    /* 0x084 */ u16 activeEffectFlags3;
    /* 0x086 */ u16 accessoryEffectFlags3;
    /* 0x088 */ u16 activeEffectFlags4;
    /* 0x08A */ u16 accessoryEffectFlags4;
    /* 0x08C */ u16 activeEffectFlags7;
    /* 0x08E */ u16 accessoryEffectFlags7;
    /* 0x090 */ u16 rowUseCounts[8]; // GameCharacter.rowUseCounts, at its offsets; BattleStoreSlotResults copies the first seven back
    /* 0x0A0 */ u8 gearId; // the gear the slot's character has equipped, as in GameCharacter
    /* 0x0A1 */ u8 accessoryEffectFlags10; // as in GameCharacter: the type-10 accessory flag word, summed per accessory
    /* 0x0A2 */ u8 unkA2[0x2];
    /* 0x0A4 */ BattleSlotState state;
} BattleTableEntry; // Size: 0x170

// The per-slot battle register file (g_BattleSlotRegs[slot]): the two script
// cursors at +0x00/+0x08 and the dword, word and byte registers the script's
// comparison ops test against, indexed by the operand byte that follows the
// opcode.
typedef struct {
    /* 0x00 */ u8* pScriptCursor; // the script BattleScriptRunActorTurn walks
    /* 0x04 */ u8* unk4; // a third script, which no code read so far runs
    /* 0x08 */ u8* pScanCursor; // the script BattleScriptRunReaction scans
    /* 0x0C */ u8* pRunCursor; // the script BattleScriptRunTargetedSlotScripts walks (same byte stream as pScriptCursor)
    /* 0x10 */ u32 dwordRegs[4];
    /* 0x20 */ u16 wordRegs[8];
    /* 0x30 */ u8 byteRegs[0x10];
} BattleSlotRegs; // Size: 0x40

extern BattleSlotRegs g_BattleSlotRegs[]; // per non-party slot, slot number less MAX_PARTY_MEMBERS

// One gear ammo type of the battle work block's gearAmmo table. An ammo's item id is its index
// plus AMMO_ITEM_ID_FIRST.
typedef struct {
    /* 0x0 */ u8 unk0[0xC];
    /* 0xC */ u8 roundCount; // the rounds a load gives: written over the weapon's ammo count
    /* 0xD */ u8 unkD;
    /* 0xE */ u8 attack; // BattleLoadGearAmmo copies it over the equipped weapon's attack
    /* 0xF */ u8 weaponId; // matched against the equipped GearWeaponData's weapon id
    /* 0x10 */ u8 chance; // BattleLoadGearAmmo copies it over the weapon record's chance, which BattleTryApplyGearCondition reads as an s8 percent
    /* 0x11 */ u8 conditionKind; // and over that record's kind word, the condition BattleTryApplyGearCondition applies
    /* 0x12 */ u8 unk12[0x2];
} BattleGearAmmoRecord; // Size: 0x14

// One item of the work block's table: `power` scales every amount the item deals, `flags` says
// which effects it applies and `conditionFlags` is the effect bit word each of those effects hands
// to its condition timer (BattleApplyItemToSlot).
typedef struct {
    /* 0x0 */ u8 unk0[0x4];
    /* 0x4 */ u16 targetFlags; // & 7 picks the target mode, 0xF and 0x1000/0x4000 pick the drawn icon
    /* 0x6 */ u8 unk6[0x2];
    /* 0x8 */ u8 power;
    /* 0x9 */ u8 conditionCount;
    /* 0xA */ s16 flags;
    /* 0xC */ s16 conditionFlags;
    /* 0xE */ u16 actionParam; // the action's code or argument, BattleWorkBlock.actionParam
} BattleItemEntry; // Size: 0x10

// One ammo type of character 4's guns. Its item id is its index plus
// AMMO_ITEM_ID_FIRST too.
typedef struct {
    /* 0x0 */ u8 unk0[0x3];
    /* 0x3 */ u8 roundCount; // the rounds a load gives: written over the weapon's ammo count
    /* 0x4 */ u8 unk4[0x2];
    /* 0x6 */ u8 weaponId; // matched against the id at the same place of each equipped weapon record
    /* 0x7 */ u8 unk7[0x3];
    /* 0xA */ u8 chance; // BattleLoadAmmo copies these three over the weapon record's
    /* 0xB */ u8 conditionKind;
    /* 0xC */ u8 attack;
    /* 0xD */ u8 unkD[0x3];
} BattleAmmoRecord; // Size: 0x10

// A party slot's stats before the equipment's share is added (BattleInitPartyStats).
typedef struct {
    /* 0x0 */ u8 attack;
    /* 0x1 */ u8 hit;
    /* 0x2 */ u8 defense;
    /* 0x3 */ u8 evade;
    /* 0x4 */ u8 ether;
    /* 0x5 */ u8 etherDefense;
    /* 0x6 */ u8 agility;
    /* 0x7 */ u8 unk7;
} BattleStatSnapshot; // Size: 0x8

// The figures the gear command panel shows for the acting slot (BattleBuildGearActionWork).
typedef struct {
    /* 0x00 */ u16 rowCosts[BATTLE_GEAR_ROW_COST_COUNT]; // the fuel each of the actor's gear action rows costs
    /* 0x1E */ u16 attackAmount; // the slot's attack figure: two stats times the weapon's attack
    /* 0x20 */ u8 unk20[4];
    /* 0x24 */ u16 flags; // the state's active effect bits and the low-hp/evade conditions
    /* 0x26 */ u16 chargeAmount; // fuel the charge command restores: more at each attack level, tenfold in hyper mode
    /* 0x28 */ u8 attackLevel;
    /* 0x29 */ u8 agility; // the slot state's
    /* 0x2A */ u8 defensePenaltyPercent; // the slot state's
    /* 0x2B */ u8 unk2B;
    /* 0x2C */ u8 boosterActive;
    /* 0x2D */ u8 unk2D;
    /* 0x2E */ u16 hyperModeChance; // percent
} BattleActionWork; // Size: 0x30

// The battle work block: g_BattleWorkBlock, at the end of the battle state block (BattleStateWork),
// and g_BattleCurWorkBlock points at it. The slot entries, the stats and action tables loaded for
// the battle, and the work of the action being run.
typedef struct {
    /* 0x0000 */ BattleTableEntry slots[BATTLE_ACTOR_SLOT_COUNT];
    // Per party slot, experience then ether experience: what the screen after the battle shows, and
    // what the battle earned. BattleUpdateFrameScreenMode0 moves one point a frame from the second
    // into the first.
    /* 0x0FD0 */ s32 shownExperience[MAX_PARTY_MEMBERS][2];
    /* 0x0FE8 */ s32 earnedExperience[MAX_PARTY_MEMBERS][2];
    /* 0x1000 */ struct {
        /* 0x0 */ u16 hp;
        /* 0x2 */ u16 mp;
    } maxPoints[MAX_PARTY_MEMBERS]; // before the equipment's share, as stats
    // What the overlay that ends a battle (battle_end) found: the DROP_KIND_* and item each
    // defeated enemy slot dropped, then what each party slot learned (one-based, 0 for none).
    /* 0x100C */ u8 droppedItemKinds[8];
    /* 0x1014 */ u8 droppedItemIds[8]; // 0 for none
    /* 0x101C */ u8 learnedCommands[MAX_PARTY_MEMBERS];
    /* 0x101F */ u8 learnedEthers[MAX_PARTY_MEMBERS];
    /* 0x1022 */ struct {
        /* 0x0 */ u8 level;
        /* 0x1 */ u8 etherLevel;
    } levelsGained[MAX_PARTY_MEMBERS]; // written by the overlay that ends a battle
    /* 0x1028 */ BattleStatSnapshot stats[MAX_PARTY_MEMBERS];
    /* 0x1040 */ BattleStatSnapshot levelUpStats[MAX_PARTY_MEMBERS]; // the stats after the battle's level-ups
    /* 0x1058 */ ActionRow actorRows[MAX_PARTY_MEMBERS][0x26];
    /* 0x2228 */ ActionRow gearRows[MAX_PARTY_MEMBERS][0x2A];
    /* 0x35D8 */ ActionRow otherRows[200]; // the rows of the slots after the party's, which share one table
    /* 0x5518 */ BattleItemEntry items[48];
    /* 0x5818 */ BattleAmmoRecord ammo[50];
    /* 0x5B38 */ BattleGearAmmoRecord gearAmmo[50];
    /* 0x5F20 */ struct LevelUpTable *levelUpTable; // loaded by battle_end (battle_end/level_up.h)
    /* 0x5F24 */ BattleActionWork actionWork;
    /* 0x5F54 */ s32 characterDamageTaken[3]; // per party slot, over the battle, while on foot; nothing reads either total
    /* 0x5F60 */ s32 gearDamageTaken[3]; // and in a gear
    /* 0x5F6C */ s32 slotAmounts[BATTLE_SLOT_COUNT]; // the amount the current action deals to each slot; its state code is slotStates
    /* 0x5F9C */ s32 experience; // the battle's, before it is split between the party's characters
    // What slotAmounts[slot] is: 0 hp damage, 1 mp damage, 2 hp healing, 3 mp healing, 4 a miss, 5 guarded
    // hp damage, 6 nothing happened, 7 hp damage of a counterattack, 10 fuel loss, 11 fuel gain, 0xFF not a
    // target. A queued command's kinds are the same codes, plus 8 and 9 for hp and mp lost over time.
    /* 0x5FA0 */ u8 slotStates[BATTLE_SLOT_COUNT];
    /* 0x5FAC */ u16 activeSlotMask; // the slots the current row runs for
    /* 0x5FAE */ u16 livingSlotMask; // the living slots when the action began
    /* 0x5FB0 */ u16 actionParam; // becomes the queued command's code or argument
    /* 0x5FB2 */ u8 unk5FB2[0x2];
    /* 0x5FB4 */ u16 defeatedEnemyMask; // one bit per enemy slot, from slot MAX_PARTY_MEMBERS
    /* 0x5FB6 */ u16 revivedSlotMask; // one bit per slot, and 0x8000 for an item that had no effect
    /* 0x5FB8 */ u8 unk5FB8[0x4];
    // The five bytes from here on are g_BattleActionOperands: a targeted slot's script gets them in
    // its byte registers 9 to 13.
    /* 0x5FBC */ u8 kindFlags; // the row's
    /* 0x5FBD */ u8 unk5FBD;
    /* 0x5FBE */ u8 element; // the current action's element: the row's byte, with its low 6 bits filled from the affinity nibble when the row left them clear
    /* 0x5FBF */ u8 unk5FBF;
    /* 0x5FC0 */ u8 savedRowIndex; // the rowIndex the command operands were saved from
    /* 0x5FC1 */ u8 actorIndex; // selects the actor's row table (stride 0x690)
    /* 0x5FC2 */ u8 rowIndex; // selects the row in it (stride 0x28)
    /* 0x5FC3 */ u8 unk5FC3;
    /* 0x5FC4 */ s8 experiencePenalty; // quarters of the battle's experience battle_end takes off
    /* 0x5FC5 */ u8 unk5FC5[2];
    /* 0x5FC7 */ u8 messageStringId; // g_BattleActionMessageId: the line shown after the action, 0 for none
    /* 0x5FC8 */ u8 commandCellUses[0x30]; // per command menu cell: how many of its item are left
    /* 0x5FF8 */ u8 commandGridIds[0x30]; // and the item, 0 for none
    /* 0x6028 */ u8 agilityPenalties[0x14];
    /* 0x603C */ u8 characterIds[4]; // the character in each party slot, BATTLE_SLOT_CHARACTER_NONE for none
} BattleWorkBlock; // Size: 0x6040

extern BattleWorkBlock g_BattleWorkBlock;
extern BattleWorkBlock *g_BattleCurWorkBlock;

// One instruction of the bytecode a battle slot's handlers step through: the
// opcode byte followed by its operand bytes. Instructions vary in length, so
// only the four bytes src/battle/main/misc7 reads are named. Those handlers
// take the slot's instruction pointer by address, so `(*p)` is the instruction
// being executed.
typedef struct {
    /* 0x0 */ u8 opcode;
    /* 0x1 */ u8 operand1;
    /* 0x2 */ u8 operand2;
    /* 0x3 */ u8 operand3;
} BattleCommand; // Size: 0x4

// The slots after the party, and no slot.
#define BATTLE_OTHER_SLOT_COUNT (BATTLE_ACTOR_SLOT_COUNT - MAX_PARTY_MEMBERS)
#define BATTLE_SLOT_NONE 0xFF

// Actor selectors in script arguments (BattleResolveTargetSlot, BattleActor.followTargetId): the first
// actor of the command's mask, the current actor, the script's own, its linked actor, slot 0x1F and
// the two slots from 13 up reserved for this actor.
#define BATTLE_ACTOR_SELECT_FIRST_TARGET 0xFF
#define BATTLE_ACTOR_SELECT_CURRENT 0xFE
#define BATTLE_ACTOR_SELECT_SELF 0xFD
#define BATTLE_ACTOR_SELECT_LINKED 0xFC
#define BATTLE_ACTOR_SELECT_EXTRA 0xFA
#define BATTLE_ACTOR_SELECT_CHILD_0 0xF8
#define BATTLE_ACTOR_SELECT_CHILD_1 0xF7

// The attackLevel of hyper mode (BattleSlotState.attackLevel).
#define BATTLE_ATTACK_LEVEL_HYPER 4

// BattleStateWork slot actorId of an empty slot.
#define BATTLE_ACTOR_ID_NONE 0x7F

extern BattleActorSprite *g_BattleActorList[];

#endif
