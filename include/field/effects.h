#ifndef _XENO_FIELD_EFFECTS_H
#define _XENO_FIELD_EFFECTS_H

#include "psyq/libgpu.h"

typedef struct {
    short isActive;
    short isStopping;    // Set when a script starts the ramp to zero
    short duration;
    char _pad[2];
    // The wave, in 16.16; each value steps towards its target by the matching delta.
    int amplitudeX;
    int amplitudeY;
    int columnPhaseStep;
    int rowPhaseStep;
    int columnPhaseSpeed;
    int rowPhaseSpeed;
    int amplitudeXDelta;
    int amplitudeYDelta;
    int columnPhaseStepDelta;
    int rowPhaseStepDelta;
    int columnPhaseSpeedDelta;
    int rowPhaseSpeedDelta;
    short columnPhase;
    short rowPhase;
    DR_MOVE* moveBuffer0;
    DR_MOVE* moveBuffer1;
    POLY_FT4* primBuffer0;
    POLY_FT4* primBuffer1;
} FieldDistortion;

// FieldFade colours are 8.8 fixed point; this is a fully covering channel
#define FIELD_FADE_LEVEL_MAX 0xFF00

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

// Shared by several field units
extern void FieldDistortionDraw(void);
extern void FieldDistortionInitialize(int isResume);
extern void FieldFadeDraw(u_long* ot, int renderContext);
extern void FieldFadeInitialize(void);
extern void FieldFadeInitializePrimitives(int index);
extern void FieldFadeOut(int duration);
extern void FieldFadeSetParameters(int index, int duration, int red, int green, int blue, int semitransparency);
extern void FieldFadeUpdateAndDraw(u_long* ot, int contextIndex);

#endif
