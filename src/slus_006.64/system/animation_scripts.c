#include "common.h"
#include "system/sprite.h"
#include "system/animation.h"
#include "system/memory.h"
#include "system/model.h"
#include "system/sound.h"
#include "system/temp_stack.h"
#include "battle/state.h"
#include "system/graphics.h"

// The heap block the image upload's stack runs in, and the stack's top within it
#define SPRITE_UPLOAD_STACK_SIZE 0x2000
#define SPRITE_UPLOAD_STACK_TOP 0x1F00

extern void ModelLoadImageList(void* pImg, int arg1, int x, int y, int arg4, int arg5, int arg6);
extern u8 g_GfxPauseLettersCompressed[];
// What SpriteUploadScriptImages uploads and where; SpriteAnimScriptExecCommand sets them.
void* g_SpriteScriptImages;
s16 g_SpriteScriptImagesX;
s16 g_SpriteScriptImagesY;

void GraphicsDrawPauseLetters(int x, int y) {
    void* pImg;

    pImg = LZSSHeapDecompress(g_GfxPauseLettersCompressed, 0);
    ModelLoadImageList(pImg, 1, x, y, 0, 0, 0);
    DrawSync(0);
    HeapFree(pImg);
}

void SpriteUploadScriptImages(void) {
    u8* pBuffer;

    pBuffer = HeapAlloc(SPRITE_UPLOAD_STACK_SIZE, 1);
    SetTempStack(pBuffer + SPRITE_UPLOAD_STACK_TOP);
    ModelLoadImageList(g_SpriteScriptImages, 1, g_SpriteScriptImagesX, g_SpriteScriptImagesY, 0, 0, 0);
    ResetTempStack();
    HeapFree(pBuffer);
}

/*
Matches on GCC 2.7.2-970404, ASPSX 2.67
Co-Authored-By: eagleflo <eagleflo@users.noreply.github.com>
*/
void* AnimScriptResolveVariablePointer(SpriteData* pSpriteData, u8* pIndex) {
    u8 index = *pIndex;
    if (!(index & 0x80)) {
        s32 signedIndex = (s8)index;
        return &pSpriteData->stack[(s8)pSpriteData->stackIndex + signedIndex];
    }
    return &pSpriteData->pScriptVariables[index & 0x7F];
}

// The 16-bit displacement a script instruction carries, signed from its second byte (the
// original spells the sign extension both ways).
#define SCRIPT_S16_AT(p) ((s32)((p)[0] | (s16)((p)[1] << 8)))
#define SCRIPT_WORD_AT(p) ((p)[0] | (s8)(p)[1] << 8)
// The 24-bit one, signed from its third byte.
#define SCRIPT_S24_AT(p) (((s8)(p)[2] << 16) + ((p)[1] << 8) + (p)[0])


// SpriteDataI1 of a sprite of type 2: a model, whose colour follows its pointers.
typedef struct {
    /* 0x00 */ SVEC rotation;
    /* 0x06 */ SVEC scale;
    /* 0x0C */ MATRIX transformMatrix;
    /* 0x2C */ void* pPacket;
    /* 0x30 */ void* pPacketCopy;
    /* 0x34 */ ModelPart* pModelPart;
    /* 0x38 */ s16 red;
    /* 0x3A */ s16 green;
    /* 0x3C */ s16 blue;
} SpriteModelBase;

// SpriteDataI1.offsetX/offsetY as the pair a frame change copies.
typedef struct {
    /* 0x0 */ u8 x;
    /* 0x1 */ u8 y;
} SpriteOffset;

extern SpriteData* g_BattleActorList[];

extern void* memcpy(u_char* pDst, u_char* pSrc, int size);
extern void SpriteSetDirection(SpriteData* pSpriteData, s16 direction);
extern void ModelPacketSetBaseTexPage(s16 x, s16 y);
// in the battle overlay
extern void BattleShadeModelPrims(ModelPart* pModelPart, void* pPacket, void* pPacketCopy, s32 red, s32 green, s32 blue);

// The sprite's position in whole units.
#define SET_VEC_TO_SPRITE(pVec, pSprite)         \
    (pVec)->vx = (pSprite)->position.x >> 16;    \
    (pVec)->vy = (pSprite)->position.y >> 16;    \
    (pVec)->vz = (pSprite)->position.z >> 16

