#ifndef _XENO_BATTLING_MODEL_H
#define _XENO_BATTLING_MODEL_H

#include "common.h"
#include "psyq/libgte.h"
#include "system/model.h"
#include "battling/display.h"

// Parts of a turn in the 12-bit angles rcos, rsin and ratan2 work in.
#define BATTLE_ANGLE_QUARTER_TURN 0x400
#define BATTLE_ANGLE_HALF_TURN 0x800
#define BATTLE_ANGLE_THREE_QUARTER_TURN 0xC00

// A vertex of the battle floor: the grid is 128 vertices along x by 128 along z.
typedef union {
    /* 0x0 */ s32 word;
    struct {
        /* 0x0 */ s16 height;
        /* 0x2 */ s16 flags; // bits 8-9: the state BATTLE_GRID_STATE_MASK takes out of word
    } fields;
    /* 0x0 */ u16 rawHeight; // the height, loaded unsigned
} BattleGridCell; // Size: 0x4

extern BattleGridCell* g_BattleGridCells;

// BattleModelPart.flags bit 0: neither the part nor its shadow is drawn.
#define BATTLE_MODEL_PART_HIDDEN 0x1
// BattleModelPart.flags bit 4: r, g, b replace the default back colour.
#define BATTLE_MODEL_PART_OWN_COLOR 0x10

// The payload of a model node that draws one part of a model.
typedef struct {
    /* 0x00 */ s32 flags;
    /* 0x04 */ s32 renderMode;
    /* 0x08 */ void* pPackets[2]; // one per draw buffer
    /* 0x10 */ s32 pPoseState;
    /* 0x14 */ ModelPart* pModelPart;
    /* 0x18 */ u8 r;
    /* 0x19 */ u8 g;
    /* 0x1A */ u8 b;
    /* 0x1B */ u8 pad1B;
    /* 0x1C */ s32 unk1C;
} BattleModelPart; // Size: 0x20

// One spec in the block that follows a BattleAnimConfig header: the channel of a
// node a value is driven into (3..5 its rotation x/y/z, 6..8 its source
// position x/y/z), which node of the model it is, and the value.
typedef struct {
    /* 0x0 */ u8 channel;
    /* 0x1 */ u8 nodeIndex;
    /* 0x2 */ u16 value;
} BattleAnimSpec; // Size: 0x4

typedef struct {
    /* 0x0 */ s16 length;
    /* 0x2 */ s16 unk2;
    /* 0x4 */ s16 entryCount;
    /* 0x6 */ s16 trackCount;
    /* 0x8 */ BattleAnimSpec specs[1]; // entryCount entry specs, then trackCount track specs
} BattleAnimConfig;

typedef struct {
    /* 0x0 */ u16* pValue;
    /* 0x4 */ u16 target;
    /* 0x6 */ s16 isAngle;
} BattleAnimKey; // Size: 0x8

typedef struct {
    /* 0x00 */ u8* pScriptStart;
    /* 0x04 */ u8* pScript;
    /* 0x08 */ u16* pValue;
    /* 0x0C */ u16 wait;
    /* 0x0E */ u16 value;
    /* 0x10 */ u16 step;
    /* 0x12 */ s16 isAngle;
} BattleAnimTrack; // Size: 0x14

// One animation of a model, with its keys and tracks bound to the model's nodes.
typedef struct {
    /* 0x00 */ BattleAnimConfig* pConfig; // NULL: no animation in this slot
    /* 0x04 */ BattleAnimKey* pEntries; // the tracks follow in the same allocation
    /* 0x08 */ BattleAnimTrack* pTracks;
    /* 0x0C */ u32 unkC;
    /* 0x10 */ u16 unk10;
    /* 0x12 */ s16 frame; // runs up to pConfig->length
} BattleAnim; // Size: 0x14

// A node of the model as the model file places it.
typedef struct {
    /* 0x0 */ s16 parent;
    /* 0x2 */ s16 modelIndex;
    /* 0x4 */ u16 rotation[3];
    /* 0xA */ u16 position[3];
} BattlePartDesc; // Size: 0x10

// The payload of a model's root node.
typedef struct {
    /* 0x00 */ s16 nodeCount;
    /* 0x02 */ s16 animCount;
    /* 0x04 */ struct BattleModelNode** pNodes;
    /* 0x08 */ BattleAnim* pAnims;
    /* 0x0C */ s32 unkC;
    /* 0x10 */ SVECTOR scale; // 0x1000 is 1; BattleUpdateNodeTree scales the root's matrix columns by it
    /* 0x18 */ BattlePartDesc* pPartDescs;
} BattleModel; // Size: 0x1C

// The projected copy of a model part that is drawn as its shadow.
typedef struct {
    /* 0x00 */ s16 vertexCount;
    /* 0x02 */ s16 polyCount;
    /* 0x04 */ SVECTOR* pVertices;
    /* 0x08 */ SVECTOR* pShadowVerts; // pVertices projected onto the ground
    /* 0x0C */ ModelPart* pModelPart;
    /* 0x10 */ void* pPackets[2]; // one per draw buffer
} BattleShadowBuffers; // Size: 0x18

// The payload of a shadow node, which mirrors one node of the model that casts it.
typedef struct {
    /* 0x00 */ s32 sourceState; // the source node's state
    /* 0x04 */ struct BattleModelNode* pSourceNode;
    /* 0x08 */ struct BattleModelNode* pSourceRoot;
    /* 0x0C */ BattleShadowBuffers* pBuffers; // NULL unless the source node draws a model part
} BattleShadowData; // Size: 0x10

