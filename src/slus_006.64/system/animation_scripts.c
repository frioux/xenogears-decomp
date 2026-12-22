#include "common.h"
#include "field/actor.h"
#include "system/animation.h"
#include "system/memory.h"
#include "system/model.h"
#include "system/temp_stack.h"
#include "battle/state.h"
#include "battle/sprite.h"

extern void* LZSSHeapDecompress(void* pCompressedData, int flags);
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

    pBuffer = HeapAlloc(0x2000, 1);
    SetTempStack(pBuffer + 0x1F00);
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
    return &pSpriteData->field_0x88[index & 0x7F];
}

// The 16-bit displacement a script instruction carries, signed from its second byte (the
// original spells the sign extension both ways).
#define SCRIPT_S16_AT(p) ((s32)((p)[0] | (s16)((p)[1] << 8)))
#define SCRIPT_WORD_AT(p) ((p)[0] | (s8)(p)[1] << 8)
// The 24-bit one, signed from its third byte.
#define SCRIPT_S24_AT(p) (((s8)(p)[2] << 16) + ((p)[1] << 8) + (p)[0])

#define SPRITE_BITS(pSprite) ((SpriteBitsView*)(pSprite))
#define SCRIPT_BITS(pSprite) ((AnimScriptBits*)(pSprite))

// What SpriteBitsView leaves whole and the script opcodes read finer.
typedef struct {
    /* 0x00 */ u8 unk0[0x40];
    /* 0x40 */ u32 unk40_0 : 1;
    /* 0x40 */ u32 unk40_1 : 1;
    /* 0x40 */ u32 unk40_2 : 11;
    /* 0x40 */ u32 animType : 4;
    /* 0x40 */ u32 unk40_17 : 15;
    /* 0x44 */ u8 unk44[0x68];
    /* 0xAC */ u32 slotHigh : 2;
    /* 0xAC */ u32 mirrored : 1;
    /* 0xAC */ u32 unkAC_3 : 4;
    /* 0xAC */ u32 speed : 12; // 8.8 multiplier of every wait the script asks for
    /* 0xAC */ u32 unkAC_19 : 13;
} AnimScriptBits; // Size: 0xB0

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

// A sound-effect bank: the sound opcodes put its id in the high half of the sound number.
typedef struct {
    /* 0x00 */ u8 unk0[0x14];
    /* 0x14 */ u16 bankId;
} BattleSoundBank;

extern s32 g_AnimScriptExtraTicks;
extern s32 g_WorkListCurTimer;
extern BattleSoundBank* g_BattleSoundBankMain;
extern MATRIX g_GfxBaseMatrix;
// battle's g_BattleActingSprite; the main exe names overlay addresses as splat does, its symbol
// table being loaded by every overlay.
extern SpriteData* D_800C3E1C;
extern SpriteData* g_BattleActorList[];
extern IVEC3 g_BattleCameraScriptEye;
extern IVEC3 g_BattleCameraScriptLookAt;
extern SpriteAnimPackage g_SpriteAnimPackageDirs5;

