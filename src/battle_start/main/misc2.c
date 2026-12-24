#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "main/game.h"
#include "field/actor.h"
#include "system/memory.h"
#include "system/animation.h"
#include "system/archive.h"
#include "system/temp_stack.h"
#include "battle/state.h"
#include "battle/scene.h"
#include "battle/script.h"
#include "battle/model.h"
#include "battle/menu.h"
#include "battle/actor.h"

extern u8 g_TaskHeapAllocFlags;
extern void* memcpy(u_char* pDst, u_char* pSrc, int size);
extern void* g_BattleSceneResources;

// Enemy actor ids, which also count the encounter's enemy entries.
#define BATTLE_START_ENEMY_ID_COUNT 8
// Party actor ids have a sprite of their own.
#define BATTLE_START_PARTY_ID_COUNT 0x11
// The texture offsets below this are the number of an earlier entry to share with.
#define BATTLE_START_SHARED_COUNT 8
// VRAM: where the enemy textures start and end, and where the party's go.
#define BATTLE_START_ENEMY_TEX_X 0x140
#define BATTLE_START_PARTY_TEX_X 0x100
#define BATTLE_START_PARTY_TEX_Y 0x1C0
#define BATTLE_START_TEX_X_END 0x2C0
// Animations the sprites are started with.
#define BATTLE_START_ANIM_APPEAR 1
#define BATTLE_START_ANIM_STAND 0x17
// The frames the party stands landed before the battle goes on.
#define BATTLE_START_SETTLE_FRAMES 0x10

// The task that loads the party and the enemies over several frames.
typedef struct {
    /* 0x00 */ WorkListEntry entry;
    /* 0x1C */ u8 unk1C[4];
    /* 0x20 */ u8* pEnemyFile; // the encounter's actor file
    /* 0x24 */ SpriteAnimPackageFileHeader* pAnimPackage;
    /* 0x28 */ u8* pImages;
    /* 0x2C */ SoundFile* pSounds;
    /* 0x30 */ StreamDataQueueEntry actorQueue[4];
    /* 0x50 */ StreamDataQueueEntry commonQueue[4];
    /* 0x70 */ u8 unk70[0x20];
    /* 0x90 */ s32 waitFrames;
} BattleStartLoadTask; // Size: 0x94

// One enemy of the encounter's actor file.
typedef struct {
    /* 0x0 */ s32 fileOffset;    // the sprite's animation file, or the model's parts
    /* 0x4 */ u32 textureOffset; // its texture; below 8, the entry whose textures it shares
    /* 0x8 */ u8 isModel;
    /* 0x9 */ u8 unk9[2];
    /* 0xB */ u8 clut; // of a sprite
} BattleStartEnemyEntry; // Size: 0xC

typedef struct {
    /* 0x0 */ u8 count;
    /* 0x1 */ u8 texturePages; // how many 64-pixel pages lie before the enemies' own
    /* 0x2 */ u8 unk2[2];
    /* 0x4 */ s32 size;
    /* 0x8 */ BattleStartEnemyEntry entries[1]; // count of them, then their data
} BattleStartEnemyFile;

// Per party actor id: its animation file, and what its animation state record starts with.
typedef struct {
    /* 0x0 */ s32 fileIndex;
    /* 0x4 */ s32 animStateValue;
} BattleStartActorFile; // Size: 0x8

extern BattleStartActorFile g_BattleStartActorFiles[];
extern u8 g_BattleStartActorTextureWidths[];
extern u16 g_BattleStartPartyTextureX;
extern u32* g_BattleStartImageList;
extern u8* g_BattleEnemyData;

extern void BattleCreateActor(s32 slot, u16 flags, void* pPartBuffer, void* pModelBuffer, s16 textureX,
                              s16 textureY, s16 clutX, s16 clutY, s16* pSpawnPos);
extern void BattleCreateModelActorSprite(u32 slot);
extern AnimTask* BattleCreateAnimTask(void* pAnimFile, s32 clutX, s32 clutY, s32 texX, s32 texY, s32 unk5,
                                      s32 posX, s32 posY, s32 posZ, s32 animId, s32 direction, s32 unused1,
                                      s32 unused2, s32 clut);
