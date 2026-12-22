#ifndef _XENO_FIELD_EFFECTS_H
#define _XENO_FIELD_EFFECTS_H

#include "psyq/libgpu.h"

typedef struct {
    short isActive;
    short isFinished;
    short duration;
    char _pad[2];
    // The wave, in 16.16; each value steps towards its target by the matching delta.
    int amplitudeX;
    int amplitudeY;
    int columnPhaseStep;
    int rowPhaseStep;
    int columnPhaseSpeed;
    int rowPhaseSpeed;
    int delta1;
    int delta2;
    int delta3;
    int delta4;
    int delta5;
    int delta6;
    short columnPhase;
    short rowPhase;
    DR_MOVE* buffer0;
    DR_MOVE* buffer1;
    POLY_FT4* buffer2;
    POLY_FT4* buffer3;
} FieldDistortion;

typedef struct {
    DR_MODE drawModes[2];
    TILE tiles[2];
    int r0;
    int g0;
    int b0;
    int redDelta;
    int greenDelta;
    int blueDelta;
    short semitransparency;
    short isVisible;
    short duration;
    short _pad;
} FieldFade;

typedef struct {
    FieldDistortion distortion;
    FieldFade fades[2];
} FieldEffects;

extern FieldEffects g_FieldEffects;

#endif