extern s16 SpriteComputeAngleFromPoints(DVECTOR from, DVECTOR to);
extern void* memcpy(u_char* pDst, u_char* pSrc, int size);
extern void SpriteSetSVec(SVEC* pVector, s16 x, s16 y, s16 z);
extern void SpriteSetDirection(SpriteData* pSpriteData, s16 direction);
extern void SpriteSetFacing(SpriteData* pSpriteData, s16 angle);
extern void ModelPacketSetBaseTexPage(s16 x, s16 y);
extern void func_800B2AEC(ModelPart* pModelPart, void* pPacket, void* pPacketCopy, s32 red, s32 green, s32 blue);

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
    case 0x8D: {
        SpriteAnimPackage* pPackage;

        pPackage = pSpriteData->pVramData;
        ModelPacketSetBaseTexPage(pPackage->tex.x, pPackage->tex.y);
        break;
    }
    case 0xC6:
        if (SPRITE_BITS(pSpriteData)->unkA8_0 == 1) {
            ((SpriteDataI3*)pSpriteData->pAnimState)->signal = pArgs[0];
        }
        break;
    case 0xC9:
        if (SPRITE_BITS(pSpriteData)->unkA8_0 == 1) {
            s32 value;

            value = SCRIPT_S16_AT(pArgs);
            ((SpriteDataI3*)pSpriteData->pAnimState)->signal = value;
        }
        break;
    case 0xC5: {
        s32 i;

        i = pArgs[0];
        i /= g_AnimScriptExtraTicks + 1;
        while (--i != -1) {
            SpriteApplyMovementStep(pSpriteData);
        }
        break;
    }
    case 0xB9: {
        BattleSoundBank* pBank;

        pBank = (BattleSoundBank*)pSpriteData->pSedsFile;
        if (pBank != NULL) {
            SoundPlaySoundEffectOnFreePair(pArgs[0] | (pBank->bankId << 16));
        }
        break;
    }
    case 0xB0:
        if (g_BattleSoundBankMain != NULL) {
            SoundPlaySoundEffectOnFreePair(pArgs[0] | (g_BattleSoundBankMain->bankId << 16));
        }
        break;
    case 0xCC:
        pSpriteData->field_0x88 = (u8*)pSpriteData->pSpriteBytecode + ((s16)(pArgs[1] << 8) | pArgs[0]);
        break;
    case 0x8C: {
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
    case 0x94:
        pOther = pSpriteData->pLinkedSprite;
        if (SPRITE_BITS(pSpriteData)->type == 2) {
            pSpriteData->pBase->rotation.y = pOther->direction;
            pSpriteData->field_0x3C_6 = 1;
        }
        break;
    case 0xA7: {
        s32 frames;

        if (pArgs[0] & 0x80) {
            frames = (pArgs[0] & 0x7F) + 1;
            g_WorkListCurTimer = frames;
        } else {
            frames = pArgs[0] + 1;
            frames = frames * SCRIPT_BITS(pSpriteData)->speed / 256;
            if (frames == 0) {
                frames = 1;
            }
            pSpriteData->animScriptWaitTimer += frames;
        }
        break;
    }
    case 0xFC: {
        u8* pStack;
        SpriteAnimPackage* pPackage;
        s32 x;
        s32 y;

        pStack = HeapAlloc(0x2000, 0);
        SetTempStack(pStack + 0x1F00);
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
    case 0xBF:
        pSpriteData->height = pArgs[0];
        break;
    case 0x96:
        WorkListsRemoveEntriesForData(pSpriteData->pAnimTask);
        break;
    case 0xA2:
        SPRITE_BITS(pSpriteData)->unk3C_8 = pArgs[0];
        break;
    case 0xCD:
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
                    pSpriteData->field_0x3C_6 = 1;
                }
            } else {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationX = angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.x = angle;
                    pSpriteData->field_0x3C_6 = 1;
                }
            }
        }
        break;
    case 0xCE: {
        s32 word;
        u16 value;
        s32 angle;
        s32 part;

        word = SCRIPT_S16_AT(pArgs);
        value = word;
        if (pSpriteData->pBase != NULL) {
            angle = (value & 0x1FF) << 3;
            part = ((u16)value >> 9) & 7;
            if (SCRIPT_BITS(pSpriteData)->mirrored) {
                angle = -angle;
            }
            if ((((u16)value >> 12) & 1) == 0) {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationY += angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.y += angle;
                    pSpriteData->field_0x3C_6 = 1;
                }
            } else {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationY = angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.y = angle;
                    pSpriteData->field_0x3C_6 = 1;
                }
            }
        }
        break;
    }
    case 0xCF: {
        s32 word;
        u16 value;
        s32 angle;
        s32 part;

        word = SCRIPT_S16_AT(pArgs);
        value = word;
        if (pSpriteData->pBase != NULL) {
            angle = (value & 0x1FF) << 3;
            part = ((u16)value >> 9) & 7;
            if (SCRIPT_BITS(pSpriteData)->mirrored) {
                angle = -angle;
            }
            if ((((u16)value >> 12) & 1) == 0) {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ += angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.z += angle;
                    pSpriteData->field_0x3C_6 = 1;
                }
            } else {
                if (part != 0) {
                    if (pSpriteData->pBase->pDirTransforms != NULL) {
                        (part + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = angle;
                    }
                } else {
                    pSpriteData->pBase->rotation.z = angle;
                    pSpriteData->field_0x3C_6 = 1;
                }
            }
        }
        break;
    }
    case 0xC0: {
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
    case 0xC1: {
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
    case 0xBC: {
        u8 mode;
        u8 isRelative;
        s32 part;

        mode = pArgs[0];
        if (mode & 0x80) {
            isRelative = SPRITE_BITS(pSpriteData)->unk3C_24;
            part = mode & 0x3F;
            switch (part) {
            case 0x26:
                vec.vx = g_BattleStateWork.slots[SPRITE_SLOT(pSpriteData)].x;
                vec.vz = g_BattleStateWork.slots[SPRITE_SLOT(pSpriteData)].z;
                vec.vy = 0;
                break;
            case 0x24:
                ((WorkListEntry*)pSpriteData->pAnimTask)->keptOnOwnerRemoval = 1;
                goto ownPosition;
            case 0x25:
                ((WorkListEntry*)pSpriteData->pAnimTask)->keptOnOwnerRemoval = 0;
                goto ownPosition;
            case 0x17:
                ReadGeomOffset(&out.vx, &out.vy);
                vec.vx = (0xA0 - out.vx) * 2;
                vec.vy = (0x70 - out.vy) * 2;
                vec.vz = pSpriteData->position.z >> 16;
                isRelative = 0;
                break;
            case 0x18:
            ownPosition:
                isRelative = 0;
                SET_VEC_TO_SPRITE(&vec, pSpriteData);
                break;
            case 0x16:
                pOther = pSpriteData->pLinkedSprite;
                isRelative = 0;
                SET_VEC_TO_SPRITE(&vec, pOther);
                break;
            case 0x20:
                pOther = D_800C3E1C;
                goto offsetBy36;
            case 0x21:
                pOther = D_800C3E1C;
                goto offsetByMiddle;
            case 0x22:
                pOther = D_800C3E1C;
                goto offsetBy38;
            case 0x23:
                pOther = D_800C3E1C;
                goto offsetByHalf38;
            case 0x12:
                pOther = pSpriteData->pTargetEntitySprite;
            offsetBy36:
                SET_VEC_TO_SPRITE(&vec, pOther);
                vec.vy -= pOther->height;
                break;
            case 0x13:
                pOther = pSpriteData->pTargetEntitySprite;
            offsetByMiddle:
                SET_VEC_TO_SPRITE(&vec, pOther);
                vec.vy -= (u16)pOther->height - ((u16)pOther->height - (u16)pOther->halfHeight) / 2;
                break;
            case 0x14:
                pOther = pSpriteData->pTargetEntitySprite;
            offsetBy38:
                SET_VEC_TO_SPRITE(&vec, pOther);
                vec.vy -= pOther->halfHeight;
                break;
            case 0x15:
                pOther = pSpriteData->pTargetEntitySprite;
            offsetByHalf38:
                SET_VEC_TO_SPRITE(&vec, pOther);
                vec.vy -= pOther->halfHeight - (u16)pOther->halfHeight / 2;
                break;
            case 0x06:
                vec.vx = g_BattleCameraScriptEye.x >> 16;
                vec.vy = g_BattleCameraScriptEye.y >> 16;
                vec.vz = g_BattleCameraScriptEye.z >> 16;
                break;
            case 0x07:
                vec.vx = g_BattleCameraScriptLookAt.x >> 16;
                vec.vy = g_BattleCameraScriptLookAt.y >> 16;
                vec.vz = g_BattleCameraScriptLookAt.z >> 16;
                break;
            case 0x01:
                pOther = D_800C3E1C;
                goto spritePosition;
            case 0x09:
                part = 0xB;
                goto targetPart;
            case 0x08:
                part = 0xC;
                goto targetPart;
            case 0x0A:
                part = 0xD;
                goto targetPart;
            case 0x0B:
            case 0x0C:
            case 0x0D:
            case 0x0E:
            case 0x0F:
            case 0x10:
            case 0x11:
                pOther = pSpriteData->pLinkedSprite;
                if (pOther == NULL) {
                    break;
                }
                goto spritePart;
            targetPart:
                pOther = pSpriteData->pTargetEntitySprite;
            spritePart:
                if (pOther->pBase != NULL && SPRITE_BITS(pOther)->type == 1) {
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
                    if (SCRIPT_BITS(pOther)->mirrored) {
                        x = -x;
                    }
                    x = x * pOther->scale / 4096;
                    y = y * pOther->scale / 4096;
                    SpriteSetSVec(&vec, x + (pOther->position.x >> 16), y + (pOther->position.y >> 16),
                                  pOther->position.z >> 16);
                }
                break;
            case 0x19:
            case 0x1A:
            case 0x1B:
            case 0x1C:
            case 0x1D:
            case 0x1E:
            case 0x1F:
                pOther = D_800C3E1C;
                part -= 0xE;
                goto spritePart;
            case 0x00:
                pOther = pSpriteData->pTargetEntitySprite;
            spritePosition:
                SET_VEC_TO_SPRITE(&vec, pOther);
                break;
            case 0x02: {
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
            case 0x03:
                pOther = D_800C3E1C;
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
            case 0x04: {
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
            if (mode & 0x40) {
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
            if (pOther != NULL && pOther->pBase != NULL && SPRITE_BITS(pOther)->type == 1) {
                s32 x;
                s32 y;

                if (pOther->pBase->pDirTransforms != NULL) {
                    y = (s8)(mode + pOther->pBase->pDirTransforms->dirTransforms)->translationY;
                    x = (s8)(mode + pOther->pBase->pDirTransforms->dirTransforms)->translationX;
                } else {
                    x = 0;
                    y = 0;
                }
                if (SPRITE_BITS(pOther)->flipX) {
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
    case 0xD1: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar *= *(u8*)AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1);
        break;
    }
    case 0xD2:
    case 0xD5: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar /= *(u8*)AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1);
        break;
    }
    case 0xE5: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar = ((rand() & 0xFF) * pArgs[1]) >> 8;
        break;
    }
    case 0xD6: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar += pArgs[1];
        break;
    }
    case 0xD7: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar *= (s8)pArgs[1];
        break;
    }
    case 0xD8: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar /= (s8)pArgs[1];
        break;
    }
    case 0xD9: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar <<= (s8)pArgs[1];
        break;
    }
    case 0xDA: {
        s8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar >>= (s8)pArgs[1];
        break;
    }
    case 0xDB: {
        u8* pVar;
        s32 value;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        value = (pVar[1] << 8 | pVar[0]) << (s8)pArgs[1];
        pVar[0] = value;
        pVar[1] = value >> 8;
        break;
    }
    case 0xDC: {
        u8* pVar;
        s32 value;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        value = (pVar[1] << 8 | pVar[0]) >> (s8)pArgs[1];
        pVar[0] = value;
        pVar[1] = value >> 8;
        break;
    }
    case 0xD0:
    case 0xD3:
    case 0xDD:
    case 0xDE: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar += *(u8*)AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1);
        break;
    }
    case 0xA4:
        SpritePlayAnimation(pSpriteData->pTargetEntitySprite, (s8)pArgs[0]);
        break;
    case 0xDF: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        *pVar = pArgs[1];
        break;
    }
    case 0xE6: {
        u8* pVar;

        pVar = AnimScriptResolveVariablePointer(pSpriteData, pArgs);
        pVar[0] = pArgs[1];
        pVar[1] = 0;
        break;
    }
    case 0x91:
        pSpriteData->prim &= 0xFE;
        SpriteRefreshFrameColors(pSpriteData);
        break;
    case 0x92:
        pSpriteData->prim |= 1;
        SpriteRefreshFrameColors(pSpriteData);
        break;
    case 0xBB:
        pSpriteData->otDepthOffset += (s8)pArgs[0];
        break;
    case 0x93:
        pOther = pSpriteData->pLinkedSprite;
        if (pOther != NULL && SPRITE_BITS(pSpriteData)->type != 0) {
            if (!SpriteAnimPackageTestFlag8000(((SpriteAnimPackage*)pSpriteData->pVramData)->pFrames)) {
                SPRITE_BITS(pSpriteData)->animType = 0xE;
            }
            if (pSpriteData->pBase != NULL && pOther->pBase->pDirTransforms != NULL) {
                s32 i;

                SpriteEnsureDirTransforms(pSpriteData);
                for (i = 0; i != NUM_8DIR_MOVEMENT_DIRECTIONS; i++) {
                    pSpriteData->pBase->pDirTransforms->dirTransforms[i] =
                        pOther->pBase->pDirTransforms->dirTransforms[i];
                }
                *(SpriteOffset*)&pSpriteData->pBase->offsetX = *(SpriteOffset*)&pOther->pBase->offsetX;
            }
            SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame);
        }
        break;
    case 0xBA:
        SpriteSetDirectionAndRefreshFrames(pSpriteData, pArgs[0]);
        break;
    case 0xF1: {
        SpriteModelBase* pModel;

        pModel = (SpriteModelBase*)pSpriteData->pBase;
        pSpriteData->red = pArgs[0];
        pSpriteData->green = pArgs[1];
        pSpriteData->blue = pArgs[2];
        if (SPRITE_BITS(pSpriteData)->type == 2) {
            pModel->red = pArgs[0];
            pModel->green = pArgs[1];
            pModel->blue = pArgs[2];
        }
        if (SPRITE_BITS(pSpriteData)->type == 1) {
            SpriteRefreshFrameColors(pSpriteData);
        }
        break;
    }
    case 0xF2: {
        SpriteModelBase* pModel;

        pModel = (SpriteModelBase*)pSpriteData->pBase;
        pSpriteData->red = SpriteColorAddClamp(pSpriteData->red, (s8)pArgs[0]);
        pSpriteData->green = SpriteColorAddClamp(pSpriteData->green, (s8)pArgs[1]);
        pSpriteData->blue = SpriteColorAddClamp(pSpriteData->blue, (s8)pArgs[2]);
        if (SPRITE_BITS(pSpriteData)->type == 2) {
            pModel->red += (s8)pArgs[0];
            pModel->green += (s8)pArgs[1];
            pModel->blue += (s8)pArgs[2];
        }
        if (SPRITE_BITS(pSpriteData)->type == 1) {
            SpriteRefreshFrameColors(pSpriteData);
        }
        if (SCRIPT_BITS(pSpriteData)->animType == 0xF && pSpriteData->pBase->pDirTransforms != NULL &&
            !SCRIPT_BITS(pSpriteData)->unk40_1) {
            func_800B2AEC(((SpriteModelBase*)pSpriteData->pBase)->pModelPart, pSpriteData->pBase->pFramesData,
                          pSpriteData->pBase->pCurRenderFramesData, pModel->red, pModel->green, pModel->blue);
        }
        break;
    }
    case 0x90:
        if (pSpriteData->pCurAnimFile == pSpriteData->pDefaultAnimFile) {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pSpecialAnimFile);
            SPRITE_BITS(pSpriteData)->unkB0_10 = 1;
        } else {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pDefaultAnimFile);
            SPRITE_BITS(pSpriteData)->unkB0_10 = 0;
        }
        break;
    case 0xF5: {
        ModelPart* pPart;
        ModelPart* pModel;

        HeapChangeCurrentUser(5, 0);
        pModel = (ModelPart*)(SCRIPT_S24_AT(pArgs) + (s32)pArgs);
        pPart = pModel;
        ModelPartResolvePointers(pModel);
        if (pSpriteData->pBase->pFramesData != NULL) {
            HeapFree(pSpriteData->pBase->pFramesData);
        }
        ModelAllocatePackets(pPart, &pSpriteData->pBase->pFramesData, &pSpriteData->pBase->pCurRenderFramesData);
        ModelInitializePacket(pPart, pSpriteData->pBase->pFramesData, 0);
        memcpy(pSpriteData->pBase->pCurRenderFramesData, pSpriteData->pBase->pFramesData,
               pPart->unk20[1].modelPacketSize);
        pSpriteData->pBase->pDirTransforms = (SpriteDirectionTransforms*)pPart;
        break;
    }
    case 0xF6: {
        ModelPart* pPart;
        ModelFileHeader* pModel;

        HeapChangeCurrentUser(5, 0);
        pModel = (ModelFileHeader*)(SCRIPT_S24_AT(pArgs) + (s32)pArgs);
        ModelResolvePointers(pModel);
        pPart = pModel->modelParts;
        if (pSpriteData->pBase->pFramesData != NULL) {
            HeapFree(pSpriteData->pBase->pFramesData);
        }
        ModelAllocatePackets(pPart, &pSpriteData->pBase->pFramesData, &pSpriteData->pBase->pCurRenderFramesData);
        ModelInitializePacket(pPart, pSpriteData->pBase->pFramesData, 0);
        memcpy(pSpriteData->pBase->pCurRenderFramesData, pSpriteData->pBase->pFramesData,
               pPart->unk20[1].modelPacketSize);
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
               pPart->unk20[1].modelPacketSize);
        (*(s32**)((u8*)pUnset + 0x10))[1] = 0;
        pSpriteData->pBase->pDirTransforms = (SpriteDirectionTransforms*)pPart;
        break;
    }
    case 0xB5: {
        s32 scale;

        scale = pArgs[0];
        if (SPRITE_BITS(pSpriteData)->type != 0) {
            SpriteSetScale(pSpriteData, (s16)(scale << 8));
        }
        break;
    }
    case 0xE7: {
        s32 delta;

        delta = SCRIPT_S16_AT(pArgs) << 1;
        SpriteSetScale(pSpriteData, pSpriteData->scale + (s16)delta);
        break;
    }
    case 0xE9: {
        s32 delta;

        delta = SCRIPT_S16_AT(pArgs) << 1;
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->scale.x += delta;
            pSpriteData->field_0x3C_6 = 1;
        }
        break;
    }
    case 0xEA: {
        s32 delta;

        delta = SCRIPT_S16_AT(pArgs) << 1;
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->scale.y += delta;
            pSpriteData->field_0x3C_6 = 1;
        }
        break;
    }
    case 0xEB: {
        s32 delta;

        delta = SCRIPT_S16_AT(pArgs) << 1;
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->scale.z += delta;
            pSpriteData->field_0x3C_6 = 1;
        }
        break;
    }
    case 0xBD: {
        u8* pAnimations;

        pAnimations = g_SpriteAnimPackageDirs5.pAnimations;
        SpriteSpawnChild(pSpriteData, ((u16*)pAnimations)[pArgs[0] + 1] + (s32)pAnimations, pSpriteData->pVramData);
        break;
    }
    case 0xE0:
        SpriteSpawnChild(pSpriteData, pArgs + (((s8)pArgs[1] << 8) + pArgs[0]), pSpriteData->pVramData);
        break;
    case 0xAD:
        SPRITE_BITS(pSpriteData)->unkA8_1 = pArgs[0];
        break;
    case 0xB4:
        AnimScriptStackPushU8(pSpriteData, pArgs[0]);
        break;
    case 0xB8: {
        s32 count;

        count = (s8)pArgs[0];
        pSpriteData->stackIndex -= count;
        break;
    }
    case 0xB3:
        SPRITE_BITS(pSpriteData)->unkA8_11 = (s8)pArgs[0];
        break;
    case 0xAE: {
        s32 angle;

        angle = (s8)pArgs[0] << 4;
        if (SCRIPT_BITS(pSpriteData)->mirrored) {
            angle = -angle;
        }
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->rotation.z += angle;
            pSpriteData->field_0x3C_6 = 1;
        }
        break;
    }
    case 0xB6:
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->rotation.x += (s8)pArgs[0] << 4;
            pSpriteData->field_0x3C_6 = 1;
        }
        break;
    case 0xB7:
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->rotation.y += (s8)pArgs[0] << 4;
            pSpriteData->field_0x3C_6 = 1;
        }
        break;
    case 0xAF: {
        s32 angle;

        angle = (s8)pArgs[0] << 4;
        if (SCRIPT_BITS(pSpriteData)->mirrored) {
            angle = -angle;
        }
        if (pSpriteData->pBase != NULL) {
            pSpriteData->pBase->rotation.z = angle;
            pSpriteData->field_0x3C_6 = 1;
        }
        break;
    }
    case 0xC4: {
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
    case 0xAC: {
        s32 angle;

        angle = (rand() & 0xFF) * pArgs[0] / 256;
        angle -= pArgs[0] >> 1;
        angle <<= 4;
        SpriteSetDirection(pSpriteData, pSpriteData->direction + angle);
        break;
    }
    case 0xA9: {
        s32 offset;

        offset = SpriteScaleValue(pSpriteData, (s8)pArgs[0] * pSpriteData->scale / 4096) << 16;
        if (SCRIPT_BITS(pSpriteData)->mirrored) {
            offset = -offset;
        }
        pSpriteData->position.x += offset;
        break;
    }
    case 0xAA:
        pSpriteData->position.y += SpriteScaleValue(pSpriteData, (s8)pArgs[0] * pSpriteData->scale / 4096) << 16;
        break;
    case 0xAB:
        pSpriteData->position.z += SpriteScaleValue(pSpriteData, (s8)pArgs[0] * pSpriteData->scale / 4096) << 16;
        break;
    case 0xA8:
        pSpriteData->direction += (s8)pArgs[0] << 4;
        SpriteUpdateMoveStep(pSpriteData);
        break;
    case 0x8A:
        pSpriteData->step.x = 0;
        pSpriteData->step.z = 0;
        pSpriteData->moveSpeed = 0;
        break;
    case 0xA3:
        if (SPRITE_BITS(pSpriteData)->unkA8_0 == 1 && ((SpriteDataI3*)pSpriteData->pAnimState)->field_0x4 != 0) {
            pSpriteData->gravity = ((SpriteDataI3*)pSpriteData->pAnimState)->field_0x4;
        } else {
            s32 factor;

            pSpriteData->gravity = (((s8)pArgs[0] << 6) * pSpriteData->motionScale / 4096) << 5;
            factor = 0x10000 / SCRIPT_BITS(pSpriteData)->speed;
            pSpriteData->gravity = (s32)pSpriteData->gravity * (factor * factor / 256);
            pSpriteData->gravity = (s32)pSpriteData->gravity / 256;
            pSpriteData->gravity *= (g_AnimScriptExtraTicks + 1) * (g_AnimScriptExtraTicks + 1);
        }
        break;
    case 0xA5:
        pSpriteData->moveSpeed +=
            ((s8)pArgs[0] << 4) * (g_AnimScriptExtraTicks + 1) * pSpriteData->motionScale / 4096 << 8;
        SpriteUpdateMoveStep(pSpriteData);
        break;
    case 0xA6:
        if (SPRITE_BITS(pSpriteData)->unkA8_0 != 1) {
            pSpriteData->step.y +=
                (((s8)pArgs[0] << 4) * (g_AnimScriptExtraTicks + 1) * pSpriteData->motionScale / 4096 << 16) /
                SCRIPT_BITS(pSpriteData)->speed;
        }
        break;
    case 0xA0:
        pSpriteData->moveSpeed =
            ((s8)pArgs[0] << 4) * (g_AnimScriptExtraTicks + 1) * pSpriteData->motionScale / 4096 << 8;
        SpriteUpdateMoveStep(pSpriteData);
        break;
    case 0xA1:
        if (SPRITE_BITS(pSpriteData)->unkA8_0 == 1 && ((SpriteDataI3*)pSpriteData->pAnimState)->field_0x0 != 0) {
            pSpriteData->step.y = ((SpriteDataI3*)pSpriteData->pAnimState)->field_0x0;
        } else {
            pSpriteData->step.y =
                ((s8)pArgs[0] << 4) * (g_AnimScriptExtraTicks + 1) * pSpriteData->motionScale / 4096 << 8;
        }
        pSpriteData->step.y <<= 8;
        pSpriteData->step.y /= SCRIPT_BITS(pSpriteData)->speed;
        break;
    case 0xED:
        pSpriteData->position.x = SCRIPT_WORD_AT(pArgs) << 16;
        break;
    case 0xEE:
        pSpriteData->position.y = (pSpriteData->groundY + SCRIPT_WORD_AT(pArgs) * pSpriteData->scale / 4096) << 16;
        break;
    case 0xEF:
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
    pSpriteData->prim |= 1;
    SpriteRefreshFrameColors(pSpriteData);
}