extern void SpriteSetPositionXZ(SpriteData* pSpriteData, s16 x, s16 z);
extern void SpriteSetDirection(SpriteData* pSpriteData, s16 direction);
extern s32 SpriteGetPositionX(SpriteData* pSpriteData);
extern s16 SoundGetPendingSpuCommandType(s32 flags);
extern int ModelLoadImageList(u32* pData, s16 mode, s16 x, s16 y, s16 clutMode, s16 clutX, s16 clutY);
extern void BattleEnableActorShadows(void);

void BattleStartLoadEnemyActors(BattleStartEnemyFile* pFile);
void BattleStartCreateEnemySprites(BattleStartEnemyFile* pFile);
void BattleStartCreateSlotSprite(s32 slot, s32 bufferIndex, s32 animId);
void BattleStartQueuePartyFiles(StreamDataQueueEntry* pQueue);
void BattleStartQueuePartyGears(void);
void BattleStartCreatePartySprites(void);
void BattleStartWaitPartyLanded(void* pEntry);
void BattleStartWaitActorLoads(void* pEntry);
void BattleStartWaitSounds(void* pEntry);
void BattleStartUploadImages(void);
void BattleStartInitCommonFiles(void* pEntry);
void BattleStartQueueCommonFiles(void* pEntry);
void BattleStartCreateEnemies(void* pEntry);
void BattleStartAllocLoadTask(u8* pEnemyFile);

// Starts the task that loads the battle's actors.
void BattleStartSpawnLoadTask(u8* pEnemyFile) {
    g_TaskHeapAllocFlags = 1;
    BattleStartAllocLoadTask(pEnemyFile);
    g_TaskHeapAllocFlags = 0;
}

// Creates every enemy of the encounter's actor file: a model, or the animation
// file and palette a sprite is created from later.
void BattleStartLoadEnemyActors(BattleStartEnemyFile* pFile) {
    s16 texColumns[16]; // where each sprite texture was uploaded
    s32 actorIds[BATTLE_ACTOR_SLOT_COUNT];
    RECT unused; // retail's frame has 8 bytes nothing reads
    s32 count;
    s32 entry;
    s32 texCount;
    s32 slot;
    s32 dataBase; // where the actor file would start if g_BattleEnemyData were its end
    BattleStartEnemyEntry* pEntry;
    BattleStartEnemyEntry* pOther;
    s32 enemy;
    s32 i;
    s32 j;
    s32 k;
    u32 actor;
    s32 model;
    s32 shares;
    s32 mode;
    s32 texX;
    s32 texture;
    s32 headerSize;

    texCount = 0;
    slot = MAX_PARTY_MEMBERS;
    for (texX = 0; texX != BATTLE_ACTOR_SLOT_COUNT; texX++) {
        actorIds[texX] = g_BattleStateWork.slots[texX].actorId;
    }
    texX = (pFile->texturePages << 6) + BATTLE_START_ENEMY_TEX_X;
    count = pFile->count;
    headerSize = count * sizeof(BattleStartEnemyEntry) + 8;
    g_BattleEnemyData = HeapAlloc(pFile->size - headerSize, 0);
    memcpy(g_BattleEnemyData, (u8*)pFile + headerSize, pFile->size - headerSize);
    pEntry = pFile->entries;
    dataBase = (s32)g_BattleEnemyData - headerSize;
    for (entry = 0; entry != count; entry++) {
        if (pEntry->isModel != 0) {
            if (pEntry->textureOffset < BATTLE_START_SHARED_COUNT) {
                continue;
            }
            model = 0;
            enemy = slot - MAX_PARTY_MEMBERS;
            g_BattleStateWork.partyBuffers[slot].pBuffer = NULL;
            texX += 0x40;
            for (j = MAX_PARTY_MEMBERS, shares = 0; j != BATTLE_ACTOR_SLOT_COUNT; j++) {
                if (enemy == actorIds[j]) {
                    shares++;
                }
            }
            // Later models with this one's textures stand in as this one.
            for (j = entry + 1, pOther = pEntry + 1; j != count; j++, pOther++) {
                if (pOther->isModel != 0 && pOther->textureOffset == entry) {
                    for (k = MAX_PARTY_MEMBERS; k != BATTLE_ACTOR_SLOT_COUNT; k++) {
                        if (j == actorIds[k]) {
                            actorIds[k] = enemy;
                            shares++;
                        }
                    }
                }
            }
            for (i = MAX_PARTY_MEMBERS; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
                if (actorIds[i] < BATTLE_START_ENEMY_ID_COUNT && actorIds[i] == enemy) {
                    actor = i;
                    if (actor != 0) {
                        mode = shares >= 2 ? BATTLE_CREATE_KEEP_MODEL_BUFFER : 0;
                        if (model != 0) {
                            mode = BATTLE_CREATE_SHARED_MODEL | BATTLE_CREATE_KEEP_MODEL_BUFFER | BATTLE_CREATE_RESOLVED_PARTS;
                            if (shares == model + 1) {
                                mode = BATTLE_CREATE_SHARED_MODEL | BATTLE_CREATE_RESOLVED_PARTS;
                            }
                        }
                        mode |= BATTLE_CREATE_NO_MODEL_SOURCE;
                        BattleCreateActor(actor, mode, (void*)(pEntry->fileOffset + dataBase),
                                          (void*)(pEntry->textureOffset + (s32)pFile), texX - 0x40, 0x100, 0,
                                          actor - (model - 0x1C0), NULL);
                        model++;
                        BattleCreateModelActorSprite(actor);
                    }
                }
            }
        } else {
            if (pEntry->textureOffset < BATTLE_START_SHARED_COUNT) {
                texture = pEntry->textureOffset;
            } else {
                GfxLoadClutsAccelerated((void*)(pEntry->textureOffset + (s32)pFile), texX, 0x100);
                texture = texCount++;
                texColumns[texture] = texX;
                texX += SpriteGetPositionX((SpriteData*)(pEntry->textureOffset + (s32)pFile)) << 6;
                if (texX > BATTLE_START_TEX_X_END) {
                    texX = 0;
                }
            }
            g_BattleStateWork.partyBuffers[slot].pBuffer = (void*)(pEntry->fileOffset + dataBase);
            g_BattleStateWork.partyBuffers[slot].texY = 0x100;
            g_BattleStateWork.partyBuffers[slot].texX = texColumns[texture];
            g_BattleStateWork.partyBuffers[slot].clut = pEntry->clut;
        }
        pEntry++;
        slot++;
    }
}