// Run one opcode of a sprite's animation script: every opcode that neither moves the script
// pointer nor waits. The interpreters (SpriteAnimScriptRun, battle's BattleRunAnimScript) handle those
// and pass the rest on, with pArgs at the instruction's operands.
void SpriteAnimScriptExecCommand(SpriteData* pSpriteData, u8 code, u8* pArgs) {
    SVECTOR vec;
    VECTOR out;
    SVECTOR rotation;
    MATRIX mtx;
    DVECTOR self;
    DVECTOR target;
    long flag;
    SpriteData* pOther;

    switch (code) {
    case ANIM_SCRIPT_CMD_SET_MODEL_TEX_PAGE: {
        SpriteAnimPackage* pPackage;

        pPackage = pSpriteData->pVramData;
        ModelPacketSetBaseTexPage(pPackage->tex.x, pPackage->tex.y);
        break;
    }
    case ANIM_SCRIPT_CMD_SET_SIGNAL:
        if (SPRITE_BITS(pSpriteData)->hasFieldAnimState == 1) {
            pSpriteData->pAnimState->signal = pArgs[0];
        }
        break;
    case ANIM_SCRIPT_CMD_SET_SIGNAL_WIDE:
        if (SPRITE_BITS(pSpriteData)->hasFieldAnimState == 1) {
            s32 value;

            value = SCRIPT_S16_AT(pArgs);
            pSpriteData->pAnimState->signal = value;
        }
        break;
    case ANIM_SCRIPT_CMD_APPLY_MOVEMENT_STEPS: {
        s32 i;

        i = pArgs[0];
        i /= g_AnimScriptExtraTicks + 1;
        while (--i != -1) {
            SpriteApplyMovementStep(pSpriteData);
        }
        break;
    }
    case ANIM_SCRIPT_CMD_PLAY_SPRITE_SOUND: {
        SoundFile* pBank;

        pBank = (SoundFile*)pSpriteData->pSedsFile;
        if (pBank != NULL) {
            SoundPlaySoundEffectOnFreePair(pArgs[0] | (pBank->sedId << 16));
        }
        break;
    }
    case ANIM_SCRIPT_CMD_PLAY_BATTLE_SOUND:
        if (g_BattleSoundBankMain != NULL) {
            SoundPlaySoundEffectOnFreePair(pArgs[0] | (g_BattleSoundBankMain->sedId << 16));
        }
        break;
    case ANIM_SCRIPT_CMD_SET_VARIABLE_BASE:
        pSpriteData->pScriptVariables = (u8*)pSpriteData->pSpriteBytecode + ((s16)(pArgs[1] << 8) | pArgs[0]);
        break;
    case ANIM_SCRIPT_CMD_FACE_TARGET: {
        s32 angle;

        pOther = pSpriteData->pTargetEntitySprite;
        self.vx = pSpriteData->position.x >> 16;
        self.vy = pSpriteData->position.z >> 16;
        target.vx = pOther->position.x >> 16;
        target.vy = pOther->position.z >> 16;
        angle = SpriteComputeAngleFromPoints(target, self);
        SpriteSetDirection(pSpriteData, angle);
        SpriteSetFacing(pSpriteData, angle);
        break;
    }
    case ANIM_SCRIPT_CMD_SET_MODEL_HEADING_FROM_LINKED:
        pOther = pSpriteData->pLinkedSprite;
        if (pSpriteData->type == SPRITE_TYPE_MODEL) {
            pSpriteData->pBase->rotation.y = pOther->direction;
            pSpriteData->transformDirty = 1;
        }
        break;
    case ANIM_SCRIPT_CMD_WAIT: {
        s32 frames;

        if (pArgs[0] & 0x80) {
            frames = (pArgs[0] & 0x7F) + 1;
            g_WorkListCurTimer = frames;
        } else {
            frames = pArgs[0] + 1;
            frames = frames * SPRITE_BITS(pSpriteData)->speed / ANIM_SCRIPT_SPEED_SCALE;
            if (frames == 0) {
                frames = 1;
            }
            pSpriteData->animScriptWaitTimer += frames;
        }
        break;
    }
    case ANIM_SCRIPT_CMD_UPLOAD_IMAGES: {
        u8* pStack;
        SpriteAnimPackage* pPackage;
        s32 x;
        s32 y;

        pStack = HeapAlloc(SPRITE_UPLOAD_STACK_SIZE, 0);
        SetTempStack(pStack + SPRITE_UPLOAD_STACK_TOP);
        g_SpriteScriptImages = (void*)(SCRIPT_S24_AT(pArgs) + (s32)pArgs);
        pPackage = pSpriteData->pVramData;
        x = pPackage->tex.x;
        y = pPackage->tex.y;
        g_SpriteScriptImagesX = x;
        g_SpriteScriptImagesY = y;
        SpriteUploadScriptImages();
        ResetTempStack();
        HeapFree(pStack);
        break;
    }
    case ANIM_SCRIPT_CMD_SET_HEIGHT:
        pSpriteData->height = pArgs[0];
        break;
    case ANIM_SCRIPT_CMD_REMOVE_TASKS:
        WorkListsRemoveEntriesForData(pSpriteData->pAnimTask);
        break;
    case ANIM_SCRIPT_CMD_SET_HIDDEN_PLANES:
        pSpriteData->hiddenPlanes = pArgs[0];
        break;
    case ANIM_SCRIPT_CMD_ROTATE_PART_X:
        if (pSpriteData->pBase != NULL) {
            s32 value;
            s32 angle;
            s32 part;

            value = SCRIPT_S16_AT(pArgs);
            angle = (value & 0x1FF) << 3;
            part = ((u16)value >> 9) & 7;
            if ((((u16)value >> 12) & 1) == 0) {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationX += angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.x += angle;
                    pSpriteData->transformDirty = 1;
                }
            } else {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationX = angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.x = angle;
                    pSpriteData->transformDirty = 1;
                }
            }
        }
        break;
    case ANIM_SCRIPT_CMD_ROTATE_PART_Y: {
        s32 word;
        u16 value;
        s32 angle;
        s32 part;

        word = SCRIPT_S16_AT(pArgs);
        value = word;
        if (pSpriteData->pBase != NULL) {
            angle = (value & 0x1FF) << 3;
            part = ((u16)value >> 9) & 7;
            if (SPRITE_BITS(pSpriteData)->mirrored) {
                angle = -angle;
            }
            if ((((u16)value >> 12) & 1) == 0) {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationY += angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.y += angle;
                    pSpriteData->transformDirty = 1;
                }
            } else {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationY = angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.y = angle;
                    pSpriteData->transformDirty = 1;
                }
            }
        }
        break;
    }
    case ANIM_SCRIPT_CMD_ROTATE_PART_Z: {
        s32 word;
        u16 value;
        s32 angle;
        s32 part;

        word = SCRIPT_S16_AT(pArgs);
        value = word;
        if (pSpriteData->pBase != NULL) {
            angle = (value & 0x1FF) << 3;
            part = ((u16)value >> 9) & 7;
            if (SPRITE_BITS(pSpriteData)->mirrored) {
                angle = -angle;
            }
            if ((((u16)value >> 12) & 1) == 0) {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ += angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.z += angle;
                    pSpriteData->transformDirty = 1;
                }
            } else {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.z = angle;
                    pSpriteData->transformDirty = 1;
                }
            }
        }
        break;
    }
    case ANIM_SCRIPT_CMD_SCATTER_ON_GROUND: {
        s32 radius;
        s32 angle;

        radius = rand() & 0xFF;
        radius *= pArgs[0];
        radius >>= 8;
        radius = radius * pSpriteData->scale / 4096;
        angle = rand();
        pSpriteData->position.x += SpriteScaleValue(pSpriteData, rsin(angle)) * radius << 4;
        pSpriteData->position.z -= SpriteScaleValue(pSpriteData, rcos(angle)) * radius << 4;
        break;
    }
    case ANIM_SCRIPT_CMD_SCATTER_IN_SPACE: {
        s32 radius;
        s32 angleX;

        radius = rand() & 0xFF;
        radius *= pArgs[0];
        radius >>= 8;
        radius = radius * pSpriteData->scale / 4096;
        SpriteSetSVec(&vec, SpriteScaleValue(pSpriteData, radius), 0, 0);
        angleX = (s16)rand();
        SpriteSetSVec(&rotation, angleX, rand(), 0);
        SpriteSetIVec3(&out, pSpriteData->position.x >> 16, pSpriteData->position.y >> 16,
                       pSpriteData->position.z >> 16);
        TransMatrix(&mtx, &out);
        SetTransMatrix(&mtx);
        RotMatrix(&rotation, &mtx);
        SetRotMatrix(&mtx);
        RotTransSV(&vec, &vec, &flag);
        pSpriteData->position.x = vec.vx << 16;
        pSpriteData->position.y = vec.vy << 16;
        pSpriteData->position.z = vec.vz << 16;
        break;
    }
    case ANIM_SCRIPT_CMD_SET_POSITION_FROM: {
        u8 mode;
        u8 isRelative;
        s32 part;

        mode = pArgs[0];
        if (mode & ANIM_POSITION_FLAG_SOURCE) {
            isRelative = pSpriteData->ignoresBaseMatrix;
            part = mode & ANIM_POSITION_SOURCE_MASK;
            switch (part) {
            case ANIM_POSITION_BATTLE_SLOT:
                vec.vx = g_BattleStateWork.slots[SPRITE_SLOT(pSpriteData)].x;
                vec.vz = g_BattleStateWork.slots[SPRITE_SLOT(pSpriteData)].z;
                vec.vy = 0;
                break;
            case ANIM_POSITION_SELF_AND_KEEP_TASK:
                ((WorkListEntry*)pSpriteData->pAnimTask)->keptOnOwnerRemoval = 1;
                goto ownPosition;
            case ANIM_POSITION_SELF_AND_RELEASE_TASK:
                ((WorkListEntry*)pSpriteData->pAnimTask)->keptOnOwnerRemoval = 0;
                goto ownPosition;
            case ANIM_POSITION_SCREEN_CENTER:
                ReadGeomOffset(&out.vx, &out.vy);
                vec.vx = (GFX_SCREEN_CENTER_X - out.vx) * 2;
                vec.vy = (GFX_SCREEN_CENTER_Y - out.vy) * 2;
                vec.vz = pSpriteData->position.z >> 16;
                isRelative = 0;
                break;
            case ANIM_POSITION_SELF:
            ownPosition:
                isRelative = 0;
                SET_VEC_TO_SPRITE(&vec, pSpriteData);
                break;
            case ANIM_POSITION_LINKED:
                pOther = pSpriteData->pLinkedSprite;
                isRelative = 0;
                SET_VEC_TO_SPRITE(&vec, pOther);
                break;
            case ANIM_POSITION_ACTING_TOP:
                pOther = g_BattleActingSprite;
                goto offsetBy36;
            case ANIM_POSITION_ACTING_MIDDLE:
                pOther = g_BattleActingSprite;
                goto offsetByMiddle;
            case ANIM_POSITION_ACTING_HALF_HEIGHT:
                pOther = g_BattleActingSprite;
                goto offsetBy38;
            case ANIM_POSITION_ACTING_QUARTER_HEIGHT:
                pOther = g_BattleActingSprite;
                goto offsetByHalf38;
            case ANIM_POSITION_TARGET_TOP:
                pOther = pSpriteData->pTargetEntitySprite;
            offsetBy36:
                SET_VEC_TO_SPRITE(&vec, pOther);
                vec.vy -= pOther->height;
                break;
            case ANIM_POSITION_TARGET_MIDDLE:
                pOther = pSpriteData->pTargetEntitySprite;
            offsetByMiddle:
                SET_VEC_TO_SPRITE(&vec, pOther);
                vec.vy -= (u16)pOther->height - ((u16)pOther->height - (u16)pOther->halfHeight) / 2;
                break;
            case ANIM_POSITION_TARGET_HALF_HEIGHT:
                pOther = pSpriteData->pTargetEntitySprite;
            offsetBy38:
                SET_VEC_TO_SPRITE(&vec, pOther);
                vec.vy -= pOther->halfHeight;
                break;
            case ANIM_POSITION_TARGET_QUARTER_HEIGHT:
                pOther = pSpriteData->pTargetEntitySprite;
            offsetByHalf38:
                SET_VEC_TO_SPRITE(&vec, pOther);
                vec.vy -= pOther->halfHeight - (u16)pOther->halfHeight / 2;
                break;
            case ANIM_POSITION_CAMERA_EYE:
                vec.vx = g_BattleCameraScriptEye.x >> 16;
                vec.vy = g_BattleCameraScriptEye.y >> 16;
                vec.vz = g_BattleCameraScriptEye.z >> 16;
                break;
            case ANIM_POSITION_CAMERA_LOOK_AT:
                vec.vx = g_BattleCameraScriptLookAt.x >> 16;
                vec.vy = g_BattleCameraScriptLookAt.y >> 16;
                vec.vz = g_BattleCameraScriptLookAt.z >> 16;
                break;
            case ANIM_POSITION_ACTING:
                pOther = g_BattleActingSprite;
                goto spritePosition;
            case ANIM_POSITION_TARGET_PART_1:
                part = 0xB;
                goto targetPart;
            case ANIM_POSITION_TARGET_PART_2:
                part = 0xC;
                goto targetPart;
            case ANIM_POSITION_TARGET_PART_3:
                part = 0xD;
                goto targetPart;
            case ANIM_POSITION_LINKED_PART(1):
            case ANIM_POSITION_LINKED_PART(2):
            case ANIM_POSITION_LINKED_PART(3):
            case ANIM_POSITION_LINKED_PART(4):
            case ANIM_POSITION_LINKED_PART(5):
            case ANIM_POSITION_LINKED_PART(6):
            case ANIM_POSITION_LINKED_PART(7):
                pOther = pSpriteData->pLinkedSprite;
                if (pOther == NULL) {
                    break;
                }
                goto spritePart;
            targetPart:
                pOther = pSpriteData->pTargetEntitySprite;
            spritePart:
                if (pOther->pBase != NULL && pOther->type == SPRITE_TYPE_FRAMES) {
                    s32 x;
                    s32 y;

                    if (pOther->pBase->pDirTransforms != NULL) {
                        s32 index;

                        index = part - 0xA;
                        x = (s8)(index + pOther->pBase->pDirTransforms->dirTransforms)->translationX;
                        y = (s8)(index + pOther->pBase->pDirTransforms->dirTransforms)->translationY;
                    } else {
                        x = 0;
                        y = 0;
                    }
                    if (SPRITE_BITS(pOther)->mirrored) {
                        x = -x;
                    }
                    x = x * pOther->scale / 4096;
                    y = y * pOther->scale / 4096;
                    SpriteSetSVec(&vec, x + (pOther->position.x >> 16), y + (pOther->position.y >> 16),
                                  pOther->position.z >> 16);
                }
                break;
            case ANIM_POSITION_ACTING_PART(1):
            case ANIM_POSITION_ACTING_PART(2):
            case ANIM_POSITION_ACTING_PART(3):
            case ANIM_POSITION_ACTING_PART(4):
            case ANIM_POSITION_ACTING_PART(5):
            case ANIM_POSITION_ACTING_PART(6):
            case ANIM_POSITION_ACTING_PART(7):
                pOther = g_BattleActingSprite;
                part -= 0xE;
                goto spritePart;
            case ANIM_POSITION_TARGET:
                pOther = pSpriteData->pTargetEntitySprite;
            spritePosition:
                SET_VEC_TO_SPRITE(&vec, pOther);
                break;
            case ANIM_POSITION_ACTORS_CENTER: {
                s32 count;

                SpriteSetIVec3(&out, 0, 0, 0);
                for (count = 0; (pOther = g_BattleActorList[count]) != NULL; count++) {
                    out.vx += pOther->position.x;
                    out.vy += pOther->position.y;
                    out.vz += pOther->position.z;
                }
                out.vx /= count;
                out.vy /= count;
                out.vz /= count;
                vec.vx = out.vx >> 16;
                vec.vy = out.vy >> 16;
                vec.vz = out.vz >> 16;
                break;
            }
            case ANIM_POSITION_MIDWAY_TO_ACTING:
                pOther = g_BattleActingSprite;
                out.vx = pOther->position.x;
                out.vy = pOther->position.y;
                out.vz = pOther->position.z;
                out.vx += pSpriteData->position.x;
                out.vy += pSpriteData->position.y;
                out.vz += pSpriteData->position.z;
                out.vx /= 2;
                out.vy /= 2;
                out.vz /= 2;
                vec.vx = out.vx >> 16;
                vec.vy = out.vy >> 16;
                vec.vz = out.vz >> 16;
                break;
            case ANIM_POSITION_ACTORS_AND_SELF_CENTER: {
                s32 count;

                SpriteSetIVec3(&out, 0, 0, 0);
                for (count = 0; (pOther = g_BattleActorList[count]) != NULL; count++) {
                    out.vx += pOther->position.x;
                    out.vy += pOther->position.y;
                    out.vz += pOther->position.z;
                }
                count++;
                out.vx += pSpriteData->position.x;
                out.vy += pSpriteData->position.y;
                out.vz += pSpriteData->position.z;
                out.vx /= count;
                out.vy /= count;
                out.vz /= count;
                vec.vx = out.vx >> 16;
                vec.vy = out.vy >> 16;
                vec.vz = out.vz >> 16;
                break;
            }
            case 0x05: {
                s32 count; // never set: the original divides by whatever the register holds

                SpriteSetIVec3(&out, 0, 0, 0);
                out.vx /= count;
                out.vy /= count;
                out.vz /= count;
                vec.vx = out.vx >> 16;
                vec.vy = out.vy >> 16;
                vec.vz = out.vz >> 16;
                break;
            }
            }
            if (isRelative) {
                ApplyMatrixSV(&g_GfxBaseMatrix, &vec, &vec);
                vec.vx += g_GfxBaseMatrix.t[0];
                vec.vy += g_GfxBaseMatrix.t[1];
                vec.vz += g_GfxBaseMatrix.t[2];
            }
            if (mode & ANIM_POSITION_FLAG_TO_TARGET) {
                pSpriteData->targetX = vec.vx;
                pSpriteData->targetY = vec.vy;
                pSpriteData->targetZ = vec.vz;
            } else {
                pSpriteData->position.x = vec.vx << 16;
                pSpriteData->position.y = vec.vy << 16;
                pSpriteData->position.z = vec.vz << 16;
            }
        } else {
            pOther = pSpriteData->pLinkedSprite;
            if (pOther != NULL && pOther->pBase != NULL && pOther->type == SPRITE_TYPE_FRAMES) {
                s32 x;
                s32 y;

                if (pOther->pBase->pDirTransforms != NULL) {
                    y = (s8)(mode + pOther->pBase->pDirTransforms->dirTransforms)->translationY;
                    x = (s8)(mode + pOther->pBase->pDirTransforms->dirTransforms)->translationX;
                } else {
                    x = 0;
                    y = 0;
                }
                if (pOther->flipX) {
                    x = -x;
                }
                y = (y * pOther->scale / 4096) << 16;
                x = (x * pOther->scale / 4096) << 16;
                pSpriteData->position.z = pOther->position.z;
                pSpriteData->position.x = pOther->position.x + x;
                pSpriteData->position.y = pOther->position.y + y;
            }
        }
        break;
    }
    case ANIM_SCRIPT_CMD_VAR_MULTIPLY_VAR: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar *= *(u8*)AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1);
        break;
    }
    case ANIM_SCRIPT_CMD_VAR_DIVIDE_VAR:
    case 0xD5: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar /= *(u8*)AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1);
        break;
    }
    case ANIM_SCRIPT_CMD_VAR_SET_RANDOM: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar = ((rand() & 0xFF) * pArgs[1]) >> 8;
        break;
    }
    case ANIM_SCRIPT_CMD_VAR_ADD: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar += pArgs[1];
        break;
    }
    case ANIM_SCRIPT_CMD_VAR_MULTIPLY: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar *= (s8)pArgs[1];
        break;
    }
    case ANIM_SCRIPT_CMD_VAR_DIVIDE: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar /= (s8)pArgs[1];
        break;
    }
    case ANIM_SCRIPT_CMD_VAR_SHIFT_LEFT: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar <<= (s8)pArgs[1];
        break;
    }
    case ANIM_SCRIPT_CMD_VAR_SHIFT_RIGHT: {
        s8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar >>= (s8)pArgs[1];
        break;
    }
    case ANIM_SCRIPT_CMD_VAR16_SHIFT_LEFT: {
        u8* pVar;
        s32 value;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        value = (pVar[1] << 8 | pVar[0]) << (s8)pArgs[1];
        pVar[0] = value;
        pVar[1] = value >> 8;
        break;
    }
    case ANIM_SCRIPT_CMD_VAR16_SHIFT_RIGHT: {
        u8* pVar;
        s32 value;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        value = (pVar[1] << 8 | pVar[0]) >> (s8)pArgs[1];
        pVar[0] = value;
        pVar[1] = value >> 8;
        break;
    }
    case ANIM_SCRIPT_CMD_VAR_ADD_VAR:
    case 0xD3:
    case 0xDD:
    case 0xDE: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar += *(u8*)AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1);
        break;
    }
    case ANIM_SCRIPT_CMD_PLAY_ANIM_ON_TARGET:
        SpritePlayAnimation(pSpriteData->pTargetEntitySprite, (s8)pArgs[0]);
        break;
    case ANIM_SCRIPT_CMD_VAR_SET: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar = pArgs[1];
        break;
    }
    case ANIM_SCRIPT_CMD_VAR16_SET: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        pVar[0] = pArgs[1];
        pVar[1] = 0;
        break;
    }
    case ANIM_SCRIPT_CMD_CLEAR_RAW_TEXTURE:
        pSpriteData->prim &= ~SPRITE_PRIM_RAW_TEXTURE;
        SpriteRefreshFrameColors(pSpriteData);
        break;
    case ANIM_SCRIPT_CMD_SET_RAW_TEXTURE:
        pSpriteData->prim |= SPRITE_PRIM_RAW_TEXTURE;
        SpriteRefreshFrameColors(pSpriteData);
        break;
    case ANIM_SCRIPT_CMD_ADD_OT_DEPTH_OFFSET:
        pSpriteData->otDepthOffset += (s8)pArgs[0];
        break;
    case ANIM_SCRIPT_CMD_COPY_LINKED_POSE:
        pOther = pSpriteData->pLinkedSprite;
        if (pOther != NULL && pSpriteData->type != SPRITE_TYPE_NONE) {
            if (!SpriteAnimPackageTestFlag8000(((SpriteAnimPackage*)pSpriteData->pVramData)->pFrames)) {
                pSpriteData->animType = 0xE;
            }
            if (pSpriteData->pBase != NULL && pOther->pBase->pDirTransforms != NULL) {
                s32 i;

                SpriteEnsureDirTransforms(pSpriteData);
                for (i = 0; i != SPRITE_DIR_TRANSFORM_COUNT; i++) {
                    pSpriteData->pBase->pDirTransforms->dirTransforms[i] =
                        pOther->pBase->pDirTransforms->dirTransforms[i];
                }
                *(SpriteOffset*)&pSpriteData->pBase->offsetX = *(SpriteOffset*)&pOther->pBase->offsetX;
            }
            SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame);
        }
        break;
    case ANIM_SCRIPT_CMD_SET_BLEND_MODE:
        SpriteSetBlendMode(pSpriteData, pArgs[0]);
        break;
    case ANIM_SCRIPT_CMD_SET_COLOR: {
        SpriteModelBase* pModel;

        pModel = (SpriteModelBase*)pSpriteData->pBase;
        pSpriteData->red = pArgs[0];
        pSpriteData->green = pArgs[1];
        pSpriteData->blue = pArgs[2];
        if (pSpriteData->type == SPRITE_TYPE_MODEL) {
            pModel->red = pArgs[0];
            pModel->green = pArgs[1];
            pModel->blue = pArgs[2];
        }
        if (pSpriteData->type == SPRITE_TYPE_FRAMES) {
            SpriteRefreshFrameColors(pSpriteData);
        }
        break;
    }
    case ANIM_SCRIPT_CMD_ADD_COLOR: {
        SpriteModelBase* pModel;

        pModel = (SpriteModelBase*)pSpriteData->pBase;
        pSpriteData->red = SpriteColorAddClamp(pSpriteData->red, (s8)pArgs[0]);
        pSpriteData->green = SpriteColorAddClamp(pSpriteData->green, (s8)pArgs[1]);
        pSpriteData->blue = SpriteColorAddClamp(pSpriteData->blue, (s8)pArgs[2]);
        if (pSpriteData->type == SPRITE_TYPE_MODEL) {
            pModel->red += (s8)pArgs[0];
            pModel->green += (s8)pArgs[1];
            pModel->blue += (s8)pArgs[2];
        }
        if (pSpriteData->type == SPRITE_TYPE_FRAMES) {
            SpriteRefreshFrameColors(pSpriteData);
        }
        if (pSpriteData->animType == SPRITE_ANIM_TYPE_LIT_MODEL && pSpriteData->pBase->pDirTransforms != NULL &&
            !pSpriteData->isLit) {
            BattleShadeModelPrims(((SpriteModelBase*)pSpriteData->pBase)->pModelPart, pSpriteData->pBase->pFramesData,
                                  pSpriteData->pBase->pCurRenderFramesData, pModel->red, pModel->green, pModel->blue);
        }
        break;
    }
    case ANIM_SCRIPT_CMD_TOGGLE_SPECIAL_ANIM_FILE:
        if (pSpriteData->pCurAnimFile == pSpriteData->pDefaultAnimFile) {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pSpecialAnimFile);
            SPRITE_BITS(pSpriteData)->usesSpecialAnimFile = 1;
        } else {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pDefaultAnimFile);
            SPRITE_BITS(pSpriteData)->usesSpecialAnimFile = 0;
        }
        break;
    case ANIM_SCRIPT_CMD_LOAD_MODEL_PART: {
        ModelPart* pPart;
        ModelPart* pModel;

        HeapChangeCurrentUser(HEAP_USER_MIYA, 0);
        pModel = (ModelPart*)(SCRIPT_S24_AT(pArgs) + (s32)pArgs);
        pPart = pModel;
        ModelPartResolvePointers(pModel);
        if (pSpriteData->pBase->pFramesData != NULL) {
            HeapFree(pSpriteData->pBase->pFramesData);
        }
        ModelAllocatePackets(pPart, &pSpriteData->pBase->pFramesData, &pSpriteData->pBase->pCurRenderFramesData);
        ModelInitializePacket(pPart, pSpriteData->pBase->pFramesData, 0);
        memcpy(pSpriteData->pBase->pCurRenderFramesData, pSpriteData->pBase->pFramesData,
               pPart->modelPacketSize);
        pSpriteData->pBase->pDirTransforms = (SpriteDirectionTransforms*)pPart;
        break;
    }
    case ANIM_SCRIPT_CMD_LOAD_MODEL_FILE: {
        ModelPart* pPart;
        ModelFileHeader* pModel;

        HeapChangeCurrentUser(HEAP_USER_MIYA, 0);
        pModel = (ModelFileHeader*)(SCRIPT_S24_AT(pArgs) + (s32)pArgs);
        ModelResolvePointers(pModel);
        pPart = pModel->modelParts;
        if (pSpriteData->pBase->pFramesData != NULL) {
            HeapFree(pSpriteData->pBase->pFramesData);
        }
        ModelAllocatePackets(pPart, &pSpriteData->pBase->pFramesData, &pSpriteData->pBase->pCurRenderFramesData);
        ModelInitializePacket(pPart, pSpriteData->pBase->pFramesData, 0);
        memcpy(pSpriteData->pBase->pCurRenderFramesData, pSpriteData->pBase->pFramesData,
               pPart->modelPacketSize);
        pSpriteData->pBase->pDirTransforms = (SpriteDirectionTransforms*)pPart;
        break;
    }
    case 0xF7: {
        ModelPart* pPart;
        ModelFileHeader* pModel;
        WorkListEntry* pUnset; // never set: the original writes through whatever the register holds

        pModel = (ModelFileHeader*)(SCRIPT_S24_AT(pArgs) + (s32)pArgs);
        ModelResolvePointers(pModel);
        pPart = pModel->modelParts;
        if (pSpriteData->pBase->pFramesData != NULL) {
            HeapFree(pSpriteData->pBase->pFramesData);
        }
        ModelAllocatePackets(pPart, &pSpriteData->pBase->pFramesData, &pSpriteData->pBase->pCurRenderFramesData);
        ModelInitializePacket(pPart, pSpriteData->pBase->pFramesData, 0);
        memcpy(pSpriteData->pBase->pCurRenderFramesData, pSpriteData->pBase->pFramesData,
               pPart->modelPacketSize);
        (*(s32**)((u8*)pUnset + 0x10))[1] = 0;
        pSpriteData->pBase->pDirTransforms = (SpriteDirectionTransforms*)pPart;
        break;
    }
    case ANIM_SCRIPT_CMD_SET_SCALE: {
        s32 scale;

        scale = pArgs[0];
        if (pSpriteData->type != SPRITE_TYPE_NONE) {
            SpriteSetScale(pSpriteData, (s16)(scale << 8));
        }
        break;
    }
    case ANIM_SCRIPT_CMD_ADD_SCALE: {
        s32 delta;

        delta = SCRIPT_S16_AT(pArgs) << 1;
        SpriteSetScale(pSpriteData, pSpriteData->scale + (s16)delta);
        break;
    }
    case ANIM_SCRIPT_CMD_ADD_MODEL_SCALE_X: {
        s32 delta;

        delta = SCRIPT_S16_AT(pArgs) << 1;
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->scale.x += delta;
            pSpriteData->transformDirty = 1;
        }
        break;
    }
    case ANIM_SCRIPT_CMD_ADD_MODEL_SCALE_Y: {
        s32 delta;

        delta = SCRIPT_S16_AT(pArgs) << 1;
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->scale.y += delta;
            pSpriteData->transformDirty = 1;
        }
        break;
    }
    case ANIM_SCRIPT_CMD_ADD_MODEL_SCALE_Z: {
        s32 delta;

        delta = SCRIPT_S16_AT(pArgs) << 1;
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->scale.z += delta;
            pSpriteData->transformDirty = 1;
        }
        break;
    }
    case ANIM_SCRIPT_CMD_SPAWN_CHILD_ANIMATION: {
        u8* pAnimations;

        pAnimations = g_SpriteAnimPackageDirs5[0].pAnimations;
        SpriteSpawnChild(pSpriteData, ((u16*)pAnimations)[pArgs[0] + 1] + (s32)pAnimations, pSpriteData->pVramData);
        break;
    }
    case ANIM_SCRIPT_CMD_SPAWN_CHILD_SCRIPT:
        SpriteSpawnChild(pSpriteData, pArgs + (((s8)pArgs[1] << 8) + pArgs[0]), pSpriteData->pVramData);
        break;
    case ANIM_SCRIPT_CMD_SET_BOUNCE_FACTOR:
        SPRITE_BITS(pSpriteData)->bounceFactor = pArgs[0];
        break;
    case ANIM_SCRIPT_CMD_PUSH_BYTE:
        AnimScriptStackPushU8(pSpriteData, pArgs[0]);
        break;
    case ANIM_SCRIPT_CMD_RESERVE_STACK: {
        s32 count;

        count = (s8)pArgs[0];
        pSpriteData->stackIndex -= count;
        break;
    }
    case ANIM_SCRIPT_CMD_SET_FRAME_COUNTER:
        SPRITE_BITS(pSpriteData)->frameListIndex = (s8)pArgs[0];
        break;
    case ANIM_SCRIPT_CMD_ADD_ROTATION_Z_MIRRORED: {
        s32 angle;

        angle = (s8)pArgs[0] << 4;
        if (SPRITE_BITS(pSpriteData)->mirrored) {
            angle = -angle;
        }
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->rotation.z += angle;
            pSpriteData->transformDirty = 1;
        }
        break;
    }
    case ANIM_SCRIPT_CMD_ADD_ROTATION_X:
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->rotation.x += (s8)pArgs[0] << 4;
            pSpriteData->transformDirty = 1;
        }
        break;
    case ANIM_SCRIPT_CMD_ADD_ROTATION_Y:
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->rotation.y += (s8)pArgs[0] << 4;
            pSpriteData->transformDirty = 1;
        }
        break;
    case ANIM_SCRIPT_CMD_SET_ROTATION_Z_MIRRORED: {
        s32 angle;

        angle = (s8)pArgs[0] << 4;
        if (SPRITE_BITS(pSpriteData)->mirrored) {
            angle = -angle;
        }
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->rotation.z = angle;
            pSpriteData->transformDirty = 1;
        }
        break;
    }
    case ANIM_SCRIPT_CMD_ROTATE_STEP_RANDOM: {
        s32 angle;

        angle = (rand() & 0xFF) * pArgs[0] / 256;
        angle -= pArgs[0] >> 1;
        SpriteSetSVec(&vec, 0, 0, angle << 4);
        RotMatrix(&vec, &mtx);
        ApplyMatrixLV(&mtx, &pSpriteData->step, &out);
        pSpriteData->step.x = out.vx;
        pSpriteData->step.y = out.vy;
        pSpriteData->step.z = out.vz;
        break;
    }
    case ANIM_SCRIPT_CMD_TURN_RANDOM: {
        s32 angle;

        angle = (rand() & 0xFF) * pArgs[0] / 256;
        angle -= pArgs[0] >> 1;
        angle <<= 4;
        SpriteSetDirection(pSpriteData, pSpriteData->direction + angle);
        break;
    }
    case ANIM_SCRIPT_CMD_MOVE_X: {
        s32 offset;

        offset = SpriteScaleValue(pSpriteData, (s8)pArgs[0] * pSpriteData->scale / 4096) << 16;
        if (SPRITE_BITS(pSpriteData)->mirrored) {
            offset = -offset;
        }
        pSpriteData->position.x += offset;
        break;
    }
    case ANIM_SCRIPT_CMD_MOVE_Y:
        pSpriteData->position.y += SpriteScaleValue(pSpriteData, (s8)pArgs[0] * pSpriteData->scale / 4096) << 16;
        break;
    case ANIM_SCRIPT_CMD_MOVE_Z:
        pSpriteData->position.z += SpriteScaleValue(pSpriteData, (s8)pArgs[0] * pSpriteData->scale / 4096) << 16;
        break;
    case ANIM_SCRIPT_CMD_TURN:
        pSpriteData->direction += (s8)pArgs[0] << 4;
        SpriteUpdateMoveStep(pSpriteData);
        break;
    case ANIM_SCRIPT_CMD_STOP_MOVING:
        pSpriteData->step.x = 0;
        pSpriteData->step.z = 0;
        pSpriteData->moveSpeed = 0;
        break;
    case ANIM_SCRIPT_CMD_SET_GRAVITY:
        if (SPRITE_BITS(pSpriteData)->hasFieldAnimState == 1 && pSpriteData->pAnimState->gravityOverride != 0) {
            pSpriteData->gravity = pSpriteData->pAnimState->gravityOverride;
        } else {
            s32 factor;

            pSpriteData->gravity = (((s8)pArgs[0] << 6) * pSpriteData->motionScale / 4096) << 5;
            factor = 0x10000 / SPRITE_BITS(pSpriteData)->speed;
            pSpriteData->gravity = (s32)pSpriteData->gravity * (factor * factor / 256);
            pSpriteData->gravity = (s32)pSpriteData->gravity / 256;
            pSpriteData->gravity *= (g_AnimScriptExtraTicks + 1) * (g_AnimScriptExtraTicks + 1);
        }
        break;
    case ANIM_SCRIPT_CMD_ADD_SPEED:
        pSpriteData->moveSpeed +=
            ((s8)pArgs[0] << 4) * (g_AnimScriptExtraTicks + 1) * pSpriteData->motionScale / 4096 << 8;
        SpriteUpdateMoveStep(pSpriteData);
        break;
    case ANIM_SCRIPT_CMD_ADD_STEP_Y:
        if (SPRITE_BITS(pSpriteData)->hasFieldAnimState != 1) {
            pSpriteData->step.y +=
                (((s8)pArgs[0] << 4) * (g_AnimScriptExtraTicks + 1) * pSpriteData->motionScale / 4096 << 16) /
                SPRITE_BITS(pSpriteData)->speed;
        }
        break;
    case ANIM_SCRIPT_CMD_SET_SPEED:
        pSpriteData->moveSpeed =
            ((s8)pArgs[0] << 4) * (g_AnimScriptExtraTicks + 1) * pSpriteData->motionScale / 4096 << 8;
        SpriteUpdateMoveStep(pSpriteData);
        break;
    case ANIM_SCRIPT_CMD_SET_STEP_Y:
        if (SPRITE_BITS(pSpriteData)->hasFieldAnimState == 1 && pSpriteData->pAnimState->stepYOverride != 0) {
            pSpriteData->step.y = pSpriteData->pAnimState->stepYOverride;
        } else {
            pSpriteData->step.y =
                ((s8)pArgs[0] << 4) * (g_AnimScriptExtraTicks + 1) * pSpriteData->motionScale / 4096 << 8;
        }
        pSpriteData->step.y <<= 8;
        pSpriteData->step.y /= SPRITE_BITS(pSpriteData)->speed;
        break;
    case ANIM_SCRIPT_CMD_SET_POSITION_X:
        pSpriteData->position.x = SCRIPT_WORD_AT(pArgs) << 16;
        break;
    case ANIM_SCRIPT_CMD_SET_HEIGHT_ABOVE_GROUND:
        pSpriteData->position.y = (pSpriteData->groundY + SCRIPT_WORD_AT(pArgs) * pSpriteData->scale / 4096) << 16;
        break;
    case ANIM_SCRIPT_CMD_SET_POSITION_Z:
        pSpriteData->position.z = SCRIPT_WORD_AT(pArgs) << 16;
        break;
    }
}

