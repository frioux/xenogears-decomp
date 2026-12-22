#include "common.h"
#include "system/memory.h"
#include "system/model.h"
#include "battling/model.h"

extern s32 g_BattleSkipEntryFree;
extern s16 g_BattleTpageX;
extern s16 g_BattleTpageY;
extern s16 g_BattleClutX;
extern s16 g_BattleClutY;

extern void HeapSetCurrentContentType(u_short contentTag);
extern void ModelPartFreeLightData(ModelPart* pModelPart);
extern void HeapDelayedFree(void* pMem, u_int delay);

void BattleFreeNodeTree(BattleModelNode* pNode) {
    if (pNode == NULL) {
        return;
    }
    BattleFreeNodeTree(pNode->pFirstChild);
    BattleFreeNodeTree(pNode->pNextSibling);
    switch (pNode->state) {
    case BATTLE_NODE_MODEL_PART:
        BattleFreeModelPart(pNode->payload.pModelPart);
        break;
    case BATTLE_NODE_MODEL:
        BattleFreeEntryList(pNode->payload.pModel);
        break;
    case BATTLE_NODE_SHADOW:
        BattleFreeShadowBuffers(pNode->payload.pShadow);
        break;
    }
    if (pNode->payload.pData != NULL) {
        HeapFree(pNode->payload.pData);
    }
    HeapFree(pNode);
}

void BattleSetNodeModelPart(BattleModelNode* pNode, BattleModelPart* pPart) {
    pNode->payload.pModelPart = pPart;
    pNode->state = BATTLE_NODE_MODEL_PART;
}

void BattleSetNodeState3(BattleModelNode* pNode) {
    pNode->state = 3;
}

void BattleSetNodeState4(BattleModelNode* pNode) {
    pNode->state = 4;
}

void BattleSetNodeEntryList(BattleModelNode* pNode, BattleModel* pModel) {
    pNode->payload.pModel = pModel;
    pNode->state = BATTLE_NODE_MODEL;
}

void BattleSetNodeLight(BattleModelNode* pNode, BattleLight* pLight) {
    pNode->payload.pLight = pLight;
    pNode->state = BATTLE_NODE_LIGHT;
}

BattleModel* BattleCreateEntryList(void) {
    BattleModel* pModel;

    HeapSetCurrentContentType(4);
    pModel = HeapAlloc(sizeof(BattleModel), 0);
    pModel->scale.vz = 0x1000;
    pModel->scale.vy = 0x1000;
    pModel->scale.vx = 0x1000;
    pModel->pNodes = NULL;
    pModel->pAnims = NULL;
    return pModel;
}

void BattleFreeEntryList(BattleModel* pModel) {
    s32 i;

    if (pModel->pNodes != NULL) {
        HeapFree(pModel->pNodes);
    }
    if (pModel->pAnims != NULL) {
        if (g_BattleSkipEntryFree == 0) {
            i = pModel->animCount;
            while (--i != -1) {
                if (pModel->pAnims[i].pConfig != NULL) {
                    HeapFree(pModel->pAnims[i].pEntries);
                }
            }
        }
        HeapFree(pModel->pAnims);
    }
}

BattleModelPart* BattleInitModelPart(BattleModelPart* pPart) {
    pPart->renderMode = 1;
    pPart->flags = 0;
    pPart->pPackets[0] = NULL;
    pPart->pPackets[1] = NULL;
    pPart->pPoseState = 0;
    pPart->pModelPart = NULL;
    pPart->unk1C = 0;
    pPart->b = 0x40;
    pPart->g = 0x40;
    pPart->r = 0x40;
    return pPart;
}

BattleModelPart* BattleCreateModelPart(void) {
    HeapSetCurrentContentType(1);
    return BattleInitModelPart(HeapAlloc(sizeof(BattleModelPart), 0));
}