// Creates the sprite of every enemy slot that has no model.
void BattleStartCreateEnemySprites(BattleStartEnemyFile* pFile) {
    s32 i;
    s32 id;

    for (i = MAX_PARTY_MEMBERS; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        id = g_BattleStateWork.slots[i].actorId;
        if (id < BATTLE_START_ENEMY_ID_COUNT) {
            id += MAX_PARTY_MEMBERS;
            if (g_BattleStateWork.partyBuffers[id].pBuffer != NULL) {
                BattleStartCreateSlotSprite(i, id, BATTLE_START_ANIM_APPEAR);
            }
        }
    }
}

// Creates a slot's sprite from the animation file of the given buffer and places it.
void BattleStartCreateSlotSprite(s32 slot, s32 bufferIndex, s32 animId) {
    AnimTask* pTask;
    SpriteData* pSprite;
    s16 facing;

    pTask = BattleCreateAnimTask(g_BattleStateWork.partyBuffers[bufferIndex].pBuffer, 0, slot + 0x1C0,
                                 g_BattleStateWork.partyBuffers[bufferIndex].texX,
                                 g_BattleStateWork.partyBuffers[bufferIndex].texY, 0x20, 0, 0, 0, animId, 0, 0, 0,
                                 g_BattleStateWork.partyBuffers[bufferIndex].clut);
    pSprite = pTask->task1.pData;
    ((SVEC2*)pSprite->pVramData)[1].y = g_BattleStateWork.partyBuffers[bufferIndex].texY;
    ((SVEC2*)pSprite->pVramData)[1].x = g_BattleStateWork.partyBuffers[bufferIndex].texX;
    *(SVEC2*)&pSprite->pAnimState->texX = ((SVEC2*)pSprite->pVramData)[1];
    g_BattleStateWork.slotSprites[slot] = pTask->task1.pData;
    g_BattleStateWork.slotTasks[slot] = pTask;
    SPRITE_SLOT(pSprite) = slot;
    SpriteSetPositionXZ(pSprite, g_BattleStateWork.slots[slot].x, g_BattleStateWork.slots[slot].z);
    facing = (g_BattleStateWork.slots[slot].sideFlag != 0) << 11;
    SpriteSetFacing(pSprite, facing);
    SpriteSetDirection(pSprite, facing);
    if (g_BattleStateWork.slots[slot].flags != 0) {
        pSprite->animScriptWaitTimer = 0;
    }
}