s32 SpriteColorAddClamp(s32 color, s32 value) {
    color += value;
    if (color >= 0x100) {
        color = 0xFF;
    } else if (color < 0) {
        color = 0;
    }
    return color;
}

void SpriteSetSVec(SVEC* pVector, s16 x, s16 y, s16 z) {
    pVector->x = x;
    pVector->y = y;
    pVector->z = z;
}

void SpriteSetIVec3(IVEC3* pVector, s32 x, s32 y, s32 z) {
    pVector->x = x;
    pVector->y = y;
    pVector->z = z;
}

void SpriteCopySVec(SVEC* pDest, SVEC* pSrc) {
    pDest->x = pSrc->x;
    pDest->y = pSrc->y;
    pDest->z = pSrc->z;
}

void SpriteCopyIVec3(IVEC3* pDest, IVEC3* pSrc) {
    pDest->x = pSrc->x;
    pDest->y = pSrc->y;
    pDest->z = pSrc->z;
}

void SpriteSetSemiTransparent(SpriteData* pSpriteData) {
    pSpriteData->prim |= SPRITE_PRIM_RAW_TEXTURE;
    SpriteRefreshFrameColors(pSpriteData);
}

void SpriteSetColor(SpriteData *pSpriteData, u8 red, u8 green, u8 blue) {
    pSpriteData->red = red;
    pSpriteData->green = green;
    pSpriteData->blue = blue;
    pSpriteData->prim &= ~SPRITE_PRIM_RAW_TEXTURE;
    SpriteRefreshFrameColors(pSpriteData);
}

