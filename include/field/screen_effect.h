#ifndef _XENO_FIELD_SCREEN_EFFECT_H
#define _XENO_FIELD_SCREEN_EFFECT_H

#include "common.h"
#include "psyq/libgte.h"

// The arguments of func_8002709C, which builds the effect's quad banks
typedef struct {
    /* 0x00 */ s16 width;
    /* 0x02 */ s16 height;
    /* 0x04 */ s16 unk4;
    /* 0x06 */ s16 unk6;
    /* 0x08 */ s16 clutX;
    /* 0x0A */ s16 clutY;
    /* 0x0C */ s16 unkC;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ VECTOR unk10;
} FieldScreenEffectConfig; // Size: 0x20

typedef struct {
    /* 0x00 */ u8 unk0;
    /* 0x01 */ u8 unk1;
    /* 0x02 */ u8 unk2;
    /* 0x03 */ u8 unk3;
    /* 0x04 */ u8 unk4;
    /* 0x05 */ u8 unk5;
    /* 0x06 */ u8 unk6;
    /* 0x07 */ u8 unk7;
    /* 0x08 */ u8 unk8;
    /* 0x09 */ u8 unk9;
    /* 0x0A */ u8 unkA;
    /* 0x0B */ u8 unkB;
    /* 0x0C */ s16 unkC;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ s16 unk10;
} FieldScreenEffectParams; // Size: 0x12

// The full-screen effect. FieldSaveStateToSaveBlock saves the whole record for the world map in one copy.
typedef struct {
    /* 0x00 */ void* pQuadBanks;
    /* 0x04 */ FieldScreenEffectConfig config;
    /* 0x24 */ FieldScreenEffectParams params;
    /* 0x36 */ s16 isEnabled;
} FieldScreenEffect; // Size: 0x38

extern FieldScreenEffect g_FieldScreenEffect;

#endif