// Queues the animation files of the party slots that fight on foot.
void BattleStartQueuePartyFiles(StreamDataQueueEntry* pQueue) {
    s32 i;
    s32 count;
    s32 id;
    s32 fileIndex;
    u8* pData;

    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_RESOURCES, 1);
    for (i = 0, count = 0; i != MAX_PARTY_MEMBERS; i++) {
        id = g_BattleStateWork.slots[i].actorId;
        if (id < BATTLE_START_PARTY_ID_COUNT && g_BattleStateWork.slots[i].isGear == 0) {
            fileIndex = g_BattleStartActorFiles[id].fileIndex;
            pQueue[count].archiveIndex = fileIndex;
            pData = HeapAlloc(ArchiveDecodeAlignedSize(fileIndex), 0);
            pQueue[count].pData = pData;
            count++;
            g_BattleStateWork.partyBuffers[i].pBuffer = pData;
            g_BattleStateWork.partyBuffers[i].clut = 0;
        }
    }
    pQueue[count].archiveIndex = 0;
    pQueue[count].pData = NULL;
    ArchiveStartStreamQueue(pQueue, 0, 0);
}

// Queues the loads of the party slots that start in their gears.
void BattleStartQueuePartyGears(void) {
    s32 i;
    s32 id;

    for (i = 0; i != MAX_PARTY_MEMBERS; i++) {
        id = g_BattleStateWork.slots[i].actorId;
        if (id < BATTLE_START_PARTY_ID_COUNT && g_BattleStateWork.slots[i].isGear != 0) {
            BattleQueueActorSlotLoad(i);
        }
    }
}

// Creates the sprites of the party slots that fight on foot.
void BattleStartCreatePartySprites(void) {
    s32 i;
    s32 id;
    SpriteData* pSprite;

    for (i = 0; i != MAX_PARTY_MEMBERS; i++) {
        id = g_BattleStateWork.slots[i].actorId;
        if (id < BATTLE_START_PARTY_ID_COUNT && g_BattleStateWork.slots[i].isGear == 0) {
            g_BattleStateWork.partyBuffers[i].texY = BATTLE_START_PARTY_TEX_Y;
            g_BattleStateWork.partyBuffers[i].texX = g_BattleStartPartyTextureX + BATTLE_START_PARTY_TEX_X;
            g_BattleStartPartyTextureX += g_BattleStartActorTextureWidths[id];
            BattleStartCreateSlotSprite(i, i, BATTLE_START_ANIM_APPEAR);
            pSprite = g_BattleStateWork.slotSprites[i];
            pSprite->pAnimState->stepYOverride = g_BattleStartActorFiles[id].animStateValue;
            HeapFree(pSprite->pBase->pFramesData);
            pSprite->pBase->pFramesData = HeapAlloc(0x300, 0);
        }
    }
    if (g_BattleStageIndex == 0) {
        for (i = 0; i != MAX_PARTY_MEMBERS; i++) {
            pSprite = g_BattleStateWork.slotSprites[i];
            if (pSprite != NULL) {
                BattleActorUpdateGroundHeightAndTriangle((BattleActorSprite*)pSprite);
                pSprite->targetX = pSprite->position.x >> 16;
                pSprite->targetY = pSprite->position.y >> 16;
                pSprite->targetZ = pSprite->position.z >> 16;
                SpritePlayAnimation(pSprite, BATTLE_START_ANIM_STAND);
            }
        }
    }
}

// Ends the load once every party sprite has landed and stood a while.
void BattleStartWaitPartyLanded(void* pEntry) {
    BattleStartLoadTask* pTask = (BattleStartLoadTask*)pEntry;
    BattleActorSprite* pSprite;
    s32 i;

    if (pTask->waitFrames == 0) {
        for (i = 0; i != MAX_PARTY_MEMBERS; i++) {
            if (g_BattleStateWork.slots[i].isGear == 0) {
                pSprite = (BattleActorSprite*)g_BattleStateWork.slotSprites[i];
                if (pSprite != NULL && pSprite->position.parts.yWhole != pSprite->groundY) {
                    return;
                }
            }
        }
        g_BattleStateWork.unk8DA8 = 1;
        TimerWorkListDeleteTask(pEntry);
    } else {
        pTask->waitFrames--;
    }
}