// BattleModelNode.state: which payload the node carries.
#define BATTLE_NODE_MODEL_PART 1
#define BATTLE_NODE_MODEL 2
#define BATTLE_NODE_SHADOW 5
#define BATTLE_NODE_LIGHT 6

typedef union {
    void* pData;
    BattleModelPart* pModelPart;
    BattleModel* pModel;
    BattleShadowData* pShadow;
    ModelLight* pLight;
} BattleNodePayload;

// A node of the battle's scene tree (BattleCreateObject). BattleUpdateNodeTree composes the
// matrices from the placement, the camera and the parent's matrices.
typedef struct BattleModelNode {
    /* 0x00 */ s32 state;
    /* 0x04 */ BattleNodePayload payload;
    /* 0x08 */ void (*pUpdate)(void);
    /* 0x0C */ MATRIX localMatrix; // relative to the camera once composed
    /* 0x2C */ SVECTOR sourcePos; // relative to the parent
    /* 0x34 */ VECTOR position;
    /* 0x44 */ SVECTOR rotation;
    /* 0x4C */ MATRIX rotMatrix; // relative to the model's root
    /* 0x6C */ MATRIX worldMatrix;
    /* 0x8C */ struct BattleModelNode* pParent;
    /* 0x90 */ struct BattleModelNode* pNextSibling;
    /* 0x94 */ struct BattleModelNode* pFirstChild;
    /* 0x98 */ u32 unk98;
} BattleModelNode; // Size: 0x9C

// The camera node, the scene's three light nodes and the ordering tables the scene is drawn into
// (BattleCreateLightGroup).
typedef struct {
    /* 0x000 */ s32 unk0;
    /* 0x004 */ BattleModelNode* pCameraNode;
    /* 0x008 */ BattleModelNode* pLightNodes[3];
    /* 0x014 */ BattleModelNode nodes[4]; // what the four pointers above name
    /* 0x284 */ BattleOrderingTablePair* pOrderingTables;
    /* 0x288 */ u8 r;
    /* 0x289 */ u8 g;
    /* 0x28A */ u8 b;
    /* 0x28B */ u8 pad28B;
} BattleLightGroup; // Size: 0x28C

// A swapped-out execution context: the register file BattleResumeTask restores
// (word 0x1C $gp, 0x1D $sp, 0x1E $fp, 0x1F $ra) and the stack it runs on.
typedef struct {
    /* 0x00 */ u32 regs[0x20];
    /* 0x80 */ u32 stackBase;
} BattleTask; // Size: 0x84

extern void BattleAppendListEntry(BattleModelNode* pList, BattleModelNode* pNode);
extern void BattleAttachModelPart(BattleModelPart* pPart, ModelPart* pModelPart);
extern s32 BattleClearAndQueueActorPrims(BattleLightGroup* pGroup);
extern void BattleClearLightGroupOrderingTable(BattleLightGroup* pGroup);
extern BattleModelPart* BattleCreateModelPart(void);
extern BattleOrderingTablePair* BattleCreateOrderingTablePair(u16 count);
extern void BattleFreeLightGroup(BattleLightGroup* pGroup);
extern u32 BattleGetGridCellAtPosition(VECTOR* pPos);
extern void* BattleLoadArchiveEntry(s32 entryIndex);
extern void BattleMovePointInsideRadius(VECTOR* pPos, VECTOR* pDelta, s32 radius);
extern s32 BattleRenderCameraFrame(BattleLightGroup* pGroup);
extern s32 BattleRenderLightGroupFrame(BattleLightGroup* pGroup);
extern void BattleSetClut(s16 x, s16 y);
extern void BattleSetNodeModelPart(BattleModelNode* pNode, BattleModelPart* pPart);
extern void BattleSetTpage(s16 x, s16 y);

extern void BattleDrawShadowTree(BattleModelNode* pNode);

extern void BattleAttachActorPrims(BattleOrderingTablePair *pWork);

extern void BattleUpdateNodeTree(BattleModelNode* pNode);
extern u_long* g_BattleCurrentOrderingTable;

extern BattleTask *BattleCreateTask(u32 entry, u32 arg, u32 stackBase, s32 stackWords);

// The offset between the map's centre and the field coordinates. Both position
// tests shift the point by it before asking which side of the centre it is on
// (battling/misc9.c names the same value BATTLE_SPOKE_RADIUS, misc10 stores it as
// the scene origin).
#define BATTLE_SCENE_ORIGIN_OFFSET 0x3F80

// Its values where the floor is sunk, the BATTLE_GRID_CELL_* types in place (actor.h).
#define BATTLE_GRID_STATE_SPLASH 0x1000000
#define BATTLE_GRID_STATE_DUST 0x3000000
// Grid vertices in a row.
#define BATTLE_GRID_WIDTH 128
#define BATTLE_GRID_STATE_MASK 0x3000000 // the two-bit corner-state field of a grid vertex word

extern void BattleFreeEntryList(BattleModel* pModel);
extern void BattleFreeModelPart(BattleModelPart* pPart);
extern void BattleFreeShadowBuffers(BattleShadowData* pShadow);
extern s32 BattleGetFloorHeightAtPosition(VECTOR* pPos, s32 fixHeights);
extern BattleModelNode* BattleResetObject(BattleModelNode* pObj);
extern void BattleSetModelLights(BattleModelNode **pNodes);
extern void BattleSetScreenResolution(s32 w, s32 h);

#endif