void SpriteSetSpeedScale(SpriteData* pSpriteData, u32 speedScale) {
    pSpriteData->flags_0xAC.flags =
        (pSpriteData->flags_0xAC.flags & 0xFFF8007F) | ((speedScale & 0xFFF) << 7);
}

void SpriteSetSpecialAnimFile(SpriteData* pSpriteData, void* pAnimFile) {
    pSpriteData->pSpecialAnimFile = pAnimFile;
}

void SpriteSetCallback(SpriteData* pSpriteData, void* pCallback) {
    pSpriteData->pCallback = pCallback;
}

void SpriteSetCoordShift(SpriteData* pSpriteData, u32 shift) {
    pSpriteData->coordShift = shift;
}

// stackIndex is a signed offset into stack[] (pushes move it below zero), even
// though the field itself is a u8.
/*
Matches on GCC 2.7.2-970404, ASPSX 2.67
Co-Authored-By: Mc-muffin <Mc-muffin@users.noreply.github.com>
*/
s32 AnimScriptStackPopU8(SpriteData* pSpriteData) {
    u_char nStackValue;

    nStackValue = pSpriteData->stack[(s8)pSpriteData->stackIndex];
    pSpriteData->stackIndex++;
    return nStackValue;
}

s16 AnimScriptStackPopU16(SpriteData* pSpriteData) {
    s8 stackIndex = (s8)pSpriteData->stackIndex;
    s16 value = pSpriteData->stack[stackIndex] + (pSpriteData->stack[stackIndex + 1] << 8);

    pSpriteData->stackIndex += 2;
    return value;
}