void BattleStartWaitActorLoads(void* pEntry) {
    BattleStartLoadTask* pTask = (BattleStartLoadTask*)pEntry;
    if (g_BattlePendingActorTaskCount == 0) {
        pTask->waitFrames = BATTLE_START_SETTLE_FRAMES;
        TimerWorkListSetTaskCallback(pEntry, BattleStartWaitPartyLanded);
    }
}

void BattleStartWaitSounds(void* pEntry) {
    BattleStartLoadTask* pTask = (BattleStartLoadTask*)pEntry;
    if (SoundGetPendingSpuCommandType(0) == 0) {
        HeapFree(pTask->pImages);
        BattleStartQueuePartyGears();
        TimerWorkListSetTaskCallback(pEntry, BattleStartWaitActorLoads);
    }
}

// Uploads the battle's images, on a stack of its own.
void BattleStartUploadImages(void) {
    u8* pStack;

    pStack = HeapAlloc(0x2000, 1);
    SetTempStack(pStack + 0x1F00);
    ModelLoadImageList(g_BattleStartImageList, 0, 0, 0, 0, 0, 0);
    DrawSync(0);
    ResetTempStack();
    HeapFree(pStack);
}

void BattleStartInitCommonFiles(void* pEntry) {
    BattleStartLoadTask* pTask = (BattleStartLoadTask*)pEntry;
    SVEC2 tex;
    SVEC2 clut;

    if (ArchiveDataSync() == 0) {
        g_BattleStartImageList = (u32*)pTask->pImages;
        BattleStartUploadImages();
        tex.x = 0x380;
        tex.y = 0;
        clut.x = 0;
        clut.y = 0x1D1;
        SpriteSetupAnimPackage(g_SpriteAnimPackageDirs5, pTask->pAnimPackage, tex, clut, 0);
        SoundAddSedsEntry(pTask->pSounds);
        g_BattleSoundBankMain = pTask->pSounds;
        TimerWorkListSetTaskCallback(pEntry, BattleStartWaitSounds);
        BattleEnableActorShadows();
    }
}

void BattleStartQueueCommonFiles(void* pEntry) {
    BattleStartLoadTask* pTask = (BattleStartLoadTask*)pEntry;
    StreamDataQueueEntry* pQueue;
    s32 busy;

    busy = ArchiveDataSync();
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_RESOURCES, 0);
    if (busy == 0) {
        pQueue = pTask->commonQueue;
        BattleStartCreatePartySprites();
        pTask->pImages = pQueue[0].pData = HeapAlloc(ArchiveDecodeAlignedSize(1), 1);
        pQueue[0].archiveIndex = 1;
        g_BattleSceneResources = pTask->pAnimPackage = pQueue[1].pData =
            HeapAlloc(ArchiveDecodeAlignedSize(2), 0);
        pQueue[1].archiveIndex = 2;
        pTask->pSounds = pQueue[2].pData = HeapAlloc(ArchiveDecodeAlignedSize(3), 0);
        pQueue[2].archiveIndex = 3;
        pQueue[3].pData = NULL;
        pQueue[3].archiveIndex = 0;
        ArchiveStartStreamQueue(pQueue, 0, 0);
        TimerWorkListSetTaskCallback(pEntry, BattleStartInitCommonFiles);
    }
}

void BattleStartCreateEnemies(void* pEntry) {
    BattleStartLoadTask* pTask = (BattleStartLoadTask*)pEntry;
    u8* pStack;

    if (ArchiveDataSync() == 0) {
        pStack = HeapAlloc(0x4000, 1);
        SetTempStack(pStack + 0x3FFC);
        BattleStartLoadEnemyActors((BattleStartEnemyFile*)pTask->pEnemyFile);
        BattleStartCreateEnemySprites((BattleStartEnemyFile*)pTask->pEnemyFile);
        ResetTempStack();
        HeapFree(pStack);
        DrawSync(0);
        HeapFree(pTask->pEnemyFile);
        TimerWorkListSetTaskCallback(pEntry, BattleStartQueueCommonFiles);
        BattleStartQueuePartyFiles(pTask->actorQueue);
    }
}

void BattleStartAllocLoadTask(u8* pEnemyFile) {
    BattleStartLoadTask* pTask;

    pTask = (BattleStartLoadTask*)TimerWorkListAllocateTask(NULL, sizeof(BattleStartLoadTask) - sizeof(WorkListEntry));
    TimerWorkListSetTaskCallback(&pTask->entry, BattleStartCreateEnemies);
    pTask->pEnemyFile = pEnemyFile;
}