void BattleFreeModelPart(BattleModelPart* pPart) {
    if (pPart->pPackets[0] != NULL) {
        HeapDelayedFree(pPart->pPackets[0], 2);
    }
    ModelPartFreeLightData(pPart->pModelPart);
}
void BattleLoadImageWithTpageClut(void* pImg) {
    if (g_BattleTpageX > 0) {
        ModelLoadImageList(pImg, 1, g_BattleTpageX, g_BattleTpageY, 1, g_BattleClutX, g_BattleClutY);
    } else {
        ModelLoadImageList(pImg, 0, 0, 0, 0, 0, 0);
    }
}

void BattleSetNodeColor(BattleModelNode* pNode, s32 r, s32 g, s32 b) {
    pNode->payload.pModelPart->r = r;
    pNode->payload.pModelPart->g = g;
    pNode->payload.pModelPart->b = b;
    pNode->payload.pModelPart->flags |= BATTLE_MODEL_PART_OWN_COLOR;
}

void BattleClearNodeColor(BattleModelNode* pNode) {
    BattleModelPart* pPart = pNode->payload.pModelPart;

    pPart->flags &= ~BATTLE_MODEL_PART_OWN_COLOR;
}

void BattleSetTpage(s16 x, s16 y) {
    g_BattleTpageX = x;
    g_BattleTpageY = y;
}

void BattleSetClut(s16 x, s16 y) {
    g_BattleClutX = x;
    g_BattleClutY = y;
}

void BattleSetTpageAndClut(s16 x, s16 y, s16 clutX, s16 clutY) {
    g_BattleTpageX = x;
    g_BattleTpageY = y;
    g_BattleClutX = clutX;
    g_BattleClutY = clutY;
}

void BattleClearTpageAndClut(void) {
    g_BattleClutX = -1;
    g_BattleTpageX = -1;
}
void BattleAttachModelPart(BattleModelPart* pPart, ModelPart* pModelPart) {
    pPart->pModelPart = pModelPart;
    pPart->pPoseState = ModelPartCreatePose(pModelPart, 1);
    ModelAllocatePackets(pPart->pModelPart, &pPart->pPackets[0], &pPart->pPackets[1]);
    if (g_BattleTpageX >= 0) {
        ModelPacketSetTexPageOverride(GetTPage(0, 1, g_BattleTpageX, g_BattleTpageY) & 0xFFFF);
    }
    if (g_BattleClutX >= 0) {
        ModelPacketSetBaseClut(g_BattleClutX, g_BattleClutY);
    }
    ModelInitializePacket(pPart->pModelPart, pPart->pPackets[0], 2);
    BattleCopyWords(pPart->pPackets[1], pPart->pPackets[0], pPart->pModelPart->unk20[1].modelPacketSize);
    pPart->flags |= 0x2;
}
BattleLight* BattleCreateLight(void) {
    BattleLight* pLight;

    HeapSetCurrentContentType(0xB);
    pLight = HeapAlloc(sizeof(BattleLight), 0);
    pLight->dirZ = 0x10;
    pLight->dirY = 0x10;
    pLight->dirX = 0x10;
    pLight->b = 0;
    pLight->g = 0;
    pLight->r = 0;
    return pLight;
}
void BattleFreeLight(void* pData) {
    HeapFree(pData);
}

BattleOrderingTablePair* BattleCreateOrderingTablePair(u16 count) {
    BattleOrderingTablePair* pBuffer;
    s32 i;

    HeapSetCurrentContentType(0xC);
    pBuffer = HeapAlloc(sizeof(BattleOrderingTablePair), 0);
    HeapSetCurrentContentType(0xC);
    pBuffer->pOt[0] = HeapAlloc(count * 2 * sizeof(u_long), 0);
    pBuffer->pOt[1] = pBuffer->pOt[0] + count;
    pBuffer->flags = 1;
    pBuffer->depthShift = 0xE;
    pBuffer->unk0 = 0;
    pBuffer->count = count;
    pBuffer->pOtLast[0] = &pBuffer->pOt[0][count - 1];
    pBuffer->pOtLast[1] = &pBuffer->pOt[1][count - 1];
    i = 1;
    if (count != i) {
        while (i != count) {
            i <<= 1;
            if (i > 0x4000) {
                pBuffer->depthShift = 0xE;
                break;
            }
            pBuffer->depthShift--;
        }
    }
    return pBuffer;
}