s32 AnimScriptStackPopU24(SpriteData* pSpriteData) {
    s8 stackIndex = (s8)pSpriteData->stackIndex;
    s32 value = pSpriteData->stack[stackIndex] + (pSpriteData->stack[stackIndex + 1] << 8) +
                (pSpriteData->stack[stackIndex + 2] << 16);

    pSpriteData->stackIndex += 3;
    return value;
}

void AnimScriptStackPushU8(SpriteData* pSpriteData, u8 value) {
    pSpriteData->stackIndex -= 1;
    pSpriteData->stack[(s8)pSpriteData->stackIndex] = value;
}

void AnimScriptStackPushU16(SpriteData* pSpriteData, u16 value) {
    pSpriteData->stackIndex -= 2;
    pSpriteData->stack[(s8)pSpriteData->stackIndex] = value;
    pSpriteData->stack[(s8)pSpriteData->stackIndex + 1] = value >> 8;
}

void AnimScriptStackPushU24(SpriteData* pSpriteData, s32 value) {
    pSpriteData->stackIndex -= 3;
    pSpriteData->stack[(s8)pSpriteData->stackIndex] = value;
    pSpriteData->stack[(s8)pSpriteData->stackIndex + 1] = value >> 8;
    pSpriteData->stack[(s8)pSpriteData->stackIndex + 2] = value >> 16;
}

