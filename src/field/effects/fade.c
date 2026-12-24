#include "common.h"
#include "field/main.h"
#include "field/effects.h"

void FieldFadeInitialize(void) {
    FieldFadeInitializePrimitives(0);
    FieldFadeInitializePrimitives(1);
}

void FieldFadeUpdate(int index) {
    if (g_FieldEffects.fades[index].isVisible) {  

        if (g_FieldEffects.fades[index].duration <= 0) {
            g_FieldEffects.fades[index].duration = 0;
            if (
                g_FieldFadedOut != 1 &&
                g_FieldEffects.fades[index].r0 == 0 &&
                g_FieldEffects.fades[index].g0 == 0 &&
                g_FieldEffects.fades[index].b0 == 0
            ) {
                g_FieldEffects.fades[index].isVisible = 0;
            }
        } else {
            g_FieldEffects.fades[index].r0 += g_FieldEffects.fades[index].redDelta;
            if ((g_FieldEffects.fades[index].r0 >> 8) >= 0x100) {
                g_FieldEffects.fades[index].r0 = FIELD_FADE_LEVEL_MAX;
            }
            if (g_FieldEffects.fades[index].r0 < 0x0) {
                g_FieldEffects.fades[index].r0 = 0x0;
            }
            
            g_FieldEffects.fades[index].g0 += g_FieldEffects.fades[index].greenDelta;
            if ((g_FieldEffects.fades[index].g0 >> 8) >= 0x100) {
                g_FieldEffects.fades[index].g0 = FIELD_FADE_LEVEL_MAX;
            }
            if (g_FieldEffects.fades[index].g0 < 0x0) {
                g_FieldEffects.fades[index].g0 = 0x0;
            }

            g_FieldEffects.fades[index].b0 += g_FieldEffects.fades[index].blueDelta;
            if ((g_FieldEffects.fades[index].b0 >> 8) >= 0x100) {
                g_FieldEffects.fades[index].b0 = FIELD_FADE_LEVEL_MAX;
            }
            if (g_FieldEffects.fades[index].b0 < 0x0) {
                g_FieldEffects.fades[index].b0 = 0x0;
            }

            g_FieldEffects.fades[index].duration--;
        }
    }
}

void FieldFadeUpdateAndDraw(u_long* ot, int contextIndex) {
    if (g_FieldFadeUpdateMode == FIELD_FADE_UPDATE_ENABLED) {
        FieldFadeUpdate(0);
        FieldFadeUpdate(1);
    }
    FieldFadeDraw(ot, g_FieldCurRenderContextIndex);
}

void FieldFadeSetParameters(int index, int duration, int red, int green, int blue, int semitransparency) {
    g_FieldEffects.fades[index].duration = duration;
    g_FieldEffects.fades[index].isVisible = 1;
    g_FieldEffects.fades[index].semitransparency = semitransparency;
    g_FieldEffects.fades[index].redDelta = (red * 0x100 - g_FieldEffects.fades[index].r0) / duration;
    g_FieldEffects.fades[index].greenDelta = (green * 0x100 - g_FieldEffects.fades[index].g0) / duration;
    g_FieldEffects.fades[index].blueDelta = (blue * 0x100 - g_FieldEffects.fades[index].b0) / duration;
}

void FieldFadeOut(int duration) {
    if (g_FieldFadedOut != 1) {
        g_FieldFadedOut = 1;
        if (g_FieldFadeUpdateMode == FIELD_FADE_UPDATE_ENABLED) {
            g_FieldEffects.fades[0].b0 = 0;
            g_FieldEffects.fades[0].g0 = 0;
            g_FieldEffects.fades[0].r0 = 0;
            g_FieldEffects.fades[0].duration = duration;
            g_FieldEffects.fades[0].isVisible = 1;
            g_FieldEffects.fades[0].semitransparency = 2;
            g_FieldEffects.fades[0].blueDelta = FIELD_FADE_LEVEL_MAX / duration;
            g_FieldEffects.fades[0].greenDelta = FIELD_FADE_LEVEL_MAX / duration;
            g_FieldEffects.fades[0].redDelta = FIELD_FADE_LEVEL_MAX / duration;
        }
    }
}

void FieldFadeIn(int duration) {
    if (g_FieldFadedOut) {
        g_FieldFadedOut = 0;
        if (g_FieldFadeUpdateMode == FIELD_FADE_UPDATE_ENABLED) {
            g_FieldEffects.fades[0].b0 = FIELD_FADE_LEVEL_MAX;
            g_FieldEffects.fades[0].g0 = FIELD_FADE_LEVEL_MAX;
            g_FieldEffects.fades[0].r0 = FIELD_FADE_LEVEL_MAX;
            g_FieldEffects.fades[0].duration = duration;
            g_FieldEffects.fades[0].isVisible = 1;
            g_FieldEffects.fades[0].semitransparency = 2;
            g_FieldEffects.fades[0].blueDelta = -0x10000 / duration;
            g_FieldEffects.fades[0].greenDelta = -0x10000 / duration;
            g_FieldEffects.fades[0].redDelta = -0x10000 / duration;
        }
    }
}