void BattlingNoOp(void) {
}

void BattleFreeOrderingTablePair(BattleOrderingTablePair* pTables) {
    HeapDelayedFree(pTables->pOt[0], 3);
    HeapFree(pTables);
}

BattleLightGroup* BattleCreateLightGroup(BattleOrderingTablePair* pTables) {
    BattleLightGroup* pGroup;
    BattleModelNode* pNode0;
    BattleModelNode* pNode1;
    BattleModelNode* pNode2;
    BattleModelNode* pNode3;
    BattleLight* pLight1;
    BattleLight* pLight2;
    BattleModelNode* pLightNode1;
    BattleModelNode* pLightNode2;
    BattleModelNode* pLightNode3;

    HeapSetCurrentContentType(9);
    pGroup = HeapAlloc(sizeof(BattleLightGroup), 0);
    pNode0 = &pGroup->nodes[0];
    pNode1 = &pGroup->nodes[1];
    pNode2 = &pGroup->nodes[2];
    pNode3 = &pGroup->nodes[3];
    pGroup->unk0 = 0;
    pGroup->pCameraNode = pNode0;
    pGroup->pLightNodes[0] = pNode1;
    pGroup->pLightNodes[1] = pNode2;
    pGroup->pLightNodes[2] = pNode3;
    BattleResetObject(pNode0);
    BattleResetObject(pNode1);
    BattleResetObject(pNode2);
    BattleResetObject(pNode3);
    BattleSetNodeLight(pGroup->pLightNodes[0], BattleCreateLight());
    BattleSetNodeLight(pGroup->pLightNodes[1], BattleCreateLight());
    BattleSetNodeLight(pGroup->pLightNodes[2], BattleCreateLight());
    pLightNode1 = pGroup->pLightNodes[0];
    pLightNode2 = pGroup->pLightNodes[1];
    pLightNode3 = pGroup->pLightNodes[2];
    pLightNode3->position.vy = -2;
    pLightNode2->position.vy = -2;
    pLightNode1->position.vy = -2;
    pGroup->pLightNodes[0]->position.vx = 0;
    pGroup->pLightNodes[0]->position.vz = 1;
    pGroup->pLightNodes[1]->position.vx = -1;
    pGroup->pLightNodes[1]->position.vz = -1;
    pGroup->pLightNodes[2]->position.vx = 1;
    pGroup->pLightNodes[2]->position.vz = -1;
    pLight1 = pGroup->pLightNodes[0]->payload.pLight;
    pLight1->b = 0x800;
    pLight1->g = 0x800;
    pLight1->r = 0x800;
    pLight2 = pGroup->pLightNodes[1]->payload.pLight;
    pLight2->b = 0;
    pLight2->g = 0;
    pLight2->r = 0;
    *pGroup->pLightNodes[2]->payload.pLight = *pGroup->pLightNodes[1]->payload.pLight;
    pGroup->pOrderingTables = pTables;
    pGroup->b = 0;
    pGroup->g = 0;
    pGroup->r = 0;
    pGroup->b = 0x10;
    pGroup->g = 0x10;
    pGroup->r = 0x10;
    BattleSetModelLights(pGroup->pLightNodes);
    return pGroup;
}

void BattleFreeLightGroup(BattleLightGroup* pGroup) {
    HeapFree(pGroup->nodes[1].payload.pLight);
    HeapFree(pGroup->nodes[2].payload.pLight);
    HeapFree(pGroup->nodes[3].payload.pLight);
    BattleFreeOrderingTablePair(pGroup->pOrderingTables);
    HeapFree(pGroup);
}