void SpriteSetPositionXZ(SpriteData* pSpriteData, s32 x, s32 z) {
    pSpriteData->position.z = z << 16;
    pSpriteData->position.x = x << 16;
}

// flags_0xAC keeps the animation id in its top byte and flags_0xB0 the animation
// flag byte in its low byte.
void SpriteRestoreAnimState(SpriteData* pSpriteData, SpriteAnimState* pState) {
    s32 savedExtraTicks = g_AnimScriptExtraTicks;

    g_AnimScriptExtraTicks = 0;
    pSpriteData->facingAngle = pState->facingAngle;
    pSpriteData->flags_0xAC.bytes[3] = (u8)pState->animId;
    pSpriteData->flags_0xB0.bytes[0] = (u8)pState->nextAnimId;
    pSpriteData->pBase->scale.x = pState->scaleX;
    pSpriteData->pBase->scale.y = pState->scaleY;
    pSpriteData->pBase->scale.z = pState->scaleZ;
    pSpriteData->motionScale = pState->moveScale;
    pSpriteData->scale = pState->scale;
    SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xAC.bytes[3]);
    while (((u32)pSpriteData->flags_0xA8 >> 22 & 0x3F) != pState->scriptIndex) {
        AnimScriptTick(pSpriteData);
        pSpriteData->position.x += pSpriteData->step.x;
        pSpriteData->position.z += pSpriteData->step.z;
        pSpriteData->position.y += pSpriteData->step.y;
        pSpriteData->step.y += pSpriteData->gravity;
    }
    pSpriteData->position.x = pState->position.x;
    pSpriteData->position.y = pState->position.y;
    pSpriteData->position.z = pState->position.z;
    pSpriteData->pAnimState->stepYOverride = pState->stepYOverride;
    pSpriteData->pAnimState->gravityOverride = pState->gravityOverride;
    g_AnimScriptExtraTicks = savedExtraTicks;
}

void SpriteSaveAnimState(SpriteData* pSpriteData, SpriteAnimState* pState) {
    pState->position.x = pSpriteData->position.x;
    pState->position.y = pSpriteData->position.y;
    pState->position.z = pSpriteData->position.z;
    pState->facingAngle = (u16)pSpriteData->facingAngle;
    pState->animIndex = (u32)pSpriteData->flags_0xA8 >> 11 & 0x3F;
    pState->animId = (s8)pSpriteData->flags_0xAC.bytes[3];
    pState->nextAnimId = (s8)pSpriteData->flags_0xB0.bytes[0];
    pState->scriptIndex = (u32)pSpriteData->flags_0xA8 >> 22 & 0x3F;
    pState->stepYOverride = pSpriteData->pAnimState->stepYOverride;
    pState->gravityOverride = pSpriteData->pAnimState->gravityOverride;
    pState->scaleX = (u16)pSpriteData->pBase->scale.x;
    pState->scaleY = (u16)pSpriteData->pBase->scale.y;
    pState->scaleZ = (u16)pSpriteData->pBase->scale.z;
    pState->moveScale = (u16)pSpriteData->motionScale;
    pState->scale = (u16)pSpriteData->scale;
}