void SpriteSetColor(SpriteData *pSpriteData, u8 red, u8 green, u8 blue) {
    pSpriteData->red = red;
    pSpriteData->green = green;
    pSpriteData->blue = blue;
    pSpriteData->prim &= 0xFE;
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
    pSpriteData->field_0x40 = (pSpriteData->field_0x40 & 0xFFFFE0FF) | ((shift & 0x1F) << 8);
}

// stackIndex is a signed offset into stack[] (pushes move it below zero), even
// though the field itself is a u8.
/*
Matches on GCC 2.7.2-970404, ASPSX 2.67
Co-Authored-By: Mc-muffin <Mc-muffin@users.noreply.github.com>
*/
u_char AnimScriptStackPopU8(SpriteData* pSpriteData) {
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

// Animation state copied in and out of a script suspension record (see SpriteRestoreAnimState).
// The offsets are the record's own, not SpriteData's.
typedef struct {
    /* 0x00 */ IVEC3 position; // SpriteData.position
    /* 0x0C */ s32 pad0C;
    /* 0x10 */ u16 facingAngle; // SpriteData.facingAngle
    /* 0x12 */ u16 animIndex; // flags_0xA8 bits 11..16
    /* 0x14 */ s16 animId; // top byte of flags_0xAC
    /* 0x16 */ s16 animFlags; // low byte of flags_0xB0
    /* 0x18 */ s16 scriptIndex; // flags_0xA8 bits 22..27
    /* 0x1C */ s32 stepYOverride; // pAnimState->field_0x0
    /* 0x20 */ s32 gravityOverride; // pAnimState->field_0x4
    /* 0x24 */ u16 scaleX; // SpriteData.pBase->scale
    /* 0x26 */ u16 scaleY;
    /* 0x28 */ u16 scaleZ;
    /* 0x2A */ u16 scale; // SpriteData.scale
    /* 0x2C */ u16 moveScale; // SpriteData.motionScale
} SpriteAnimState; // Size: 0x30

extern void AnimScriptTick(SpriteData* pSpriteData);
extern void SpritePlayAnimation(SpriteData* pSpriteData, s32 animId);

// flags_0xAC keeps the animation id in its top byte and flags_0xB0 the animation
// flag byte in its low byte.
void SpriteRestoreAnimState(SpriteData* pSpriteData, SpriteAnimState* pState) {
    s32 savedExtraTicks = g_AnimScriptExtraTicks;

    g_AnimScriptExtraTicks = 0;
    pSpriteData->facingAngle = pState->facingAngle;
    pSpriteData->flags_0xAC.bytes[3] = (u8)pState->animId;
    pSpriteData->flags_0xB0.bytes[0] = (u8)pState->animFlags;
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
    ((SpriteDataI3*)pSpriteData->pAnimState)->field_0x0 = pState->stepYOverride;
    ((SpriteDataI3*)pSpriteData->pAnimState)->field_0x4 = pState->gravityOverride;
    g_AnimScriptExtraTicks = savedExtraTicks;
}

void SpriteSaveAnimState(SpriteData* pSpriteData, SpriteAnimState* pState) {
    pState->position.x = pSpriteData->position.x;
    pState->position.y = pSpriteData->position.y;
    pState->position.z = pSpriteData->position.z;
    pState->facingAngle = (u16)pSpriteData->facingAngle;
    pState->animIndex = (u32)pSpriteData->flags_0xA8 >> 11 & 0x3F;
    pState->animId = (s8)pSpriteData->flags_0xAC.bytes[3];
    pState->animFlags = (s8)pSpriteData->flags_0xB0.bytes[0];
    pState->scriptIndex = (u32)pSpriteData->flags_0xA8 >> 22 & 0x3F;
    pState->stepYOverride = ((SpriteDataI3*)pSpriteData->pAnimState)->field_0x0;
    pState->gravityOverride = ((SpriteDataI3*)pSpriteData->pAnimState)->field_0x4;
    pState->scaleX = (u16)pSpriteData->pBase->scale.x;
    pState->scaleY = (u16)pSpriteData->pBase->scale.y;
    pState->scaleZ = (u16)pSpriteData->pBase->scale.z;
    pState->moveScale = (u16)pSpriteData->motionScale;
    pState->scale = (u16)pSpriteData->scale;
}

void SpriteSetAnimFlags(SpriteData* pSpriteData, u8 animFlags) {
    pSpriteData->flags_0xB0.bytes[0] = animFlags;
}

void SpriteSetMoveSpeed(SpriteData* pSpriteData, s32 moveSpeed) {
    pSpriteData->moveSpeed = moveSpeed;
    SpriteUpdateMoveStep(pSpriteData);
}

void SpriteSetDirection(SpriteData* pSpriteData, s16 direction) {
    pSpriteData->direction = direction;
    SpriteUpdateMoveStep(pSpriteData);
}

void SpriteSetScale(SpriteData* pSpriteData, short scale) {
    SpriteDataI1* pBase = pSpriteData->pBase;
    if (pBase) {
        pSpriteData->scale = scale;
        pBase->scale.z = scale;
        pBase->scale.y = scale;
        pBase->scale.x = scale;
        pSpriteData->field_0x3C_6 = 0x1;
    }
}

// Recompute transform matrix if flag is set
void SpriteUpdateTransformMatrix(SpriteData* pSpriteData) {
    if (pSpriteData->field_0x3C_6 & 0x1) {
        SpriteComputeTransformMatrix(pSpriteData);
        pSpriteData->field_0x3C_6 = 0x0;
    }
}

extern MATRIX g_SpriteIdentityMatrix;

void SpriteComputeTransformMatrix(SpriteData* pSpriteData) {
    VECTOR unused;
    VECTOR scale;
    VECTOR scale2;
    MATRIX rotationMatrix;
    MATRIX transformMatrix;
    
    if (!(pSpriteData->field_0x40 & 1)) {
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
    if (pSpriteData->field_0x3A) {
        scale.vx = pSpriteData->field_0x3A >> 1;
        scale.vy = pSpriteData->field_0x3A >> 1;
        scale.vz = pSpriteData->field_0x3A >> 1;
        ScaleMatrix(&pSpriteData->pBase->transformMatrix, &scale);
    }
}

// Set animation package
extern u8 g_IsBattle;
extern u8 g_BattleStageFileLoadDone;
extern u8 g_BattleRequestedStageFileId;

void SpriteSetupAnimPackage(SpriteAnimPackage* pAnimPackage, SpriteAnimPackageFileHeader* pAnimPackageFile, SVEC2 tex,
                   SVEC2 clut, u32 field_0x3C_1) {
    s32 numAnimations;

    pAnimPackage->tex = tex;
    pAnimPackage->clut = clut;
    pAnimPackage->pPalette = (void*)(pAnimPackageFile->paletteOffset + (mem_addr)pAnimPackageFile);
    pAnimPackage->pFrames = (void*)(pAnimPackageFile->framesOffset + (mem_addr)pAnimPackageFile);
    pAnimPackage->pAnimations = (void*)(pAnimPackageFile->animationsOffset + (mem_addr)pAnimPackageFile);
    g_BattleStageFileLoadDone = 0;

    if (g_IsBattle) {
        numAnimations = (*(u16*)pAnimPackage->pAnimations >> 6) & 0x3F;

        if (numAnimations != 0) {
            g_BattleRequestedStageFileId = numAnimations;
        }
    }
}

extern s32 SpriteAnimPackageTestFlag8000(void*);
extern void SpriteSetupAnimPackage(SpriteAnimPackage*, SpriteAnimPackageFileHeader*, SVEC2, SVEC2, u32);

void SpriteSetAnimFile(SpriteData* pSprite, SpriteAnimPackageFileHeader* pAnimPackageFile) {
    SpriteAnimPackage* pAnimPackage;
    SVEC2 unused[2];

    pAnimPackage = pSprite->pVramData;
    if (pAnimPackageFile) {
        if (pAnimPackageFile != pSprite->pCurAnimFile) {
            SpriteSetupAnimPackage(pAnimPackage, pAnimPackageFile, pAnimPackage->tex, pAnimPackage->clut, pSprite->field_0x3C_1);
            pSprite->pCurAnimFile = pAnimPackageFile;
            pSprite->field_0x3C_3 = 1;
        }

        // Is battle?
        if (g_IsBattle) {
            // Is not VRAM Pre-backed?
            if (!SpriteAnimPackageTestFlag8000(pAnimPackage->pFrames)) {
                pAnimPackage->tex.y = 0x100;
                pAnimPackage->tex.x = 0x300;
                return;
            }
            pAnimPackage->tex = *(SVEC2*)(pSprite->pAnimState + 0xE);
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
    oldDirection = ((SpriteBitsView*)pSpriteData)->unkA8_17;
    if ((angle + 0x400) & 1) {
        ((SpriteBitsView*)pSpriteData)->unkAC_2 = 1;
    } else {
        ((SpriteBitsView*)pSpriteData)->unkAC_2 = 0;
    }
    if (pSpriteData->pDefaultAnimFile != NULL) {
        switch (((SpriteBitsView*)pSpriteData)->unkA8_20) {
        case 0:
            if (((s16)(angle + 0x400) & 0xFFF) > 0x800) {
                ((SpriteBitsView*)pSpriteData)->unkAC_2 = 1;
            } else {
                ((SpriteBitsView*)pSpriteData)->unkAC_2 = 0;
            }
            pAnim = pSpriteData->pCurAnimation;
            frameOffset = pAnim->frameOffsets[0];
            ((SpriteBitsView*)pSpriteData)->unkA8_17 = 0;
            pSpriteData->field_0x5C = (u32)&CUR_ANIM(pSpriteData)->frameOffsets[1];
            pSpriteData->field_0x54 = frameOffset + (u32)pAnim->frameOffsets;
            break;
        case 1:
            angle = ((angle + 0x600) >> 10) & 3;
            direction = angle;
            if (direction < 3) {
                pSpriteData->field_0x54 = ANIM_FRAMES(pSpriteData, direction);
                ((SpriteBitsView*)pSpriteData)->unkAC_2 = 0;
            } else {
                pSpriteData->field_0x54 = ANIM_FRAMES(pSpriteData, 1);
                ((SpriteBitsView*)pSpriteData)->unkAC_2 = 1;
            }
            ((SpriteBitsView*)pSpriteData)->unkA8_17 = angle;
            break;
        case 2:
            angle = ((angle + 0x500) >> 9) & 7;
            direction = angle;
            if (direction < 5) {
                pSpriteData->field_0x54 = ANIM_FRAMES(pSpriteData, direction);
                ((SpriteBitsView*)pSpriteData)->unkAC_2 = 0;
            } else {
                angle = (angle - 5) ^ 3;
                pSpriteData->field_0x54 = ANIM_FRAMES(pSpriteData, angle);
                ((SpriteBitsView*)pSpriteData)->unkAC_2 = 1;
            }
            ((SpriteBitsView*)pSpriteData)->unkA8_17 = angle;
            break;
        }
        if (oldDirection != ((SpriteBitsView*)pSpriteData)->unkA8_17) {
            waitTimer = pSpriteData->animScriptWaitTimer;
            pOldBytecode = pSpriteData->pSpriteBytecode;
            scriptIndex = ((SpriteBitsView*)pSpriteData)->unkA8_22;
            pSpriteData->pSpriteBytecode =
                (void*)(CUR_ANIM(pSpriteData)->scriptOffset + (u32)&CUR_ANIM(pSpriteData)->scriptOffset);
            ((SpriteBitsView*)pSpriteData)->unkA8_11 = 0x3F;
            ((SpriteBitsView*)pSpriteData)->unkA8_22 = 0;
            SpriteAnimScriptRunCommands(pSpriteData, pOldBytecode, scriptIndex);
            pSpriteData->animScriptWaitTimer = waitTimer;
        }
        ((SpriteBitsView*)pSpriteData)->flipX = (((SpriteBitsView*)pSpriteData)->unkAC_3 & 1) ^ ((SpriteBitsView*)pSpriteData)->unkAC_2;
    }
}















// SpriteData's 0x3C flag word: the shared header only splits bits 20-31 into fields,
// so the flip bit this VM mirrors the animation flags into sits inside its 20-bit
// field_0x3C_0 (the same view system/temp1.c declares for the word).
typedef union {
    /* 0x0 */ u32 flags;
    /* 0x0 */ u8 bytes[4];
    struct {
        /* 0x0 */ u32 unk0 : 3;
        /* 0x3 */ u32 flipX : 1;
    } fields;
} SpriteTransformFlags;

typedef struct {
    /* 0x00 */ u8 unk0[0x3C];
    /* 0x3C */ SpriteTransformFlags flags_0x3C;
} SpriteTransformFlagsView;

// flags_0xA8's frame counter (bits 11..16) and script index (bits 22..27) are read and
// written whole, so both live in masks rather than bitfields.
#define ANIM_SCRIPT_FRAME_COUNTER_MASK 0xFFFE07FF
#define ANIM_SCRIPT_FRAME_COUNTER_SHIFT 11
#define ANIM_SCRIPT_SCRIPT_INDEX_MASK 0xF03FFFFF
#define ANIM_SCRIPT_SCRIPT_INDEX_SHIFT 22
#define ANIM_SCRIPT_COUNTER_MASK 0x3F
#define ANIM_SCRIPT_COUNTER(word, shift) (((u32)(word) >> (shift)) & ANIM_SCRIPT_COUNTER_MASK)
// The transform's flip bit mirrors the two animation flip bits: set when they differ.
#define ANIM_SCRIPT_FLIP_BIT 8

// Control opcodes of the animation bytecode, each named from what its arm below does.
#define ANIM_SCRIPT_CMD_SET_FRAME 0xBE        // sets curSpriteFrame and the flip bits
#define ANIM_SCRIPT_CMD_CALL 0xE2             // subroutine call through AnimScriptStackPushU24
#define ANIM_SCRIPT_CMD_SET_FRAME_COUNTER 0xB3 // writes flags_0xA8's frame-counter field

extern u8 g_AnimScriptCommandLengths[]; // instruction length per opcode
extern void SpriteAnimFrameListSetFrame(SpriteData* pSpriteData, s32 frame);
extern void SpriteSetFrameFromAnimIndex(SpriteData* pSpriteData);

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
    u32 transformFlags;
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
        if (code < 0x80) {
            pSpriteData->pSpriteBytecode = pArg;
            if (code < 0x10) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame + 1);
                ticks = (code & 0xF) + 1;
            } else if (code < 0x20) {
                pSpriteData->flags_0xA8 =
                    (pSpriteData->flags_0xA8 & ANIM_SCRIPT_FRAME_COUNTER_MASK) |
                    (((ANIM_SCRIPT_COUNTER(pSpriteData->flags_0xA8, ANIM_SCRIPT_FRAME_COUNTER_SHIFT) + 1) &
                      ANIM_SCRIPT_COUNTER_MASK)
                     << ANIM_SCRIPT_FRAME_COUNTER_SHIFT);
                SpriteSetFrameFromAnimIndex(pSpriteData);
                ticks = (code & 0xF) + 1;
            } else if (code < 0x30) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame - 1);
                ticks = (code & 0xF) + 1;
            }
            if (code < 0x40) {
                ticks = (code & 0xF) + 1;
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
            case 0x80:
            case 0x81:
            case 0x82:
                return;
            case ANIM_SCRIPT_CMD_SET_FRAME:
                flipFlags = pSpriteData->flags_0xAC.flags;
                value = pBytecode[1] | (pBytecode[2] << 8);
                flipFlags &= ~ANIM_SCRIPT_FLIP_BIT;
                flipFlags |= ((u32)value >> 6) & ANIM_SCRIPT_FLIP_BIT;
                transformFlags = ((SpriteTransformFlagsView*)pSpriteData)->flags_0x3C.flags;
                ((SpriteTransformFlagsView*)pSpriteData)->flags_0x3C.flags =
                    (transformFlags & ~ANIM_SCRIPT_FLIP_BIT) |
                    ((((flipFlags >> 3) & 1) ^ ((flipFlags >> 2) & 1)) << 3);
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
            case 0x86:
                if (pBytecode == pEnd) {
                    return;
                }
                break;
            case 0x87:
                if (pBytecode == pEnd) {
                    return;
                }
                break;
            case 0x97:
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