void SpriteSetNextAnimId(SpriteData* pSpriteData, u16 animId) {
    pSpriteData->flags_0xB0.bytes[0] = animId;
}

void SpriteSetMoveSpeed(SpriteData* pSpriteData, s32 moveSpeed) {
    pSpriteData->moveSpeed = moveSpeed;
    SpriteUpdateMoveStep(pSpriteData);
}

void SpriteSetDirection(SpriteData* pSpriteData, s16 direction) {
    pSpriteData->direction = direction;
    SpriteUpdateMoveStep(pSpriteData);
}

void SpriteSetScale(SpriteData* pSpriteData, s32 scale) {
    SpriteDataI1* pBase = pSpriteData->pBase;
    if (pBase) {
        pSpriteData->scale = scale;
        pBase->scale.z = scale;
        pBase->scale.y = scale;
        pBase->scale.x = scale;
        pSpriteData->transformDirty = 0x1;
    }
}

// Recompute transform matrix if flag is set
void SpriteUpdateTransformMatrix(SpriteData* pSpriteData) {
    if (pSpriteData->transformDirty) {
        SpriteComputeTransformMatrix(pSpriteData);
        pSpriteData->transformDirty = 0x0;
    }
}

extern MATRIX g_SpriteIdentityMatrix;

void SpriteComputeTransformMatrix(SpriteData* pSpriteData) {
    VECTOR unused;
    VECTOR scale;
    VECTOR scale2;
    MATRIX rotationMatrix;
    MATRIX transformMatrix;
    
    if (!pSpriteData->scalesBeforeRotation) {
        scale.vx = pSpriteData->pBase->scale.x;
        scale.vy = pSpriteData->pBase->scale.y;
        scale.vz = pSpriteData->pBase->scale.z;
        RotMatrix(&pSpriteData->pBase->rotation, &pSpriteData->pBase->transformMatrix);
        ScaleMatrixL(&pSpriteData->pBase->transformMatrix, &scale);
    } else {
        transformMatrix = g_SpriteIdentityMatrix;
        scale2.vx = pSpriteData->pBase->scale.x;
        scale2.vy = pSpriteData->pBase->scale.y;
        scale2.vz = pSpriteData->pBase->scale.z;
        ScaleMatrixL(&transformMatrix, &scale2);
        RotMatrix(&pSpriteData->pBase->rotation, &rotationMatrix);
        MulMatrix0(&rotationMatrix, &transformMatrix, &pSpriteData->pBase->transformMatrix);
    }
    if (pSpriteData->extraScale) {
        scale.vx = pSpriteData->extraScale >> 1;
        scale.vy = pSpriteData->extraScale >> 1;
        scale.vz = pSpriteData->extraScale >> 1;
        ScaleMatrix(&pSpriteData->pBase->transformMatrix, &scale);
    }
}

void SpriteSetupAnimPackage(SpriteAnimPackage* pAnimPackage, SpriteAnimPackageFileHeader* pAnimPackageFile, SVEC2 tex,
                   SVEC2 clut, u32 paletteIndex) {
    s32 numAnimations;

    pAnimPackage->tex = tex;
    pAnimPackage->clut = clut;
    pAnimPackage->pPalette = (void*)(pAnimPackageFile->paletteOffset + (mem_addr)pAnimPackageFile);
    pAnimPackage->pFrames = (void*)(pAnimPackageFile->framesOffset + (mem_addr)pAnimPackageFile);
    pAnimPackage->pAnimations = (void*)(pAnimPackageFile->animationsOffset + (mem_addr)pAnimPackageFile);
    g_BattleEffectOverlayLoadDone = 0;

    if (g_IsBattle) {
        numAnimations = (*(u16*)pAnimPackage->pAnimations >> 6) & 0x3F;

        if (numAnimations != 0) {
            g_BattleRequestedEffectOverlayId = numAnimations;
        }
    }
}


void SpriteSetAnimFile(SpriteData* pSprite, SpriteAnimPackageFileHeader* pAnimPackageFile) {
    SpriteAnimPackage* pAnimPackage;
    SVEC2 unused[2];

    pAnimPackage = pSprite->pVramData;
    if (pAnimPackageFile) {
        if (pAnimPackageFile != pSprite->pCurAnimFile) {
            SpriteSetupAnimPackage(pAnimPackage, pAnimPackageFile, pAnimPackage->tex, pAnimPackage->clut, pSprite->paletteIndex);
            pSprite->pCurAnimFile = pAnimPackageFile;
            pSprite->paletteDirty = 1;
        }

        // Is battle?
        if (g_IsBattle) {
            // Is not VRAM Pre-backed?
            if (!SpriteAnimPackageTestFlag8000(pAnimPackage->pFrames)) {
                pAnimPackage->tex.y = SPRITE_SHARED_TEX_Y;
                pAnimPackage->tex.x = SPRITE_SHARED_TEX_X;
                return;
            }
            pAnimPackage->tex = *(SVEC2*)&pSprite->pAnimState->texX;
        }
    }
}

// One entry of an animation package: self-relative offsets, to the script and to
// the frame list of each facing direction.
typedef struct {
    /* 0x0 */ u16 unk0;
    /* 0x2 */ u16 scriptOffset;
    /* 0x4 */ u16 frameOffsets[5]; // one per drawn direction: 1, 3 or 5
} SpriteAnimEntry;

#define CUR_ANIM(pSpriteData) ((SpriteAnimEntry*)(pSpriteData)->pCurAnimation)
#define ANIM_FRAMES(pSpriteData, i) \
    (CUR_ANIM(pSpriteData)->frameOffsets[i] + (u32)&CUR_ANIM(pSpriteData)->frameOffsets[i])

// Point the sprite in the direction `angle` (0x1000 is a full turn): the angle picks one of
// the animation's frame lists, by how many directions the animation is drawn for (one, four
// or eight, with the left-facing ones drawn flipped). When that changes the direction of a
// running animation, its new script is run up to where the old one was.
void SpriteSetFacing(SpriteData* pSpriteData, s16 angle) {
    SpriteAnimEntry* pAnim;
    void* pOldBytecode;
    u32 oldDirection;
    s32 direction;
    s32 frameOffset;
    s32 scriptIndex;
    s32 waitTimer;

    pSpriteData->facingAngle = angle;
    oldDirection = SPRITE_BITS(pSpriteData)->facingIndex;
    if ((angle + 0x400) & 1) {
        SPRITE_BITS(pSpriteData)->mirrored = 1;
    } else {
        SPRITE_BITS(pSpriteData)->mirrored = 0;
    }
    if (pSpriteData->pDefaultAnimFile != NULL) {
        switch (SPRITE_BITS(pSpriteData)->directionMode) {
        case 0:
            if (((s16)(angle + 0x400) & 0xFFF) > 0x800) {
                SPRITE_BITS(pSpriteData)->mirrored = 1;
            } else {
                SPRITE_BITS(pSpriteData)->mirrored = 0;
            }
            pAnim = pSpriteData->pCurAnimation;
            frameOffset = pAnim->frameOffsets[0];
            SPRITE_BITS(pSpriteData)->facingIndex = 0;
            pSpriteData->unk5C = (u32)&CUR_ANIM(pSpriteData)->frameOffsets[1];
            pSpriteData->pFrameList = (u16*)(frameOffset + (u32)pAnim->frameOffsets);
            break;
        case 1:
            angle = ((angle + 0x600) >> 10) & 3;
            direction = angle;
            if (direction < 3) {
                pSpriteData->pFrameList = (u16*)ANIM_FRAMES(pSpriteData, direction);
                SPRITE_BITS(pSpriteData)->mirrored = 0;
            } else {
                pSpriteData->pFrameList = (u16*)ANIM_FRAMES(pSpriteData, 1);
                SPRITE_BITS(pSpriteData)->mirrored = 1;
            }
            SPRITE_BITS(pSpriteData)->facingIndex = angle;
            break;
        case 2:
            angle = ((angle + 0x500) >> 9) & 7;
            direction = angle;
            if (direction < 5) {
                pSpriteData->pFrameList = (u16*)ANIM_FRAMES(pSpriteData, direction);
                SPRITE_BITS(pSpriteData)->mirrored = 0;
            } else {
                angle = (angle - 5) ^ 3;
                pSpriteData->pFrameList = (u16*)ANIM_FRAMES(pSpriteData, angle);
                SPRITE_BITS(pSpriteData)->mirrored = 1;
            }
            SPRITE_BITS(pSpriteData)->facingIndex = angle;
            break;
        }
        if (oldDirection != SPRITE_BITS(pSpriteData)->facingIndex) {
            waitTimer = pSpriteData->animScriptWaitTimer;
            pOldBytecode = pSpriteData->pSpriteBytecode;
            scriptIndex = SPRITE_BITS(pSpriteData)->scriptIndex;
            pSpriteData->pSpriteBytecode =
                (void*)(CUR_ANIM(pSpriteData)->scriptOffset + (u32)&CUR_ANIM(pSpriteData)->scriptOffset);
            SPRITE_BITS(pSpriteData)->frameListIndex = SPRITE_FRAME_LIST_BEFORE_FIRST;
            SPRITE_BITS(pSpriteData)->scriptIndex = 0;
            SpriteAnimScriptRunCommands(pSpriteData, pOldBytecode, scriptIndex);
            pSpriteData->animScriptWaitTimer = waitTimer;
        }
        pSpriteData->flipX = SPRITE_BITS(pSpriteData)->frameFlipped ^ SPRITE_BITS(pSpriteData)->mirrored;
    }
}















// Run Sprite Animation VM: executes animation bytecode commands for one sprite until the
// script pointer comes back to pEnd with the same script index. Commands below 0x80 are
// timing/frame commands and every command below 0x40 adds (command & 0xF) + 1 to
// animScriptWaitTimer; the rest are control opcodes, whose default path advances
// pSpriteBytecode by g_AnimScriptCommandLengths[command]. The loop then bumps the script index
// and, when that wraps to 0, decrements it once more.
void SpriteAnimScriptRunCommands(SpriteData* pSpriteData, u8* pEnd, s32 scriptIndex) {
    u8* pBytecode;
    u8* pArg;
    u8 code;
    s32 ticks;
    s32 count;
    s32 offset;
    u32 flags;
    s32 counterMask;
    u32 newFlags;
    u32 countOffset;
    u32 flipFlags;
    s32 value;

    {
    dispatch:
        pBytecode = pSpriteData->pSpriteBytecode;
        if (pBytecode == pEnd &&
            ANIM_SCRIPT_COUNTER(pSpriteData->flags_0xA8, ANIM_SCRIPT_SCRIPT_INDEX_SHIFT) == scriptIndex) {
            return;
        }
        code = *pBytecode;
        pArg = &pBytecode[1];
        if (code < ANIM_SCRIPT_CMD_END) {
            pSpriteData->pSpriteBytecode = pArg;
            if (code < ANIM_SCRIPT_TIMED_NEXT_LIST_FRAME) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame + 1);
                ticks = (code & ANIM_SCRIPT_TICKS_MASK) + 1;
            } else if (code < ANIM_SCRIPT_TIMED_PREVIOUS_FRAME) {
                pSpriteData->flags_0xA8 =
                    (pSpriteData->flags_0xA8 & ANIM_SCRIPT_FRAME_COUNTER_MASK) |
                    (((ANIM_SCRIPT_COUNTER(pSpriteData->flags_0xA8, ANIM_SCRIPT_FRAME_COUNTER_SHIFT) + 1) &
                      ANIM_SCRIPT_COUNTER_MASK)
                     << ANIM_SCRIPT_FRAME_COUNTER_SHIFT);
                SpriteSetFrameFromAnimIndex(pSpriteData);
                ticks = (code & ANIM_SCRIPT_TICKS_MASK) + 1;
            } else if (code < ANIM_SCRIPT_TIMED_HOLD) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame - 1);
                ticks = (code & ANIM_SCRIPT_TICKS_MASK) + 1;
            }
            if (code < ANIM_SCRIPT_TIMED_END) {
                ticks = (code & ANIM_SCRIPT_TICKS_MASK) + 1;
            }
            flags = pSpriteData->flags_0xA8;
            newFlags = flags & ANIM_SCRIPT_SCRIPT_INDEX_MASK;
            count = (ANIM_SCRIPT_COUNTER(flags, ANIM_SCRIPT_SCRIPT_INDEX_SHIFT) + 1) &
                    ANIM_SCRIPT_COUNTER_MASK;
            countOffset = count << ANIM_SCRIPT_SCRIPT_INDEX_SHIFT;
            newFlags |= countOffset;
            pSpriteData->animScriptWaitTimer += ticks;
            pSpriteData->flags_0xA8 = newFlags;
            if (count == 0) {
                pSpriteData->flags_0xA8 =
                    (pSpriteData->flags_0xA8 & ANIM_SCRIPT_SCRIPT_INDEX_MASK) |
                    (((ANIM_SCRIPT_COUNTER(pSpriteData->flags_0xA8, ANIM_SCRIPT_SCRIPT_INDEX_SHIFT) - 1) &
                      ANIM_SCRIPT_COUNTER_MASK)
                     << ANIM_SCRIPT_SCRIPT_INDEX_SHIFT);
            }
            goto dispatch;
        }
        {
            switch (code) {
            case ANIM_SCRIPT_CMD_END:
            case ANIM_SCRIPT_CMD_HOLD_AT_END:
            case ANIM_SCRIPT_CMD_RESTART_ANIM:
                return;
            case ANIM_SCRIPT_CMD_SET_FRAME:
                flipFlags = pSpriteData->flags_0xAC.flags;
                value = pBytecode[1] | (pBytecode[2] << 8);
                flipFlags &= ~ANIM_SCRIPT_FLIP_BIT;
                flipFlags |= ((u32)value >> 6) & ANIM_SCRIPT_FLIP_BIT;
                pSpriteData->flipX = ((flipFlags >> 3) & 1) ^ ((flipFlags >> 2) & 1);
                pSpriteData->flags_0xAC.flags = flipFlags;
                // the frame compare reuses the flip word's dead local; a fresh local re-rotates $a3
                flipFlags = pSpriteData->curSpriteFrame;
                if ((u16)flipFlags != (value & 0x1FF)) {
                    SpriteAnimFrameListSetFrame(pSpriteData, value & 0x1FF);
                }
                pSpriteData->animScriptWaitTimer += ((value >> 11) & 0xF) + 1;
                break;
            case ANIM_SCRIPT_CMD_CALL:
                // subroutine call: push the return address, jump by the signed 16-bit offset
                offset = *pArg + (s16)(pArg[1] << 8);
                AnimScriptStackPushU24(pSpriteData, (mem_addr)(pBytecode + 3));
                pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + (s16)offset;
                goto dispatch;
            case ANIM_SCRIPT_CMD_SET_FRAME_COUNTER:
                counterMask = ANIM_SCRIPT_COUNTER_MASK;
                pSpriteData->flags_0xA8 = (pSpriteData->flags_0xA8 & ANIM_SCRIPT_FRAME_COUNTER_MASK) |
                                          ((((s8)pBytecode[1]) & counterMask)
                                           << ANIM_SCRIPT_FRAME_COUNTER_SHIFT);
                break;
            case ANIM_SCRIPT_CMD_WAIT_WHILE_RISING:
                if (pBytecode == pEnd) {
                    return;
                }
                break;
            case ANIM_SCRIPT_CMD_WAIT_UNTIL_GROUNDED:
                if (pBytecode == pEnd) {
                    return;
                }
                break;
            case ANIM_SCRIPT_CMD_LAND_AND_FACE_TARGET:
                if (pBytecode == pEnd) {
                    return;
                }
                break;
            }
            pSpriteData->pSpriteBytecode =
                (u8*)pSpriteData->pSpriteBytecode + g_AnimScriptCommandLengths[code];
            goto dispatch;
        }
    }
}
















// Recompute animation speed
void SpriteUpdateMoveStep(SpriteData* pSpriteData) {
    s32 speed;
    s32 scale;

    speed = (pSpriteData->moveSpeed >> 4) << 8;
    scale = speed / (s32)(((u32)pSpriteData->flags_0xAC.flags >> 7) & 0xFFF);
    pSpriteData->step.x = ((rsin(pSpriteData->direction) >> 2) * scale) >> 6;
    pSpriteData->step.z = -((rcos(pSpriteData->direction) >> 2) * scale) >> 6;
}

s32 SpriteGetPositionX(SpriteData* pSpriteData) {
    return pSpriteData->position.x;
}
