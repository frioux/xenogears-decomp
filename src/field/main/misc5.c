#include "common.h"
#include "field/main.h"
#include "field/actor.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "field/camera.h"
#include "field/effects.h"
#include "field/graphics.h"
#include "field/particles.h"
#include "system/archive.h"
#include "system/controller.h"
#include "main/game.h"

// Zoom fade effect: five texture tiles, FIELD_ZOOM_FADE_TILE_WIDTH pixels
// wide, two polygons each
#define FIELD_ZOOM_FADE_TILE_COUNT 5
#define FIELD_ZOOM_FADE_TILE_WIDTH 0x40

// Bytes one FIELD_ZOOM_FADE_TILE_WIDTH wide scanline of 16-bit texels occupies
#define FIELD_ZOOM_FADE_TILE_STRIDE 0x80

// Where the field's off-screen screen image sits in VRAM; the zoom fade tiles
// are stored inside it
#define FIELD_SCREEN_VRAM_X 0x2C0
#define FIELD_SCREEN_VRAM_Y 0x100

// g_FieldZoomFadeScale is ramped by FIELD_ZOOM_FADE_SCALE_STEP per frame, up to
// FIELD_ZOOM_FADE_SCALE_MAX; at FIELD_ZOOM_FADE_SCALE_UNITY the zoom fade draws
// its tiles 1:1
#define FIELD_ZOOM_FADE_SCALE_MAX 0x22C0
#define FIELD_ZOOM_FADE_SCALE_STEP 0x20
#define FIELD_ZOOM_FADE_SCALE_UNITY 0x1000

// The field fades between black and FIELD_FADE_COLOR_MAX, a 16.16 fixed point
// polygon colour (so >> 16 is the 0..0xFF channel value)
#define FIELD_FADE_COLOR_MAX 0x800000

// Frames a fade lasts when a scene teardown resets the fade duration to its
// default
#define FIELD_FADE_DURATION_DEFAULT 32

#define FIELD_SCREEN_CENTER_X (SCREEN_WIDTH / 2)
#define FIELD_SCREEN_CENTER_Y (SCREEN_HEIGHT / 2)

// Angles are a 4096-step turn counter; every sum of angles is wrapped back
// into it

// Particle primitive grid, one FIELD_PARTICLE_TILE_SIZE square tile per entry,
// indexed i * FIELD_PARTICLE_GRID_COLUMNS + j
#define FIELD_PARTICLE_GRID_ROWS 14
#define FIELD_PARTICLE_GRID_COLUMNS 20
#define FIELD_PARTICLE_TILE_SIZE 16

// Bytes from the first primitive of one render context's copy of the grid to
// the first primitive of the next copy
#define FIELD_PARTICLE_POLY_COPY_SIZE (FIELD_PARTICLE_GRID_ROWS * FIELD_PARTICLE_GRID_COLUMNS * sizeof(POLY_GT4))

// How much a particle corner's fade timer drops each frame it stays inside
// g_FieldParticleFadeDistance of the screen centre
#define FIELD_PARTICLE_CORNER_FADE_STEP 6

// How much g_FieldParticleFadeDistance grows per frame of the particle-fade
// phase of the zoom fade effect
#define FIELD_PARTICLE_FADE_DISTANCE_STEP 6

// STP, the semi-transparency bit of two packed 16-bit texels
#define FIELD_TEXEL_SEMITRANS_MASK 0x80008000

// Saved copy of one 0x140 x 0x80 16-bit screen image
#define FIELD_SAVED_FRAMEBUFFER_SIZE 0x14000

// The snapshot covers the VRAM area at FIELD_SAVED_FRAMEBUFFER_VRAM_X in two
// FIELD_SAVED_FRAMEBUFFER_HEIGHT tall halves, one per saved buffer
#define FIELD_SAVED_FRAMEBUFFER_VRAM_X 0x200
#define FIELD_SAVED_FRAMEBUFFER_HEIGHT 0x80

// g_FieldStreamId value when the field is not playing a streamed sequence
#define FIELD_STREAM_ID_NONE 0xFF

// Stream frames the text segment is shown on, the frame it stops drawing text
// at, and how far one text frame advances the stream
#define FIELD_TEXT_SEGMENT_START_FRAME 0x687
#define FIELD_TEXT_SEGMENT_DRAW_END_FRAME 0x18DE
#define FIELD_TEXT_SEGMENT_END_FRAME 0x18E2
#define FIELD_STREAM_STEP_FRAMES 5

// Archive entry the field sprite sheet TIM is read from
#define FIELD_SPRITE_SHEET_ARCHIVE_INDEX 0xAA

// Archive entry holding the field's screen TIM, loaded into VRAM when the
// streamed sequence starts
#define FIELD_SCREEN_TIM_ARCHIVE_INDEX 0xA9

// Archive entry a party member's stream data sits at, above its skin id
#define FIELD_PARTY_STREAM_ARCHIVE_OFFSET 5

// Buffer StoreImage fills with the screen the streamed sequence is drawn over,
// FIELD_SCREEN_IMAGE_WIDTH x FIELD_SCREEN_IMAGE_HEIGHT 16-bit texels
#define FIELD_SCREEN_IMAGE_BUFFER_SIZE 0x18000
#define FIELD_SCREEN_IMAGE_WIDTH 0xC0
#define FIELD_SCREEN_IMAGE_HEIGHT 0x100

// Field modes the streamed sequence runs in: FIELD_MODE_PLAYBACK keeps the
// stream frames coming, FIELD_MODE_STEP is the one that is stepped by hand
#define FIELD_MODE_PLAIN 0
#define FIELD_MODE_PLAYBACK 1
#define FIELD_MODE_STEP 2

// The 24-bit to 15-bit screen conversion reads the framebuffer in
// FIELD_IMAGE_STRIP_COUNT strips of FIELD_IMAGE_STRIP_WIDTH 16-bit words each,
// into a FIELD_IMAGE_24BIT_STRIP_SIZE byte buffer, and writes each strip back as
// FIELD_IMAGE_STRIP_WORDS packed u_longs
#define FIELD_IMAGE_STRIP_COUNT 5
#define FIELD_IMAGE_STRIP_WIDTH 0x60
#define FIELD_IMAGE_24BIT_STRIP_SIZE 0xA800
#define FIELD_IMAGE_15BIT_STRIP_SIZE 0x7000
#define FIELD_IMAGE_STRIP_WORDS 0x1C00

// Palette rows the sprite prims cycle their source V through
#define FIELD_SPRITE_PALETTE_ROW_COUNT 3

//
void FieldSetStructWords14To1C(int* pData, int a, int b, int c) {
    pData[5] = a;
    pData[6] = b;
    pData[7] = c;
}

extern void* D_800AFE80;
extern void* D_800B069C;

void FieldFreeTwoHeapBuffers(void) {
    HeapFree(D_800AFE80);
    HeapFree(D_800B069C);
}

// Set PolyFT4 color for PolyFT4s of next swap chain
void FieldZoomFadeEffectSetPolygonColor(int color) {
    int i;
    POLY_FT4* pPoly;
    int nOffset;
    
    for (i = 0; i < FIELD_ZOOM_FADE_TILE_COUNT; i++) {
        nOffset = i * 2;
        (g_FieldZoomFadeEffect.polygons + nOffset + ((g_FieldCurRenderContextIndex + 1) & 1))->r0 = color;
        (g_FieldZoomFadeEffect.polygons + nOffset + ((g_FieldCurRenderContextIndex + 1) & 1))->g0 = color;
        (g_FieldZoomFadeEffect.polygons + nOffset + ((g_FieldCurRenderContextIndex + 1) & 1))->b0 = color;
    }
}

// Field Fade Effect
// ---------------------------------------------------
void FieldStartFadeFromWhite(int duration) {
    g_FieldEffects.fades[0].b0 = 0xFF00;
    g_FieldEffects.fades[0].g0 = 0xFF00;
    g_FieldEffects.fades[0].r0 = 0xFF00;
    g_FieldEffects.fades[0].duration = duration + 1;
    g_FieldEffects.fades[0].isVisible = 1;
    g_FieldEffects.fades[0].semitransparency = 1;
    g_FieldEffects.fades[0].blueDelta = -0x10000 / duration;
    g_FieldEffects.fades[0].greenDelta = -0x10000 / duration;
    g_FieldEffects.fades[0].redDelta = -0x10000 / duration;
}

void FieldStartFadeToWhite(int duration) {
    g_FieldEffects.fades[0].b0 = 0x0;
    g_FieldEffects.fades[0].g0 = 0x0;
    g_FieldEffects.fades[0].r0 = 0x0;
    g_FieldEffects.fades[0].duration = duration + 1;
    g_FieldEffects.fades[0].isVisible = 1;
    g_FieldEffects.fades[0].semitransparency = 1;
    g_FieldEffects.fades[0].blueDelta = 0x10000 / duration;
    g_FieldEffects.fades[0].greenDelta = 0x10000 / duration;
    g_FieldEffects.fades[0].redDelta = 0x10000 / duration;
}
// ---------------------------------------------------

void FieldSetVRAMTextureSemiTrans(int x, int y, int h) {
    RECT rect;
    int nSize;
    int i;
    u_long* pImageBuffer;
    u_long* pWorkBuffer;

    rect.x = x;
    rect.y = y;
    rect.w = FIELD_ZOOM_FADE_TILE_WIDTH;
    rect.h = h;
    pImageBuffer = HeapAlloc(h * FIELD_ZOOM_FADE_TILE_STRIDE, 0x1);
    StoreImage( &rect, pImageBuffer);
    DrawSync(0);
    
    pWorkBuffer = pImageBuffer;
    nSize = h * (FIELD_ZOOM_FADE_TILE_STRIDE / sizeof(u_long));
    for (i = 0; i < nSize; i += 8) {
        pWorkBuffer[0] |= FIELD_TEXEL_SEMITRANS_MASK;
        pWorkBuffer[1] |= FIELD_TEXEL_SEMITRANS_MASK;
        pWorkBuffer[2] |= FIELD_TEXEL_SEMITRANS_MASK;
        pWorkBuffer[3] |= FIELD_TEXEL_SEMITRANS_MASK;
        pWorkBuffer[4] |= FIELD_TEXEL_SEMITRANS_MASK;
        pWorkBuffer[5] |= FIELD_TEXEL_SEMITRANS_MASK;
        pWorkBuffer[6] |= FIELD_TEXEL_SEMITRANS_MASK;
        pWorkBuffer[7] |= FIELD_TEXEL_SEMITRANS_MASK; 
        pWorkBuffer += 8;
    }
    
    LoadImage(&rect, pImageBuffer);
    DrawSync(0);
    HeapFree(pImageBuffer);
}

// Zoom fade effect stuff
void FieldZoomFadeEffectLoadTextures(void) {
    int i;
    int nCurX;

    FieldZoomFadeEffectInitialize();
    for (i = 0; i < 2; i++) {
        FieldClearAndSwapOTag();
        FieldZoomFadeEffectUpdate();
        FieldDisplay();
    }

    nCurX = FIELD_SCREEN_VRAM_X;
    for (i = 0; i < FIELD_ZOOM_FADE_TILE_COUNT; i++) {
        FieldSetVRAMTextureSemiTrans(nCurX, FIELD_SCREEN_VRAM_Y, SCREEN_HEIGHT);
        nCurX += FIELD_ZOOM_FADE_TILE_WIDTH;
    }

    for (i = 0; i < 2; i++) {
        FieldClearAndSwapOTag();
        FieldZoomFadeEffectUpdate();
        FieldDisplay();
    }
}

extern s32 g_FieldScriptFadeMode;
extern s32 g_FieldScriptFadeDuration;
extern s16 g_FieldFadeIsWhite;
extern int g_FieldParticleFadeDistance;
extern void FontFree(void);
extern void FieldResetPortraitSlots(void);
extern void FieldCopyScreenToFadeTexture(void);
extern void FieldClearAndSwapOTag(void);
extern void FieldRenderSync(void);
extern void FieldFadeToBlack(int duration);
extern void FieldFadeToWhite(int duration);
extern void FieldUpdateFrame(void);
extern void func_8007554C(void);
extern void FieldTickSkipCounter(void);
extern void FieldLoadFont(void);
extern void FieldInitializeParticlePrimitives(void);
extern void FieldFreeParticlePrimitives(void);
extern void FieldStoreScreenImage(void);
extern void FieldRestoreScreenImage(void);
extern void FieldZoomFadeEffectInitialize(int nSemiTrans, int nABR);

extern void FieldAddParticlePrims(void);
extern void FieldZoomFadeEffectUpdate(void);

void FieldRunScriptFadeEffect(void) {
    int i;
    int nColor;

    if (g_FieldScriptFadeMode == 0) {
        return;
    }
    FontFree();
    FieldResetPortraitSlots();
    FieldStoreScreenImage();
    if (g_FieldScriptFadeMode == 1 || g_FieldScriptFadeMode == 4) {
        FieldCopyScreenToFadeTexture();
        DrawSync(0);
        FieldClearAndSwapOTag();
        FieldRenderSync();
    }
    FieldRenderSync();

dispatch:
    switch (g_FieldScriptFadeMode) {
    case 4:
        ((void (*)(int, int))FieldZoomFadeEffectLoadTextures)(1, 1);
        FieldInitializeParticlePrimitives();
        g_FieldFadeIsWhite = 1;
        FieldFadeToBlack(g_FieldScriptFadeDuration);
        g_FieldParticleFadeDistance = 0;
        for (i = 0; i < g_FieldScriptFadeDuration; i++) {
            FieldUpdateFrame();
            FieldAddParticlePrims();
            func_8007554C();
            FieldTickSkipCounter();
            g_FieldParticleFadeDistance += FIELD_PARTICLE_FADE_DISTANCE_STEP;
        }
        DrawSync(0);
        FieldFreeParticlePrimitives();
        goto end;
    case 1:
    case 2:
        ((void (*)(int, int))FieldZoomFadeEffectLoadTextures)(1, 1);
        g_FieldFadeIsWhite = 1;
        FieldFadeToBlack(g_FieldScriptFadeDuration);
        nColor = FIELD_FADE_COLOR_MAX;
        for (i = 0; i < g_FieldScriptFadeDuration; i++) {
            FieldUpdateFrame();
            FieldZoomFadeEffectUpdate();
            func_8007554C();
            FieldTickSkipCounter();
            FieldZoomFadeEffectSetPolygonColor(nColor >> 16);
            nColor -= FIELD_FADE_COLOR_MAX / g_FieldScriptFadeDuration;
            if (nColor < 0) {
                nColor = 0;
            }
        }
        goto end;
    case 3:
        FieldZoomFadeEffectInitialize(1, 1);
        for (i = 0, nColor = FIELD_SCREEN_VRAM_X; i < FIELD_ZOOM_FADE_TILE_COUNT; i++) {
            FieldSetVRAMTextureSemiTrans(nColor, FIELD_SCREEN_VRAM_Y, SCREEN_HEIGHT);
            nColor += FIELD_ZOOM_FADE_TILE_WIDTH;
        }
        FieldFadeToWhite(g_FieldScriptFadeDuration);
        FieldZoomFadeEffectSetPolygonColor(0);
        nColor = 0;
        for (i = 0; i < g_FieldScriptFadeDuration; i++) {
            FieldUpdateFrame();
            FieldZoomFadeEffectUpdate();
            func_8007554C();
            FieldTickSkipCounter();
            FieldZoomFadeEffectSetPolygonColor(nColor >> 16);
            nColor += FIELD_FADE_COLOR_MAX / g_FieldScriptFadeDuration;
        }
        break;
    default:
        goto end;
    }

    while (1) {
        if (g_FieldScriptFadeMode != 3) {
            break;
        }
        FieldUpdateFrame();
        FieldZoomFadeEffectUpdate();
        func_8007554C();
        FieldTickSkipCounter();
    }
    goto dispatch;

end:
    g_FieldScriptFadeMode = 0;
    FieldRestoreScreenImage();
    FieldLoadFont();
}

extern s32 g_FieldFadeMode;
extern s32 g_FieldFadeDuration;
extern s32 g_FieldActive;
extern s32 g_FieldScriptDataStreamActive;
extern int* g_FieldScriptDataStream;
extern int g_GameStagedFileSize;
extern void* g_GameStagedFileBuffer;
extern s32 g_GameWdsBankLoadState;
extern s32 g_GameRequestedWdsBankIndex;
extern int g_FieldZoomFadeScale;
extern void FieldFree(void);
extern void FieldParticlesFreeAll(void);
extern void FieldResetActorSoundSlots(void);
extern void FieldTextBoxFreeAll(void);
extern void FieldMoveStoredImageToHeap(int arg0);
extern void FieldOrVramStripPixels(void);
extern void FieldStartWdsBankLoad(int arg0, int arg1);
extern void FieldFadeUpdateAndDraw(u_long* pOt, int index);
extern void FieldDisplay(void);
extern int ArchiveDataSync(void);
extern void GamePartySyncSkinData(void);
extern void GamePartySyncStreamedData(void);
extern void FieldLoad(void);
extern void FieldStartScriptDataStream(void);
extern void FieldFreeScriptDataStream(void);

// Tears the field down, runs the exit fade the pending g_FieldFadeMode selects
// and restores the screen. FieldLoad and the stream calls reset the fade state,
// so the mode and duration are saved around them and written back afterwards.
void FieldUnloadSceneAndFade(void) {
    RECT rect;
    u_long* pStagedBuffer;
    s32 nFadeMode;
    s32 nFadeDuration;
    int i;
    int nColor;

    FontFree();
    FieldParticlesFreeAll();
    FieldResetActorSoundSlots();
    FieldTextBoxFreeAll();
    if (g_FieldFadeMode != 6) {
        FieldStoreScreenImage();
        if (g_FieldFadeMode != 4) {
            FieldCopyScreenToFadeTexture();
        }
    }
    DrawSync(0);
    FieldClearAndSwapOTag();
    FieldRenderSync();
    FieldFree();

    pStagedBuffer = HeapAlloc(g_GameStagedFileSize, 0);
    memcpy(pStagedBuffer, g_GameStagedFileBuffer, g_GameStagedFileSize);
    HeapUnpinBlock(g_GameStagedFileBuffer);
    HeapFree(g_GameStagedFileBuffer);

    if (g_FieldFadeMode != 6) {
        FieldMoveStoredImageToHeap(1);
    }

    g_GameStagedFileBuffer = HeapAlloc(g_GameStagedFileSize, 1);
    memcpy(g_GameStagedFileBuffer, pStagedBuffer, g_GameStagedFileSize);
    HeapPinBlock(g_GameStagedFileBuffer);
    HeapFree(pStagedBuffer);

    switch (g_FieldFadeMode) {
    case 6:
        FieldFadeToWhite(g_FieldFadeDuration);
        for (i = 0; i < g_FieldFadeDuration; i++) {
            FieldClearAndSwapOTag();
            FieldFadeUpdateAndDraw(g_FieldCurRenderContext->ot3, g_FieldCurRenderContextIndex);
            FieldDisplay();
        }
        FieldClearAndSwapOTag();
        FieldDisplay();
        GamePartySyncSkinData();
        GamePartySyncStreamedData();
        nFadeMode = g_FieldFadeMode;
        nFadeDuration = g_FieldFadeDuration;
        FieldLoad();
        FieldStartScriptDataStream();
        FieldFreeScriptDataStream();
        g_FieldFadeMode = nFadeMode;
        g_FieldFadeDuration = nFadeDuration;
        if (g_GameWdsBankLoadState == -1) {
            FieldStartWdsBankLoad(g_GameRequestedWdsBankIndex, 0);
        }
        FieldFadeToBlack(g_FieldFadeDuration);
        break;
    case 0:
        FieldZoomFadeEffectInitialize(0, 0);
        FieldFadeToWhite(g_FieldFadeDuration);
        for (i = 0; i < g_FieldFadeDuration; i++) {
            FieldClearAndSwapOTag();
            FieldFadeUpdateAndDraw(g_FieldCurRenderContext->ot3, g_FieldCurRenderContextIndex);
            FieldZoomFadeEffectUpdate();
            FieldDisplay();
        }
        // The same tail as case 6; cc1 cross-jumps the two into one block
        FieldClearAndSwapOTag();
        FieldDisplay();
        GamePartySyncSkinData();
        GamePartySyncStreamedData();
        nFadeMode = g_FieldFadeMode;
        nFadeDuration = g_FieldFadeDuration;
        FieldLoad();
        FieldStartScriptDataStream();
        FieldFreeScriptDataStream();
        g_FieldFadeMode = nFadeMode;
        g_FieldFadeDuration = nFadeDuration;
        if (g_GameWdsBankLoadState == -1) {
            FieldStartWdsBankLoad(g_GameRequestedWdsBankIndex, 0);
        }
        FieldFadeToBlack(g_FieldFadeDuration);
        break;
    case 1:
        FieldZoomFadeEffectInitialize(0, 0);
        FieldStartFadeToWhite(g_FieldFadeDuration);
        for (i = 0; i < g_FieldFadeDuration; i++) {
            FieldClearAndSwapOTag();
            FieldFadeUpdateAndDraw(g_FieldCurRenderContext->ot3, g_FieldCurRenderContextIndex);
            FieldZoomFadeEffectUpdate();
            FieldDisplay();
        }
        FieldRenderSync();
        GamePartySyncSkinData();
        GamePartySyncStreamedData();
        nFadeMode = g_FieldFadeMode;
        nFadeDuration = g_FieldFadeDuration;
        FieldLoad();
        FieldStartScriptDataStream();
        FieldFreeScriptDataStream();
        g_FieldFadeMode = nFadeMode;
        g_FieldFadeDuration = nFadeDuration;
        if (g_GameWdsBankLoadState == -1) {
            FieldStartWdsBankLoad(g_GameRequestedWdsBankIndex, 0);
        }
        FieldStartFadeFromWhite(g_FieldFadeDuration);
        break;
    case 2:
    case 4:
        ((void (*)(int, int))FieldZoomFadeEffectLoadTextures)(1, 1);
        GamePartySyncSkinData();
        GamePartySyncStreamedData();
        nFadeMode = g_FieldFadeMode;
        nFadeDuration = g_FieldFadeDuration;
        FieldLoad();
        FieldStartScriptDataStream();
        if (g_FieldScriptDataStreamActive == 1) {
            while (ArchiveDataSync() != 0) {
                FieldClearAndSwapOTag();
                FieldZoomFadeEffectUpdate();
                FieldDisplay();
                if (g_FieldZoomFadeScale < FIELD_ZOOM_FADE_SCALE_MAX) {
                    g_FieldZoomFadeScale += FIELD_ZOOM_FADE_SCALE_STEP;
                }
            }
            HeapFree(g_FieldScriptDataStream);
            g_FieldScriptDataStreamActive = 0;
            FieldOrVramStripPixels();
        }
        g_FieldActive = 1;
        g_FieldFadeMode = nFadeMode;
        g_FieldFadeDuration = nFadeDuration;
        if (g_GameWdsBankLoadState == -1) {
            FieldStartWdsBankLoad(g_GameRequestedWdsBankIndex, 0);
        }
        FieldFadeToBlack(g_FieldFadeDuration);
        nColor = FIELD_FADE_COLOR_MAX;
        for (i = 0; i < g_FieldFadeDuration; i++) {
            FieldUpdateFrame();
            FieldZoomFadeEffectUpdate();
            func_8007554C();
            FieldTickSkipCounter();
            FieldZoomFadeEffectSetPolygonColor(nColor >> 16);
            nColor -= FIELD_FADE_COLOR_MAX / g_FieldFadeDuration;
            if (nColor < 0) {
                nColor = 0;
            }
            if (g_FieldZoomFadeScale < FIELD_ZOOM_FADE_SCALE_MAX) {
                g_FieldZoomFadeScale += FIELD_ZOOM_FADE_SCALE_STEP;
            }
        }
        break;
    case 3:
        FieldZoomFadeEffectInitialize(0, 0);
        FieldStartScriptDataStream();
        FieldClearAndSwapOTag();
        FieldZoomFadeEffectUpdate();
        FieldDisplay();
        GamePartySyncSkinData();
        GamePartySyncStreamedData();
        nFadeMode = g_FieldFadeMode;
        nFadeDuration = g_FieldFadeDuration;
        g_FieldActive = 1;
        FieldLoad();
        FieldFreeScriptDataStream();
        g_FieldFadeMode = nFadeMode;
        g_FieldFadeDuration = nFadeDuration;
        if (g_GameWdsBankLoadState == -1) {
            FieldStartWdsBankLoad(g_GameRequestedWdsBankIndex, 0);
        }
        for (i = 0; i < 4; i++) {
            FieldUpdateFrame();
            FieldZoomFadeEffectUpdate();
            func_8007554C();
            FieldTickSkipCounter();
        }
        break;
    case 5:
        FieldZoomFadeEffectInitialize(0, 0);
        FieldStartScriptDataStream();
        FieldClearAndSwapOTag();
        FieldZoomFadeEffectUpdate();
        FieldDisplay();
        GamePartySyncSkinData();
        GamePartySyncStreamedData();
        nFadeMode = g_FieldFadeMode;
        nFadeDuration = g_FieldFadeDuration;
        g_FieldActive = 1;
        FieldLoad();
        FieldFreeScriptDataStream();
        rect.x = FIELD_SCREEN_VRAM_X;
        rect.y = FIELD_SCREEN_VRAM_Y;
        rect.w = 0x140;
        rect.h = 0xFF;
        g_FieldFadeMode = nFadeMode;
        g_FieldFadeDuration = nFadeDuration;
        MoveImage(&rect, 0x140, 0xFF);
        if (g_GameWdsBankLoadState == -1) {
            FieldStartWdsBankLoad(g_GameRequestedWdsBankIndex, 0);
        }
        for (i = 0; i < 4; i++) {
            FieldUpdateFrame();
            FieldZoomFadeEffectUpdate();
            func_8007554C();
            FieldTickSkipCounter();
        }
        break;
    default:
        break;
    }

    if (g_FieldFadeMode != 6) {
        FieldRestoreScreenImage();
    }
    g_FieldFadeMode = 2;
    g_FieldFadeDuration = FIELD_FADE_DURATION_DEFAULT;
    g_FieldActive = 0;
    FieldLoadFont();
    HeapConsolidate();
}

extern SVECTOR g_FieldZoomFadeRotation;
extern u_short D_800B00BA;
extern u_short D_800B00BC;
extern int g_FieldZoomFadeScale;

void FieldZoomFadeEffectUpdate(void) {
    MATRIX matrix;
    VECTOR scale;
    long proj;
    long flag;
    int i;
    int nOffset;

    RotMatrix(&g_FieldZoomFadeRotation, &matrix);
    matrix.t[2] = 0;
    matrix.t[1] = 0;
    matrix.t[0] = 0;
    scale.vx = g_FieldZoomFadeScale;
    scale.vy = g_FieldZoomFadeScale;
    scale.vz = g_FieldZoomFadeScale;
    ScaleMatrix(&matrix, &scale);
    SetRotMatrix(&matrix);
    SetTransMatrix(&matrix);

    for (i = 0; i < FIELD_ZOOM_FADE_TILE_COUNT; i++) {
        nOffset = i * 2;
        if (g_FieldZoomFadeScale != FIELD_ZOOM_FADE_SCALE_UNITY) {
            RotAverage4(&g_FieldZoomFadeEffect.vectors[i * 4], &g_FieldZoomFadeEffect.vectors[i * 4 + 1],
                &g_FieldZoomFadeEffect.vectors[i * 4 + 2], &g_FieldZoomFadeEffect.vectors[i * 4 + 3],
                (long*)(g_FieldZoomFadeEffect.polygons + nOffset + g_FieldCurRenderContextIndex) + 2,
                (long*)(g_FieldZoomFadeEffect.polygons + nOffset + g_FieldCurRenderContextIndex) + 4,
                (long*)(g_FieldZoomFadeEffect.polygons + nOffset + g_FieldCurRenderContextIndex) + 6,
                (long*)(g_FieldZoomFadeEffect.polygons + nOffset + g_FieldCurRenderContextIndex) + 8,
                &proj, &flag);
        }
        addPrim(&g_FieldCurRenderContext->ot3[0],
            g_FieldZoomFadeEffect.polygons + nOffset + g_FieldCurRenderContextIndex);
        addPrim(&g_FieldCurRenderContext->ot3[0],
            g_FieldZoomFadeEffect.drawModes + nOffset + g_FieldCurRenderContextIndex);
    }
}

void FieldZoomFadeEffectInitialize(int nSemiTrans, int nABR) {
    POLY_FT4* pPoly;
    POLY_FT4* pPolyNext;
    SVECTOR* pVector;
    int i;

    g_FieldZoomFadeScale = FIELD_ZOOM_FADE_SCALE_UNITY;
    g_FieldZoomFadeRotation.vx = 0;
    D_800B00BA = 0;
    D_800B00BC = 0;

    for (i = 0; i < FIELD_ZOOM_FADE_TILE_COUNT; i++) {
        pPoly = &g_FieldZoomFadeEffect.polygons[i * 2];
        pPolyNext = &g_FieldZoomFadeEffect.polygons[i * 2 + 1];
        pVector = &g_FieldZoomFadeEffect.vectors[i * 4];
        SetPolyFT4(pPoly);

        pVector[0].vx = -0x50 + i * 0x20;
        pVector[0].vy = -0x38;
        pVector[0].vz = 0;
        pVector[1].vx = -0x30 + i * 0x20;
        pVector[1].vy = -0x38;
        pVector[1].vz = 0;
        pVector[2].vx = -0x50 + i * 0x20;
        pVector[2].vy = 0x38;
        pVector[2].vz = 0;
        pVector[3].vx = -0x30 + i * 0x20;
        pVector[3].vy = 0x38;
        pVector[3].vz = 0;

        pPoly->x0 = i * FIELD_ZOOM_FADE_TILE_WIDTH;
        pPoly->y0 = 0;
        pPoly->x1 = FIELD_ZOOM_FADE_TILE_WIDTH + i * FIELD_ZOOM_FADE_TILE_WIDTH;
        pPoly->y1 = 0;
        pPoly->x2 = i * FIELD_ZOOM_FADE_TILE_WIDTH;
        pPoly->y2 = SCREEN_HEIGHT - 1;
        pPoly->x3 = FIELD_ZOOM_FADE_TILE_WIDTH + i * FIELD_ZOOM_FADE_TILE_WIDTH;
        pPoly->y3 = SCREEN_HEIGHT - 1;

        setRECT(&g_FieldZoomFadeEffect.rects[i * 2], 0, 0, 0xFF, 0xFF);
        setRECT(&g_FieldZoomFadeEffect.rects[i * 2 + 1], 0, 0, 0xFF, 0xFF);

        SetDrawMode(&g_FieldZoomFadeEffect.drawModes[i * 2], 0, 0,
            GetTPage(0x2, nABR, FIELD_SCREEN_VRAM_X + i * FIELD_ZOOM_FADE_TILE_WIDTH, FIELD_SCREEN_VRAM_Y), &g_FieldZoomFadeEffect.rects[i * 2]);
        SetDrawMode(&g_FieldZoomFadeEffect.drawModes[i * 2 + 1], 0, 0,
            GetTPage(0x2, nABR, FIELD_SCREEN_VRAM_X + i * FIELD_ZOOM_FADE_TILE_WIDTH, FIELD_SCREEN_VRAM_Y), &g_FieldZoomFadeEffect.rects[i * 2 + 1]);

        pPoly->r0 = 0x80;
        pPoly->g0 = 0x80;
        pPoly->b0 = 0x80;
        SetSemiTrans(pPoly, nSemiTrans);

        pPoly->u0 = 0;
        pPoly->v0 = 0;
        pPoly->u1 = FIELD_ZOOM_FADE_TILE_WIDTH;
        pPoly->v1 = 0;
        pPoly->u2 = 0;
        pPoly->v2 = SCREEN_HEIGHT - 1;
        pPoly->u3 = FIELD_ZOOM_FADE_TILE_WIDTH;
        pPoly->v3 = SCREEN_HEIGHT - 1;
        pPoly->tpage = GetTPage(0x2, nABR, FIELD_SCREEN_VRAM_X + i * FIELD_ZOOM_FADE_TILE_WIDTH, FIELD_SCREEN_VRAM_Y);
        *pPolyNext = *pPoly;
    }
}


void FieldDisplay(void) {
    DrawSync(0);
    Vsync(2);
    ClearImage(&g_FieldCurRenderContext->drawEnvs[0].clip, 0x0, 0x0, 0x0);
    PutDrawEnv(&g_FieldCurRenderContext->drawEnvs[0]);
    PutDispEnv(&g_FieldCurRenderContext->dispEnv);
    DrawOTag(g_FieldCurRenderContext->ot3 + 7);
}

// Fades out the vertex colors of one corner of a particle primitive while the
// corner's projected position stays near the screen centre.
void FieldFadeParticleCornerColor(POLY_GT4* pPoly, int nCorner, int nDistance, u_short* pTimer) {
    VECTOR vecA;
    VECTOR vecB;
    int nCenterX;
    int nCenterY;

    nCenterX = FIELD_SCREEN_CENTER_X;
    nCenterY = FIELD_SCREEN_CENTER_Y;
    vecA.vz = 0;

    switch (nCorner) {
    case 0:
        vecA.vx = nCenterX - pPoly->x0;
        vecA.vy = nCenterY - pPoly->y0;
        Square0(&vecA, &vecB);
        if ((SquareRoot0(vecB.vx + vecB.vy) >> 1) < nDistance) {
            *pTimer -= FIELD_PARTICLE_CORNER_FADE_STEP;
            if ((s_short)*pTimer < 0) {
                *pTimer = 0;
            }
            pPoly->r0 = *pTimer;
            pPoly->g0 = *pTimer;
            pPoly->b0 = *pTimer;
        }
        break;
    case 1:
        vecA.vx = nCenterX - pPoly->x1;
        vecA.vy = nCenterY - pPoly->y1;
        Square0(&vecA, &vecB);
        if ((SquareRoot0(vecB.vx + vecB.vy) >> 1) < nDistance) {
            *pTimer -= FIELD_PARTICLE_CORNER_FADE_STEP;
            if ((s_short)*pTimer < 0) {
                *pTimer = 0;
            }
            pPoly->r1 = *pTimer;
            pPoly->g1 = *pTimer;
            pPoly->b1 = *pTimer;
        }
        break;
    case 2:
        vecA.vx = nCenterX - pPoly->x2;
        vecA.vy = nCenterY - pPoly->y2;
        Square0(&vecA, &vecB);
        if ((SquareRoot0(vecB.vx + vecB.vy) >> 1) < nDistance) {
            *pTimer -= FIELD_PARTICLE_CORNER_FADE_STEP;
            if ((s_short)*pTimer < 0) {
                *pTimer = 0;
            }
            pPoly->r2 = *pTimer;
            pPoly->g2 = *pTimer;
            pPoly->b2 = *pTimer;
        }
        break;
    case 3:
        vecA.vx = nCenterX - pPoly->x3;
        vecA.vy = nCenterY - pPoly->y3;
        Square0(&vecA, &vecB);
        if ((SquareRoot0(vecB.vx + vecB.vy) >> 1) < nDistance) {
            *pTimer -= FIELD_PARTICLE_CORNER_FADE_STEP;
            if ((s_short)*pTimer < 0) {
                *pTimer = 0;
            }
            pPoly->r3 = *pTimer;
            pPoly->g3 = *pTimer;
            pPoly->b3 = *pTimer;
        }
        break;
    }
}

extern void* g_FieldParticlePrimitives;

// 280 particle primitives in two copies (current/next) plus four u_short
// attribute arrays indexed in parallel.
typedef struct {
    /* 0x0000 */ POLY_GT4 polygons[560];
    /* 0x71C0 */ u_short cornerColor0[280];
    /* 0x73F0 */ u_short cornerColor1[280];
    /* 0x7620 */ u_short cornerColor2[280];
    /* 0x7850 */ u_short cornerColor3[280];
} FieldParticlePrimitiveSet; // Size: 0x7A80

extern u_char D_800B1E24[];

void FieldAddParticlePrims(void) {
    POLY_GT4* pPoly;
    int i;
    int j;

    for (i = 0; i < FIELD_PARTICLE_GRID_ROWS; i++) {
        for (j = 0; j < FIELD_PARTICLE_GRID_COLUMNS; j++) {
            pPoly = (POLY_GT4*)((u_char*)g_FieldParticlePrimitives + g_FieldCurRenderContextIndex * FIELD_PARTICLE_POLY_COPY_SIZE) + (i * FIELD_PARTICLE_GRID_COLUMNS + j);
            FieldFadeParticleCornerColor(pPoly, 0, g_FieldParticleFadeDistance, ((FieldParticlePrimitiveSet*)g_FieldParticlePrimitives)->cornerColor0 + (i * FIELD_PARTICLE_GRID_COLUMNS + j));
            FieldFadeParticleCornerColor(pPoly, 1, g_FieldParticleFadeDistance, ((FieldParticlePrimitiveSet*)g_FieldParticlePrimitives)->cornerColor1 + (i * FIELD_PARTICLE_GRID_COLUMNS + j));
            FieldFadeParticleCornerColor(pPoly, 2, g_FieldParticleFadeDistance, ((FieldParticlePrimitiveSet*)g_FieldParticlePrimitives)->cornerColor2 + (i * FIELD_PARTICLE_GRID_COLUMNS + j));
            FieldFadeParticleCornerColor(pPoly, 3, g_FieldParticleFadeDistance, ((FieldParticlePrimitiveSet*)g_FieldParticlePrimitives)->cornerColor3 + (i * FIELD_PARTICLE_GRID_COLUMNS + j));
            addPrim(&g_FieldCurRenderContext->ot3[0],
                (POLY_GT4*)((u_char*)g_FieldParticlePrimitives + g_FieldCurRenderContextIndex * FIELD_PARTICLE_POLY_COPY_SIZE) + (i * FIELD_PARTICLE_GRID_COLUMNS + j));
        }
    }
    addPrim(&g_FieldCurRenderContext->ot3[0],
        &D_800B1E24[g_FieldCurRenderContextIndex * 0xC0]);
}


// Fills the 14 x 20 particle grid with 16x16 POLY_GT4 tiles in two copies (the
// second at +0x38E0, the next frame's) and sets the four u_short attribute arrays.
// The tpage store below has to go through nU1: that gives the u coordinate and the
// tpage result one pseudo, which leaves the loop's block for global-alloc, so the
// block-local pass keeps the u mask in $v0 as retail has it (stored straight into
// pPoly both are block-local qties and mirror, 99.56%).
void FieldInitializeParticlePrimitives(void) {
    FieldParticlePrimitiveSet* pPrims;
    POLY_GT4* pPoly;
    POLY_GT4* pPolyNext;
    int i;
    int j;
    int nIndex;
    int nU;
    int nU1;
    int nX;

    g_FieldParticlePrimitives = HeapAlloc(sizeof(FieldParticlePrimitiveSet), 0x1);
    for (i = 0; i < FIELD_PARTICLE_GRID_ROWS; i++) {
        for (j = 0; j < FIELD_PARTICLE_GRID_COLUMNS; j++) {
            pPrims = g_FieldParticlePrimitives;
            nIndex = i * FIELD_PARTICLE_GRID_COLUMNS + j;
            pPoly = pPrims->polygons + nIndex;
            pPolyNext = pPrims->polygons + FIELD_PARTICLE_GRID_ROWS * FIELD_PARTICLE_GRID_COLUMNS + nIndex;
            pPrims->cornerColor0[nIndex] = 0x80;
            pPrims->cornerColor1[nIndex] = 0x80;
            pPrims->cornerColor2[nIndex] = 0x80;
            pPrims->cornerColor3[nIndex] = 0x80;
            SetPolyGT4(pPoly);

            nX = j * FIELD_PARTICLE_TILE_SIZE;
            pPoly->x0 = nX;
            pPoly->x2 = nX;
            nU = nX & 0x3F;
            nU1 = nU + FIELD_PARTICLE_TILE_SIZE;
            pPoly->r0 = 0x80;
            pPoly->g0 = 0x80;
            pPoly->b0 = 0x80;
            pPoly->r1 = 0x80;
            pPoly->g1 = 0x80;
            pPoly->b1 = 0x80;
            pPoly->r2 = 0x80;
            pPoly->g2 = 0x80;
            pPoly->b2 = 0x80;
            pPoly->r3 = 0x80;
            pPoly->g3 = 0x80;
            pPoly->b3 = 0x80;
            pPoly->y0 = i * FIELD_PARTICLE_TILE_SIZE;
            pPoly->x1 = nX + FIELD_PARTICLE_TILE_SIZE;
            pPoly->y1 = i * FIELD_PARTICLE_TILE_SIZE;
            pPoly->y2 = i * FIELD_PARTICLE_TILE_SIZE + FIELD_PARTICLE_TILE_SIZE;
            pPoly->x3 = nX + FIELD_PARTICLE_TILE_SIZE;
            pPoly->y3 = i * FIELD_PARTICLE_TILE_SIZE + FIELD_PARTICLE_TILE_SIZE;
            pPoly->u0 = nU;
            pPoly->v0 = i * FIELD_PARTICLE_TILE_SIZE;
            pPoly->u1 = nU1;
            pPoly->v1 = i * FIELD_PARTICLE_TILE_SIZE;
            pPoly->u2 = nU;
            pPoly->v2 = i * FIELD_PARTICLE_TILE_SIZE + FIELD_PARTICLE_TILE_SIZE;
            pPoly->u3 = nU1;
            pPoly->v3 = i * FIELD_PARTICLE_TILE_SIZE + FIELD_PARTICLE_TILE_SIZE;
            nU1 = GetTPage(0x2, 0x1, j / 4 * 0x40 + 0x2C0, 0x100);
            pPoly->tpage = nU1;
            SetSemiTrans(pPoly, 0x1);
            *pPolyNext = *pPoly;
        }
    }
}




void FieldFreeParticlePrimitives(void) {
    HeapFree(g_FieldParticlePrimitives);
}

extern int g_FieldStreamPlayerInitialized;
extern int g_FieldMode;
extern u_short g_FieldStreamRgb24;
extern int D_801D68B4;
extern void func_801D3538(int, int, int, int, int, int, int);

void FieldInitializeStreamPlayer(void) {
    HeapChangeCurrentUser(HEAP_USER_MASA, NULL);
    if (g_FieldMode == FIELD_MODE_STEP) {
        D_801D68B4 = 1;
    } else {
        D_801D68B4 = 0;
    }
    func_801D3538(SCREEN_WIDTH, SCREEN_HEIGHT, 0x80, 0x10, 0x20, 0x800, g_FieldStreamRgb24);
    g_FieldStreamPlayerInitialized = 0;
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
}

extern s32 g_FieldFrameBufferIndex;
extern s32 g_FieldStreamTextSegmentActive;
extern s32 g_FieldStreamFramePending;
extern s32 g_FieldStreamFramePosition;

typedef void (*FieldRenderContextCallback)(u_short, int, u_short);

void FieldSelectStreamRenderContext(u_short arg0, int arg1, u_short arg2) {
    g_FieldStreamFramePosition = arg0;
    g_FieldStreamFramePending = 0;
    if (arg2 == 0) {
        g_FieldFrameBufferIndex = 1;
    } else {
        g_FieldFrameBufferIndex = 0;
    }

    if (g_FieldMode == FIELD_MODE_PLAIN && g_FieldStreamTextSegmentActive == 0) {
        DrawSync(0);
        g_FieldCurRenderContext = &g_FieldRenderContexts[g_FieldFrameBufferIndex];
        // Read as signed here, unsigned in FieldInitializeStreamPlayer, matching the original loads
        if (*(s16*)&g_FieldStreamRgb24 == 1) {
            g_FieldRenderContexts[g_FieldFrameBufferIndex & 1].dispEnv.isrgb24 = 1;
        }
    }
}

extern s32 g_FieldStreamFlags;
extern s16 g_FieldStreamFileIndex;
extern u16 g_FieldStreamImageX1;
extern u16 g_FieldStreamImageY1;
extern u16 g_FieldStreamImageX2;
extern u16 g_FieldStreamImageY2;
extern u16 D_800C3A2A;
extern u16 g_FieldStreamFrameBase;
extern u16 g_FieldStreamTotalFrames;
extern u16 g_FieldStreamLoopPlayback;
extern s16 g_FieldStreamId;
extern void func_801D37CC(int, int, int, int, int, int, int, int, int, int, int, int, FieldRenderContextCallback);

void FieldPlayStreamedSequence(void) {
    int nMode;

    g_FieldStreamFramePosition = 0;
    HeapChangeCurrentUser(HEAP_USER_MASA, NULL);
    if (g_FieldStreamPlayerInitialized == 0) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 1);
        nMode = 1;
        if (g_FieldStreamId != FIELD_STREAM_ID_NONE || (g_FieldStreamFlags & 0x40)) {
            nMode = 3;
        }
        func_801D37CC(g_FieldStreamFileIndex + 2, D_800C3A2A, g_FieldStreamFrameBase, g_FieldStreamTotalFrames, 1, nMode,
            g_FieldStreamLoopPlayback, g_FieldStreamImageX1, g_FieldStreamImageY1, g_FieldStreamImageX2, g_FieldStreamImageY2, SCREEN_HEIGHT, FieldSelectStreamRenderContext);
        ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    }
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
}

extern int g_FieldStreamPlayerInitialized;
extern void func_801D3F7C(void);
extern void FieldAdvanceSedsSequence(void);

void FieldStepStreamPlayback(int nFrames) {
    int i;

    GameCheckAndHandleSoftReset();
    if (g_FieldStreamPlayerInitialized == 0) {
        for (i = 0; i < nFrames; i++) {
            func_801D3F7C();
            FieldAdvanceSedsSequence();
        }
    }
}

extern void FieldUpdateFrame(void);
extern void func_8007554C(void);
extern int ArchiveDataSync(void);

void FieldWaitForArchiveAndFrameSync(void) {
    do {
        FieldUpdateFrame();
        func_8007554C();
    } while (ArchiveDataSync() != 0 || g_FieldCurRenderContextIndex != 0);
    CdDataSync(0);
}

extern void* g_FieldSavedFramebuffers[];
extern void* g_FieldSavedFramebuffer1;

void FieldRestoreFramebuffers(void) {
    RECT rect;

    if (g_FieldMode == FIELD_MODE_STEP) {
        HeapUnpinBlock(g_FieldSavedFramebuffers[0]);
        HeapUnpinBlock(g_FieldSavedFramebuffer1);
        HeapFree(g_FieldSavedFramebuffers[0]);
        HeapFree(g_FieldSavedFramebuffer1);
    } else {
        rect.x = FIELD_SAVED_FRAMEBUFFER_VRAM_X;
        rect.y = 0;
        rect.w = SCREEN_WIDTH;
        rect.h = FIELD_SAVED_FRAMEBUFFER_HEIGHT;
        LoadImage(&rect, g_FieldSavedFramebuffers[0]);
        DrawSync(0);
        rect.x = FIELD_SAVED_FRAMEBUFFER_VRAM_X;
        rect.y = FIELD_SAVED_FRAMEBUFFER_HEIGHT;
        rect.w = SCREEN_WIDTH;
        rect.h = FIELD_SAVED_FRAMEBUFFER_HEIGHT;
        LoadImage(&rect, g_FieldSavedFramebuffer1);
        DrawSync(0);
        HeapUnpinBlock(g_FieldSavedFramebuffers[0]);
        HeapUnpinBlock(g_FieldSavedFramebuffer1);
        HeapFree(g_FieldSavedFramebuffers[0]);
        HeapFree(g_FieldSavedFramebuffer1);
    }
}

extern void* g_FieldCompressedPartyStreamData[];
extern int g_GamePartyMemberSkins[3];
extern void* g_PartyStreamDataPointers[];
extern int ArchiveDecodeAlignedSize(int entryIndex);
extern void ArchiveCdDataSync(int mode);
extern void LZSSDecompress(void*, void*);
extern void ArchiveStartStreamQueue(StreamDataQueueEntry*, int, int);

void FieldSaveFramebuffers(void) {
    int i;
    int entryIndex;
    RECT rect;
    StreamDataQueueEntry queue[MAX_PARTY_MEMBERS + 1];
    void* pBuffer;

    if (g_FieldMode == FIELD_MODE_STEP) {
        g_FieldSavedFramebuffers[0] = HeapAlloc(FIELD_SAVED_FRAMEBUFFER_SIZE, 0);
        g_FieldSavedFramebuffer1 = HeapAlloc(FIELD_SAVED_FRAMEBUFFER_SIZE, 0);
        HeapPinBlock(g_FieldSavedFramebuffers[0]);
        HeapPinBlock(g_FieldSavedFramebuffer1);
        ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);

        entryIndex = 0;
        for (i = 1; i < MAX_PARTY_MEMBERS; i++) {
            if (g_GamePartyMemberSkins[i] == CHARACTER_ID_NONE) {
                continue;
            }
            queue[entryIndex].archiveIndex = g_GamePartyMemberSkins[i] + FIELD_PARTY_STREAM_ARCHIVE_OFFSET;
            pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_GamePartyMemberSkins[i] + FIELD_PARTY_STREAM_ARCHIVE_OFFSET), 1);
            g_PartyStreamDataPointers[i] = pBuffer;
            queue[entryIndex].pData = pBuffer;
            entryIndex++;
        }

        queue[entryIndex].pData = 0;
        queue[entryIndex].archiveIndex = 0;
        ArchiveStartStreamQueue(queue, 0, 0);
        ArchiveCdDataSync(0);

        for (i = 1; i < MAX_PARTY_MEMBERS; i++) {
            if (g_GamePartyMembers[i] != CHARACTER_ID_NONE) {
                LZSSDecompress(g_FieldCompressedPartyStreamData[i - 1], g_FieldSavedFramebuffers[i - 1]);
                HeapFree(g_FieldCompressedPartyStreamData[i - 1]);
            }
        }
    } else {
        g_FieldSavedFramebuffers[0] = HeapAlloc(FIELD_SAVED_FRAMEBUFFER_SIZE, 0);
        g_FieldSavedFramebuffer1 = HeapAlloc(FIELD_SAVED_FRAMEBUFFER_SIZE, 0);
        HeapPinBlock(g_FieldSavedFramebuffers[0]);
        HeapPinBlock(g_FieldSavedFramebuffer1);

        rect.x = FIELD_SAVED_FRAMEBUFFER_VRAM_X;
        rect.y = 0;
        rect.w = SCREEN_WIDTH;
        rect.h = FIELD_SAVED_FRAMEBUFFER_HEIGHT;
        StoreImage(&rect, g_FieldSavedFramebuffers[0]);
        DrawSync(0);

        rect.x = FIELD_SAVED_FRAMEBUFFER_VRAM_X;
        rect.y = FIELD_SAVED_FRAMEBUFFER_HEIGHT;
        rect.w = SCREEN_WIDTH;
        rect.h = FIELD_SAVED_FRAMEBUFFER_HEIGHT;
        StoreImage(&rect, g_FieldSavedFramebuffer1);
        DrawSync(0);
    }
}

extern int g_FieldPixelIndex;
extern u_long g_FieldCurPixel;
extern u_long* g_Field24BitImageData;
extern u_long* g_Field15BitImageData;

u_int FieldImageConvert24BitColorTo15Bit(void) {
    u_long nPixel;
    u_int nLSB;

    // Are we done reading RGB channels?
    if (!(g_FieldPixelIndex & 3)) {
        nPixel = *g_Field24BitImageData;
        g_Field24BitImageData += 1;
        g_FieldCurPixel = nPixel;
    }
    
    g_FieldPixelIndex++;
    
    nLSB = g_FieldCurPixel & 0xFF;
    g_FieldCurPixel >>= 8;
    
    if (nLSB) {
        nLSB = nLSB >> 3;
        if (nLSB == 0)
            nLSB = 1;
    }
    
    return nLSB;
}

// nIndex is passed by every caller and ignored by the body, in the original too
void FieldImageConvert24BitTo15Bit(int nIndex) {
    RECT rect;
    int i;
    int j;
    u_long* pImage24Bit;
    u_long* pImage15Bit;
    u_long n15BitPixels;

    pImage24Bit = HeapAlloc(FIELD_IMAGE_24BIT_STRIP_SIZE, 0x0);
    pImage15Bit = HeapAlloc(FIELD_IMAGE_15BIT_STRIP_SIZE, 0x0);
    
    for (i = 0; i < FIELD_IMAGE_STRIP_COUNT; i++) {
        rect.x = i * FIELD_IMAGE_STRIP_WIDTH;
        rect.y = 0;
        rect.w = FIELD_IMAGE_STRIP_WIDTH;
        rect.h = SCREEN_HEIGHT;
        StoreImage(&rect, pImage24Bit);
        DrawSync(0);
        g_Field24BitImageData = pImage24Bit;
        g_Field15BitImageData = pImage15Bit;
        g_FieldPixelIndex = 0;
        
        for (j = 0; j < FIELD_IMAGE_STRIP_WORDS; j++) {
            // 15 Bit: RGBRGB
            n15BitPixels = FieldImageConvert24BitColorTo15Bit();
            n15BitPixels |= FieldImageConvert24BitColorTo15Bit() << 0x5;
            n15BitPixels |= FieldImageConvert24BitColorTo15Bit() << 0xA;
            n15BitPixels |= FieldImageConvert24BitColorTo15Bit() << 0x10;
            n15BitPixels |= FieldImageConvert24BitColorTo15Bit() << 0x15;
            n15BitPixels |= FieldImageConvert24BitColorTo15Bit() << 0x1A;
            *g_Field15BitImageData = n15BitPixels;
            g_Field15BitImageData += 1;
        }
        
        rect.x = i << 6;
        rect.y = 0x100;
        rect.w = 0x40;
        rect.h = SCREEN_HEIGHT;
        LoadImage(&rect, pImage15Bit);
        DrawSync(0);
    }
    HeapFree(pImage24Bit);
    HeapFree(pImage15Bit);
}

extern s32 g_FieldTextRenderEnabled;
extern s32 D_801E89E0;
extern void GameCheckAndHandleSoftReset(void);
extern void FieldClearAndSwapOTagInternal(void);
extern void func_800AC99C(void);
extern void FieldLoadFontTIMAndClearRect(void);
extern void FieldFreeTextRender(void);
extern void FieldUpdateTextRender(void);

s32 func_800A7948(void) {
    RECT rect;

    if (!g_FieldTextRenderEnabled) {
        return;
    }
    if (g_FieldStreamFramePosition < FIELD_TEXT_SEGMENT_START_FRAME) {
        return;
    }
    if (g_FieldStreamFramePosition >= FIELD_TEXT_SEGMENT_END_FRAME) {
        return;
    }

    g_FieldStreamTextSegmentActive = 1;
    D_801E89E0 = 0;
    rect.x = 0;
    rect.y = 0;
    rect.w = 0x500;
    rect.h = 0x200;
    ClearImage(&rect, 0, 0, 0);
    DrawSync(0);
    Vsync(0);
    SetDefDrawEnv(&g_FieldRenderContexts[0].drawEnvs[0], 0, 0, 0x280, SCREEN_HEIGHT);
    SetDefDrawEnv(&g_FieldRenderContexts[1].drawEnvs[0], 0, 0x100, 0x280, SCREEN_HEIGHT);
    SetDefDispEnv(&g_FieldRenderContexts[0].dispEnv, 0, 0x100, 0x280, SCREEN_HEIGHT);
    SetDefDispEnv(&g_FieldRenderContexts[1].dispEnv, 0, 0, 0x280, SCREEN_HEIGHT);
    g_FieldRenderContexts[1].dispEnv.isrgb24 = 0;
    g_FieldRenderContexts[0].dispEnv.isrgb24 = 0;
    PutDispEnv(&g_FieldCurRenderContext->dispEnv);
    PutDrawEnv(&g_FieldCurRenderContext->drawEnvs[0]);
    rect.x = 0x300;
    rect.y = 0;
    rect.w = 0x200;
    rect.h = 0x100;
    ClearImage(&rect, 0, 0, 0);
    FieldLoadFontTIMAndClearRect();
    Vsync(0);
    DrawSync(0);

    while (g_FieldStreamFramePosition < FIELD_TEXT_SEGMENT_END_FRAME) {
        GameCheckAndHandleSoftReset();
        FieldClearAndSwapOTagInternal();
        if (g_FieldStreamFramePosition < FIELD_TEXT_SEGMENT_DRAW_END_FRAME) {
            func_800AC99C();
        }
        DrawSync(0);
        Vsync(2);
        ClearImage(&g_FieldCurRenderContext->drawEnvs[0].clip, 0, 0, 0);
        PutDispEnv(&g_FieldCurRenderContext->dispEnv);
        PutDrawEnv(&g_FieldCurRenderContext->drawEnvs[0]);
        DrawOTag(g_FieldCurRenderContext->ot3 + 7);
        FieldUpdateTextRender();
        FieldStepStreamPlayback(FIELD_STREAM_STEP_FRAMES);
    }

    g_FieldStreamTextSegmentActive = 0;
    D_801E89E0 = 1;
    DrawSync(0);
    Vsync(0);
    SetDefDrawEnv(&g_FieldRenderContexts[0].drawEnvs[0], 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    SetDefDrawEnv(&g_FieldRenderContexts[1].drawEnvs[0], 0, 0x100, SCREEN_WIDTH, SCREEN_HEIGHT);
    SetDefDispEnv(&g_FieldRenderContexts[0].dispEnv, 0, 0x100, SCREEN_WIDTH, SCREEN_HEIGHT);
    SetDefDispEnv(&g_FieldRenderContexts[1].dispEnv, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    g_FieldRenderContexts[1].dispEnv.isrgb24 = 1;
    g_FieldRenderContexts[0].dispEnv.isrgb24 = 1;
    g_FieldRenderContexts[1].dispEnv.isinter = 0;
    g_FieldRenderContexts[0].dispEnv.isinter = 0;
    FieldFreeTextRender();
}

extern int ArchiveDecodeAlignedSize(int entryIndex);
extern void ArchiveCdDataSync(int mode);
extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);
extern void ArchiveCdSeekOrPause(s32 sector);
extern void FieldLoadTIMWithClut(u_long* pTimData, short x, short y, short clutX, short clutY, short clutWidth, short clutHeight);

extern s32 g_FieldScriptCounter;
extern s32 g_FieldStreamReadyFlag;
extern s32 g_FieldSuppressStateChange;
extern s32 g_FieldScreenEffectSuppressed;
extern s32 g_FieldScriptFadeDuration;
extern s32 g_FieldScriptFadeMode;
extern s32 g_FieldActorModelSlotCount;
extern u_short g_FieldButtonsPressedOnce;
extern void* g_FieldArchiveQueueBuffer;
extern s32 g_FieldStreamDataSize;
extern s32 g_FieldScriptDataStreamActive;
extern s32 g_FieldScriptSuppressScreenEffect;
extern void LibGearShutdown(void);
extern void FieldRenderSyncAndFlush(void);
extern void FieldParticlesFreeAll(void);
extern void FieldInitTextRender(void);
extern void FieldRenderFrame(void);
extern void FieldPollControllers(void);
extern void FieldStartScriptDataStream(void);
extern void FieldFreeScriptDataStream(void);
extern void FieldStopSedsPlayback(void);
extern void SoundSetCdVolumeWithFade(s32 targetVolume, s32 fadeFrames);
extern void func_801D43B0(void);
extern void func_80077AB4(void);
extern void func_80077884(void);
extern void FieldLoadStreamSeds(void);

void FieldRunStreamedSequence(void) {
    RECT rect;
    RenderContext* pRenderContext;
    void* pImage;
    void* pStreamData;
    s16* pStreamInfo;
    s32 nSize;
    s32 nStreamSize;
    s32 nSuppressStateChange;
    int i;

    g_FieldScriptCounter = 0;
    g_FieldStreamFramePending = 0;
    g_FieldFrameBufferIndex = 0;
    pImage = HeapAlloc(ArchiveDecodeAlignedSize(FIELD_SCREEN_TIM_ARCHIVE_INDEX), 0);
    ArchiveReadFileToBuffer(FIELD_SCREEN_TIM_ARCHIVE_INDEX, pImage, 0, 0x80);
    g_FieldStreamFramePosition = 0;
    g_FieldStreamTextSegmentActive = 0;
    FieldWaitForArchiveAndFrameSync();
    ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 0);
    ArchiveCdSeekOrPause(g_FieldStreamFileIndex);
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    FieldWaitForArchiveAndFrameSync();

    if (g_FieldActorModelSlotCount != 0) {
        LibGearShutdown();
        FieldRenderSyncAndFlush();
        FieldRenderSync();
        HeapFree(g_FieldArchiveQueueBuffer);
    }
    FieldParticlesFreeAll();

    if (g_FieldMode != FIELD_MODE_STEP) {
        rect.x = SCREEN_WIDTH;
        rect.y = 0;
        rect.w = FIELD_SCREEN_IMAGE_WIDTH;
        rect.h = FIELD_SCREEN_IMAGE_HEIGHT;
        LoadImage(&rect, pImage);
        DrawSync(0);
        HeapFree(pImage);
        pImage = HeapAlloc(FIELD_SCREEN_IMAGE_BUFFER_SIZE, 0);
        StoreImage(&rect, pImage);
    }

    nSuppressStateChange = g_FieldSuppressStateChange;
    nStreamSize = g_FieldStreamDataSize;
    if (nSuppressStateChange == 0) {
        nSize = (nStreamSize & 0xFFFFFF) + 0xFFE2CFF8;
        pStreamData = HeapAlloc(nSize, 1);
        memcpy(pStreamData, pImage, ArchiveDecodeAlignedSize(FIELD_SCREEN_TIM_ARCHIVE_INDEX));
    } else {
        pStreamData = HeapAlloc(8, 1);
    }

    HeapFree(pImage);
    FieldLoadStreamSeds();
    FieldInitTextRender();
    g_FieldStreamFramePending = 1;
    FieldRestoreFramebuffers();
    FieldRenderSyncAndFlush();
    HeapConsolidate();
    FieldInitializeStreamPlayer();
    FieldPlayStreamedSequence();
    g_FieldStreamReadyFlag = 1;

    do {
        Vsync(0);
        FieldStepStreamPlayback(3);
    } while (g_FieldStreamFramePending != 0);

    pStreamInfo = (s16*)&g_FieldStreamLoopPlayback;
    while (1) {
        switch (g_FieldMode) {
            case FIELD_MODE_PLAYBACK:
                FieldClearAndSwapOTagInternal();
                FieldRenderFrame();
                FieldStepStreamPlayback(6);
                break;
            case FIELD_MODE_PLAIN:
                DrawSync(0);
                Vsync(0);
                PutDispEnv(&g_FieldCurRenderContext->dispEnv);
                PutDrawEnv(g_FieldCurRenderContext);
                FieldStepStreamPlayback(3);
                DrawSync(0);
                Vsync(0);
                PutDispEnv(&g_FieldCurRenderContext->dispEnv);
                PutDrawEnv(g_FieldCurRenderContext);
                FieldStepStreamPlayback(3);
                func_800A7948();
                break;
            case FIELD_MODE_STEP:
                FieldUpdateFrame();
                func_8007554C();
                FieldStepStreamPlayback(9);
                break;
        }

        if (g_FieldSystemMode == 0) {
            if (g_FieldMode == FIELD_MODE_STEP) {
                if (g_FieldButtonsPressedOnce & CTRL_BTN_SQUARE) {
                    break;
                }
                if (g_FieldScriptCounter != 0) {
                    break;
                }
            } else {
                FieldPollControllers();
                if (g_FieldButtonsPressedOnce & CTRL_BTN_CIRCLE) {
                    break;
                }
            }
        } else {
            if (g_FieldStreamFlags & 0x80) {
                FieldPollControllers();
                if (g_FieldButtonsPressedOnce & CTRL_BTN_CIRCLE) {
                    SoundSetCdVolumeWithFade(0, 10);
                    for (i = 0; i < 5; i++) {
                        Vsync(0);
                    }
                    break;
                }
            }
        }

        if (g_FieldMode == FIELD_MODE_STEP && g_FieldScriptCounter != 0) {
            break;
        }
        // The stream state words: g_FieldStreamTotalFrames sits six words below
        // g_FieldStreamLoopPlayback, and the original reaches it off the same base
        if (pStreamInfo[0] == 0 && g_FieldStreamFramePosition >= ((u16*)pStreamInfo)[-6]) {
            break;
        }
    }

    Vsync(0);
    DrawSync(0);
    func_801D43B0();
    FieldRenderSyncAndFlush();
    PutDispEnv(&g_FieldCurRenderContext->dispEnv);
    PutDrawEnv(g_FieldCurRenderContext);
    Vsync(0);
    DrawSync(0);
    HeapFree(pStreamData);
    HeapConsolidate();
    FieldSaveFramebuffers();
    func_80077884();

    rect.x = 0;
    rect.y = g_FieldFrameBufferIndex << 8;
    rect.w = 0x1E0;
    rect.h = SCREEN_HEIGHT;
    MoveImage(&rect, 0, g_FieldFrameBufferIndex << 8);
    DrawSync(0);
    Vsync(0);

    pRenderContext = &g_FieldRenderContexts[1];
    g_FieldCurRenderContext = pRenderContext;
    PutDispEnv(&pRenderContext->dispEnv);
    PutDrawEnv(g_FieldCurRenderContext);
    if (g_FieldMode != FIELD_MODE_STEP) {
        FieldImageConvert24BitTo15Bit(0);
    }
    Vsync(0);
    g_FieldRenderContexts[0].dispEnv.isrgb24 = 0;
    g_FieldCurRenderContext = &g_FieldRenderContexts[0];
    PutDispEnv(&g_FieldRenderContexts[0].dispEnv);
    PutDrawEnv(g_FieldCurRenderContext);
    rect.x = 0;
    rect.y = 0x100;
    rect.w = SCREEN_WIDTH;
    rect.h = SCREEN_HEIGHT;
    MoveImage(&rect, 0, 0);
    DrawSync(0);
    Vsync(0);
    g_FieldRenderContexts[1].dispEnv.isrgb24 = 0;
    g_FieldCurRenderContext = pRenderContext;
    PutDispEnv(&pRenderContext->dispEnv);
    PutDrawEnv(g_FieldCurRenderContext);

    if (g_FieldScriptSuppressScreenEffect != 0) {
        g_FieldScreenEffectSuppressed = 1;
    } else {
        g_FieldScreenEffectSuppressed = 0;
    }
    func_80077AB4();

    if (g_FieldMode != FIELD_MODE_STEP) {
        ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
        HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
        g_FieldScriptDataStreamActive = 0;
        FieldStartScriptDataStream();
        FieldFreeScriptDataStream();
        g_FieldScriptFadeDuration = FIELD_FADE_DURATION_DEFAULT;
        g_FieldScriptFadeMode = 1;
    }
    FieldStopSedsPlayback();
    g_FieldStreamId = FIELD_STREAM_ID_NONE;
    g_FieldMode = FIELD_MODE_PLAIN;
    g_FieldStreamPlayerInitialized = -1;
}

void FieldLoadSpriteSheetTIM(void) {
    u_long* pTimData;

    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    pTimData = HeapAlloc(ArchiveDecodeAlignedSize(FIELD_SPRITE_SHEET_ARCHIVE_INDEX), 0x1);
    ArchiveReadFileToBuffer(FIELD_SPRITE_SHEET_ARCHIVE_INDEX, pTimData, 0, 0x80);
    ArchiveCdDataSync(0);
    FieldLoadTIMWithClut(pTimData, 0x380, 0x0, 0x0, 0xE8, 0x0, 0x0);
    DrawSync(0);
    HeapFree(pTimData);
}

extern int g_FieldSpritePrimsAllocated;
extern POLY_FT4* g_FieldSpritePolys[];
extern void* g_FieldSpritePolysCopy;

void FieldFreeSpritePrimitives(void) {
    if (g_FieldSpritePrimsAllocated != 0) {
        g_FieldSpritePrimsAllocated = 0;
        DrawSync(0);
        HeapFree(g_FieldSpritePolys[0]);
        HeapFree(g_FieldSpritePolysCopy);
    }
}

extern u_short g_FieldSpriteSheetQuads[];
extern u_short g_FieldSpriteSheetRects[];
extern u_short D_800AEB6A[];
extern u_short D_800AEB6C[];
extern u_short D_800AEB6E[];

void FieldSetSpriteUVs(int nQuad, int x, int y) {
    u_long unk[6];
    POLY_FT4* pPoly;
    int nRect;
    int nY;
    int nW;
    int nX;
    int nH;
    int u0;
    int u1;
    int v0;
    int v1;

    nRect = g_FieldSpriteSheetQuads[nQuad * 4] * 4;
    nY = D_800AEB6A[nRect];
    nW = D_800AEB6C[nRect];
    nX = g_FieldSpriteSheetRects[nRect];
    pPoly = &g_FieldSpritePolys[g_FieldCurRenderContextIndex][nQuad];
    nH = D_800AEB6E[nRect];
    nY += y;
    u0 = nX + x;
    u1 = u0 + nW;
    v1 = nY + nH - 1;
    v0 = nY - 1;
    FieldClampPolyFT4UVs(pPoly, u0, v1, u1, v1, u0, v0, u1, v0);
}


extern POLY_FT4* g_FieldSpritePolys[];
extern s32 g_FieldSpritePrimsAllocated;
extern long FieldGetVec2Magnitude(long, long);
extern long ratan2(long y, long x);
extern s32 g_FieldSpriteAnimFrame;
extern s32 g_FieldSpritePaletteRow;

// Camera eye and at, 16.16 fixed point (the sprite colour code below reads
// them as three longs each)
typedef struct {
    /* 0x0 */ s32 vx;
    /* 0x4 */ s32 vy;
    /* 0x8 */ s32 vz;
} FieldCameraPosition;

extern FieldCameraPosition g_CameraEye;
extern FieldCameraPosition g_CameraAt;

// Primitive count one render context's sprite poly list holds
#define FIELD_SPRITE_POLY_COUNT 0x6D

// Colour of the sprite prims, and which ordering table slot they are linked into
#define FIELD_SPRITE_POLY_OT_INDEX 4

void FieldUpdateSpriteSheetPrims(void) {
    s32 nCameraAngle;
    s32 nInterpAngle;
    s32 nPolyCount;
    int i;

    if (g_FieldSpritePrimsAllocated == 0) {
        return;
    }
    nPolyCount = FIELD_SPRITE_POLY_COUNT;

    nCameraAngle = ratan2(
                       FieldGetVec2Magnitude((g_CameraAt.vx - g_CameraEye.vx) >> 16,
                           (g_CameraAt.vz - g_CameraEye.vz) >> 16),
                       (g_CameraAt.vy - g_CameraEye.vy) >> 16) &
        FIELD_ANGLE_MASK;
    nInterpAngle = g_CamInterpolation.curAngleY & FIELD_ANGLE_MASK;

    for (i = 0; i < 16; i++) {
        FieldSetSpriteUVs(i, (nInterpAngle >> 4) & 0xF, 0);
        addPrim(&g_FieldCurRenderContext->ot3[FIELD_SPRITE_POLY_OT_INDEX],
            &g_FieldSpritePolys[g_FieldCurRenderContextIndex][i]);
    }
    for (; i < 29; i++) {
        FieldSetSpriteUVs(i, 0, (nCameraAngle >> 4) & 0xF);
        addPrim(&g_FieldCurRenderContext->ot3[FIELD_SPRITE_POLY_OT_INDEX],
            &g_FieldSpritePolys[g_FieldCurRenderContextIndex][i]);
    }
    for (; i < 34; i++) {
        FieldSetSpriteUVs(i, (nInterpAngle & 0xF) << 3, 0);
        nInterpAngle >>= 2;
        addPrim(&g_FieldCurRenderContext->ot3[FIELD_SPRITE_POLY_OT_INDEX],
            &g_FieldSpritePolys[g_FieldCurRenderContextIndex][i]);
    }
    for (; i < 39; i++) {
        FieldSetSpriteUVs(i, (nCameraAngle & 0xF) << 3, 0);
        nCameraAngle >>= 2;
        addPrim(&g_FieldCurRenderContext->ot3[FIELD_SPRITE_POLY_OT_INDEX],
            &g_FieldSpritePolys[g_FieldCurRenderContextIndex][i]);
    }
    for (; i < 40; i++) {
        if ((g_FieldSpriteAnimFrame & 0xF) == 0) {
            g_FieldSpritePaletteRow++;
        }
        if (g_FieldSpritePaletteRow >= FIELD_SPRITE_PALETTE_ROW_COUNT) {
            g_FieldSpritePaletteRow = 0;
        }
        FieldSetSpriteUVs(i, 0, g_FieldSpritePaletteRow << 3);
        addPrim(&g_FieldCurRenderContext->ot3[FIELD_SPRITE_POLY_OT_INDEX],
            &g_FieldSpritePolys[g_FieldCurRenderContextIndex][i]);
    }
    for (; i < 42; i++) {
        FieldSetSpriteUVs(i, (g_FieldSpriteAnimFrame >> 2) & 0xF, 0);
        addPrim(&g_FieldCurRenderContext->ot3[FIELD_SPRITE_POLY_OT_INDEX],
            &g_FieldSpritePolys[g_FieldCurRenderContextIndex][i]);
    }
    for (; i < 43; i++) {
        if (!(g_FieldSpriteAnimFrame & 0x10)) {
            addPrim(&g_FieldCurRenderContext->ot3[FIELD_SPRITE_POLY_OT_INDEX],
                &g_FieldSpritePolys[g_FieldCurRenderContextIndex][i]);
        }
    }
    for (; i < nPolyCount; i++) {
        addPrim(&g_FieldCurRenderContext->ot3[FIELD_SPRITE_POLY_OT_INDEX],
            &g_FieldSpritePolys[g_FieldCurRenderContextIndex][i]);
    }
    g_FieldSpriteAnimFrame++;
}

// PARKED 85.21% - 784 bytes / 196 insns against retail's 772 / 194 (0x800A8BA4 - 0x800A8EAC).
// Round 495: re-measured live twice. (a) The stored body is still the best known: 85.21 / 784 / 196.
// (b) The one lead round 454 left unmeasured - spelling the quad table with its real name
// g_FieldSpriteSheetQuads (0x800AEF14) instead of D_800AEF16 (its +2, in u_short units), so all four
// record fields are non-negative offsets: SAME code and SAME size, 85.19% (the 0.02 is
// only the reloc symbol name - retail names D_800AEF16 and both link to the same bytes). Kept below
// because it is the realistic spelling and matches the matched FieldSetSpriteUVs next door; retail's
// two preheader bases (0x800AEF16 and 0x800AEF10, its -6) come out either way - ours hoists
// g_FieldSpriteSheetQuads+2 into the same address.
// THE CAUSE IN THE ROUND-454 NOTE IS WRONG, and the correction is the useful part: "the original had no
// register to give a giv" is not the mechanism. tools/scripts/probe_misc5_giv.c (cc1_probe.sh with this
// unit's real cc1) reproduces the three-base quad access over a biv, and cc1 makes POINTER givs even
// with all nine callee-saved registers already used inside the loop and even with ONE use of the product
// (ProbeGivFew emits addu $17,$17,8 / lhu $2,0($17)). loop.c allocates givs before global.c ever sees
// the pressure, so retail's recomputed sll $s2,3 cannot come from a plain nQuad * 4 index at all: the
// original must have had something that stops the mult giv, and the counter retail leaves alive in $s2
// (used only by its own products) is exactly what a reduced body cannot keep. So residual 1 is not a
// spelling question - do not spend another lane on index spellings before solving that.
// Residual 2 (three of the five FieldClampPolyFT4UVs stack stores sunk into case 0's body where retail
// has them in the one shared tail) is downstream of residual 1, the same register shift; the call
// argument list itself is already retail's, verified instruction by instruction.
// Settled facts: 0x6D POLY_FT4 prims (HeapAlloc(FIELD_SPRITE_POLY_COUNT * sizeof(POLY_FT4)) = 0x1108
// twice); the quad record is four u_short (x, y, rectIndex, flags), flags read twice at
// g_FieldSpriteSheetQuads[nQuad * 4 + 1] (ABR = (flags >> 4) and 0xF, UV orientation = flags and 0xF,
// cases 0-3, no default); the rect record is x, y, w, h at g_FieldSpriteSheetRects (0x800AEB68), read
// through the pRect = D_800AEB6C local (a measured win: lhu a3,-4(t0) for x, 0/2 for w and h) plus
// D_800AEB6A for y, which retail re-forms with its own lui/addiu inside the loop; nABR stays live
// across the loop in a callee-saved register; *pPolyNext = *pPoly is the last statement and gives the
// 2x unrolled 0x28-byte copy. Presets ruled out: gcc-2.6.0 85.46, gcc-2.7.2-cdk 83.45. Permuter round
// 440 found only wrong code (it overwrote the quad counter) - rejected.
// Round 571 (fresh clone, re-measured live): 85.19 / 784 bytes / 196 insns against retail 772 / 194. The 85.21 in the round-495 note is the D_800AEF16 spelling of the same body - identical code, the 0.02 is the reloc name only. Residual is single-caused and the diff is 154 lines of fallout from it: ours reduces the quad base to a pointer giv (extra addiu s1/s4/s2, 8 in the latch, no sll) where retail recomputes sll s2,3 twice per iteration and adds three bases off s7 = D_800AEF10, so the register set, the three stack stores sunk into case 0 and the loop-tail offsets all shift. -O1 61.76, and the round-495 note already rules out 2.6.0 (85.46) and cdk (83.45); its probe evidence says a plain nQuad * 4 index always gets a giv, so the next attempt has to explain why retail's recompute survives strength reduction, not restate the index. Best lead found this round: lever g-invariant-addend-keeps-mul (an invariant additive term in the index keeps the multiply alive because the giv becomes a sum of two induction quantities) - nobody has looked for the invariant addend retail's quad index would need (nQuad starts at 0 here, so it is not the obvious `+ start`).
// Round 582 (fresh clone): old body re-measured live at 85.19 / 784 / 196, unchanged. m2c_draft printed
// the same structure it always had (`var_s2 * 8 + &D_800AEF16`), so there was nothing to port.
// THE MULT GIV IS DODGED AFTER ALL - lever g-qimode-index-blocks-the-mult-giv does apply here, and the
// round-495 note's "circularity" is only about spellings that keep nQuad an s32: declaring the counter
// `u8 nQuad` (or `s16 nQuad`, same score and size) makes loop.c refuse the `nQuad * 4` mult giv, and the
// diff's address shapes become retail's own: `sll a2,s2,0x3` + three `addu` off the quad base, then
// `sll v1,v1,0x3` + three `addu` off D_800AEB6C, `lhu a3,-4`. 85.19 -> 86.51 percent, 796 bytes / 199
// insns against retail 772 / 194 (was 784 / 196). The body below is that one. Its residual is the price
// of the kill - `andi a2,s2,0xff` before the sll, which retail does not have (so retail's counter is not
// a narrow type) - plus ~4 more insns of fallout (the D_800AEB6A read still goes through $at rather than
// retail's `addu v0,v0,t3`, and the three case-0 stack stores are not sunk). Next attempt starts HERE and
// has to kill the giv without the andi: a copy of the counter at ONE index site only (levers
// a-loaded-byte-in-its-own-local-breaks-an-index-cse / g-power-of-2-mult-giv...) is the untested form.
// -fno-strength-reduce DIAGNOSTIC (throwaway build.ninja edit, restored): the givs go and the quad shapes
// are retail's, but the poly pointer's own `i * 0x28` giv goes too, so the body is 84.48 / 780 / 195;
// with a source byte-offset accumulator for the polys (`nPolyOffset += sizeof(POLY_FT4)`) it is 87.07 /
// 788 / 197. NOT SHIPPABLE as a preset: under the flag 10 of this unit's 35 matched C functions drop
// below 100 (FieldZoomFadeEffectInitialize 63.57, FieldZoomFadeEffectUpdate 77.20,
// FieldInitializeParticlePrimitives 84.18, FieldZoomFadeEffectSetPolygonColor 85.71,
// FieldUpdateSpriteSheetPrims 86.71, FieldSaveFramebuffers 88.50, FieldSetVRAMTextureSemiTrans 90.62,
// FieldImageConvert24BitTo15Bit 91.76, FieldAddParticlePrims 95.79, FieldUnloadSceneAndFade 99.98), so
// PRESET_NO_STRENGTH_REDUCE is dead for field/main/misc5 - do not propose it again on this unit.
// The body keeps a byte-offset accumulator for the two poly pointers (identical code to
// `&g_FieldSpritePolys[0][i]` under the unit flags, 85.21 vs 85.19, and load-bearing under the flag), so
// it is ROUGH at those two lines: the honest spelling is the array subscript.
// PARKED 92.01% - 772 bytes / 193 insns against retail's 772 / 194: SIZE-EXACT, and the loop latch, the eight vertex stores, the clamp argument list and both switch shapes now match retail instruction for instruction (the remaining 135 differing lines are register names plus the three residuals below).
// ROUND 583 FOUND THE PARK WAS WRONG CODE in its last two clamp arms: retail's shared tail stores a2 into 0x10(sp), and a2 is the SAME register as its second argument, so every arm passes the UV rect as (u0, v0, u1, v0, u0, v1, u1, v1) - cases 2 and 3 pass nSrcY + nH - 1 as the fifth argument where the old body passed nSrcY - 1. With that fixed, gcc full-cross-jumps all four arms into retail's single 5-store tail. Also moved nQuad++ before nPolyOffset += sizeof(POLY_FT4) so the lattice order is retail's (its addiu s1,s1,40 is the bnez delay slot). 86.51 -> 92.01. Lesson: check a park's argument list against the shared tail's register reuse before trusting its percentage.
// Residual 1, two andi on the quad index: the price of the u8 nQuad that lever g-qimode-index-blocks-the-mult-giv uses to stop the mult giv. Retail has NEITHER the andi NOR an sltiu test, so per that lever's own judge rule retail's counter was not narrow, and the honest s32 body pays the giv (measured 90.55 / 760 / 190, three addiu sN,sN,8 pointer givs and no sll).
// Residual 2, D_800AEB6A[nRect] goes through $at instead of retail's lui/addiu into t3 + addu reused across all four rect reads. Reading y off the shared pRect base instead (pRect[nRect - 1]) scores 93.72 but is 764 bytes, 8 short, so it cannot be retail's spelling.
// Residual 3, three register swaps with no instruction difference: the flags base vs the x/y/rect base (retail s8/s7, ours s7/s6) and polycopy vs the rect table (retail s6/s5, ours s5/s6), plus a0/v1 and t0/t1 in the quad and rect loads.
// No dlabel data in the stub (convertible.py: linkable). Presets: 2.6.0 85.46 and cdk 83.45 were measured on the OLD body; the only preset question left is whether any compiler emits retail's sll without the andi, and the g-qimode lever says no.
// ROUND 630 (fresh clone): un-parked and re-measured live at 92.01 / 772 bytes (size-exact), unchanged. Three measured attempts this round, all aimed at residual 1+2 (the two andi from the u8 counter, and D_800AEB6A's $at form): (a) pRectY pointer local for the y read (`pRectY = D_800AEB6A; nSrcY = pRectY[nRect];`) - NO CHANGE, 92.01 identical code: gcc 2.7.2 folds symbol+reg back into its symbolic addressing mode, so a pointer local can never produce retail's la-into-t3, the address has to reach the add as an opaque integer value, which is ROUGH; (b) int nQuad plus two base pointer locals pQuadRect = &g_FieldSpriteSheetQuads[-2] / pQuadFlags = &g_FieldSpriteSheetQuads[1] (retail's s7/s8 pair) - 87.05 / 732 bytes / 183 insns, the mult giv comes back exactly as the 90.55 measurement said; (c) u8 nQuad plus the same two base locals - 91.41 / 764 / 191, i.e. the base-pointer pair alone COSTS 2 insns, so the park's single g_FieldSpriteSheetQuads spelling is the better one. NEW STRUCTURAL FACT: retail's rect block is 19 insns (sll, THREE addu off the w base for the three reads, lui+addiu la into t3, 3 lhu, sll, three addu off the w base, addu idx+base for y, 4 lhu) against our 17 - retail does NOT CSE its three identical `addu s5+v0` and its y base is a full la used as a value, so the last 2 insns of the size are unreachable from any typing of the reads; combined with the 2 andi that is why this body cannot be closed by spelling (measured, not assumed).
// ROUND 659 (fresh clone, redo lane): un-parked and re-measured live at 92.01 / 772 bytes / 193 insns (size-exact), unchanged. Two new
// measured attempts, both aimed at residual 1 (the two andi): (a) the loop.c goto form (`if (i < FIELD_SPRITE_POLY_COUNT) { scan: ...;
// i++; if (i < FIELD_SPRITE_POLY_COUNT) goto scan; }`) with an honest `int nQuad` - no NOTE_INSN_LOOP_BEG, so loop.c neither makes the
// mult giv NOR hoists the three symbol bases: the andi and the giv are BOTH gone and the quad/rect addresses take retail's `sll + addu`
// shapes, but every base is re-formed in the loop through $at: 84.85 / 756 / 189. (b) the same goto form with the two quad bases hoisted
// by the SOURCE (`pQuad = &g_FieldSpriteSheetQuads[-2]; pQuadFlags = &g_FieldSpriteSheetQuads[1];`): 91.79 / 756 / 189 - retail's
// per-iteration sll with NO andi is reachable after all, but the body is 16 bytes short: cse folds retail's three identical
// `addu base,idx` sums into one addu plus three displacements (4 insns) and our D_800AEB6A read is one insn shorter than retail's in-loop
// la. So retail's six duplicate adds are a post-cse (reload or loop.c) artifact no spelling reproduces, and the size-exact 92.01 body
// that pays the two andi stays the best. Do not re-run the goto form: it trades the andi for a 16-byte hole.
// ROUND 679 (redo lane): re-measured live at 92.01% / 772 bytes / 193 insns. THE 'SIZE-EXACT' CLAIM IN EVERY NOTE BELOW IS WRONG: retail is 0x800A8BA4..0x800A8EAC = 0x308 = 776 bytes / 194 insns, so the park is 4 bytes SHORT (one instruction) and can never link. The size ledger, reconciled instruction by instruction this round: park = retail - 1 (the y read is lui/addu/at + lhu instead of lui/addiu/la + addu + lhu), - 2 (cse merges retail's THREE identical 'addu pRect+nRect' into one add plus three displacements), + 2 (the two andi the u8 counter pays for). Retail's redundant triple add is POST-CSE (three byte-identical instructions in one basic block with no store between them - cse1 cannot emit that), so it is not reachable from any source spelling; the park's arithmetic is otherwise retail's own. New measurements this round on the CURRENT body (not the 85% one the old notes screened): -G0 92.01 identical, gcc-2.6.0 90.32, gcc-2.7.2-cdk compile-fails, -O3 compile-fails. Also read the exact register rotation for the next lane: both bodies save ra+fp+s0-s7 and use the same NINE values (pPoly s0, poly offset, nQuad, loop counter, nABR, pRect base, polycopy, quad base, flags base), so the diff's 135 lines are one cyclic shift of that set - retail [fp=flags, s7=quad, s6=polycopy, s5=pRect], ours [fp=pRect, s7=flags, s6=quad, s5=polycopy] - not a missing value. Park stands: closed by the andi/cse ledger above, not by a spelling nobody tried.
// BODY BELOW: best known, 92.01% / 772 bytes / 193 insns against retail's 776 / 194 (0x800A8BA4..0x800A8EAC =
// 0x308) - one instruction SHORT, so it cannot link as C; only the parking keeps the unit's bytes.
// ROUND 700 (park lane): un-parked and re-measured live at 92.01 / 772 / 193, unchanged; no spelling tried, on purpose.
// The residual is closed by two entries in tools/rounds/levers.md, not by a spelling nobody tried:
//  - the two / three duplicate `addu base,idx` per iteration (retail re-forms them, we cse them to one) is exactly
//    lever a-duplicated-source-level-sum-is-folded-before-loop-c-sees-it: for a source-level `base + offset` cse1
//    folds the sum before loop.c runs and -fno-rerun-cse-after-loop / -fno-strength-reduce leave the body
//    byte-identical (measured there on field/main/main FieldLoadUITextures and twice more in this repo).
//  - the y read's la-into-a-register shape is lever a-pointer-local-to-a-scalar-global-always-folds: a pointer
//    local to a symbol folds unless the BASE OBJECT is declared with a struct type, and here the rect table's
//    u_short spelling (g_FieldSpriteSheetRects, 0x800AEB68) is shared with the already-matched FieldSetSpriteUVs
//    above, so retyping it is out of bounds for this function (it would move a matched neighbour). None of the
//    other levers apply: -G0 92.01 identical, 2.6.0 90.32, cdk and -O3 do not compile the body (round 679).
// ROUND 720 (park lane): the round-700 note's "merged duplicate adds" verdict was WRONG, and so was the
// `a-duplicated-source-level-sum-is-folded` reading of it: what makes cse fold the rect block is the pRect
// POINTER LOCAL, not the arithmetic. Retail writes the rect table's SYMBOL at each use, and so does the
// already-matched FieldSetSpriteUVs just above (`nY = D_800AEB6A[nRect]; nW = D_800AEB6C[nRect];`), so the
// honest spelling is the symbol; with `pRect` dropped, gcc emits retail's THREE `addu base,idx` off the rect
// base (and the quad block already had its three). 92.01 / 772 / 193 -> 94.71% / 788 bytes / 197 insns, 83
// differing lines (from 135). Retail is 776 / 194, so the body is now 3 insns OVER, ledgered exactly:
//   +2 the two `andi 0xff` the u8 nQuad pays (retail's counter is masked nowhere),
//   +2 the srcX read: `D_800AEB6C[nRect - 2]` folds its -2 into a SYMBOL (la D_800AEB68, 2 insns) where retail
//      keeps it as the -4 displacement off its 6C base, so we carry one extra own-symbol la pair,
//   -1 the y read goes through `$at` (lui at / addu at,at,v0 / lhu %lo(at), 3 insns) where retail la's
//      D_800AEB6A into t3 and does `addu v0,v0,t3` (4). Both are one read each, and the -1 half is the ROUGH
//      cast-and-offset form the earlier notes measured; the +2 half wants the y base as a VALUE while srcX
//      wants it as a DISPLACEMENT, which no one spelling of the same table reaches.
// Measured this round on the 94.71 body: a `u_short* pRect` local for the srcX read ALONE 93.55 / 796 / 199
// (gcc then splits BOTH rect symbols, la 6C and la 6E), and `nH = D_800AEB6E[nRect]` 92.72 / 792 / 198.
// Presets re-screened this round on the live body: gcc-2.7.2-cdk 89.94, cdk -G0 86.74, unit flags with -G0
// 92.01 identical, so the preset is not the answer either (-O3/cdk had been 'compile fails' on the older body).
// To reach 776 exactly three things must all land at once: no andi (an int counter costs the mult giv, measured
// 87.05 / 732 / 183), srcX as a -4 displacement, and the y read as an la+addu - the first and third have each
// been measured unreachable in isolation, so this stays parked at 94.71. Below 99%, so no permuter run.
// ROUND 729 (park lane): un-parked and re-measured live at 94.71 / 788 bytes / 197 insns (retail 776 / 194); three measured attempts, none a new best, so the body below is unchanged. (1) lever g-source-local-holding-the-doubled-index applied with a source int local for the product, both placements: `int quadIndex = nQuad * 4;` after SetPolyFT4 with the u8 counter is 92.62 / 800 / 200 (the local itself becomes a biv - two extra `addiu sN,sN,8` latches), and `int nQuad` + the same local as the loop body's FIRST statement is 90.93 / 776 / 194 - SIZE-EXACT with retail but 136 differing lines, because the givs come back (s2/s4 stepped by 8, no per-iteration sll) and the register set shifts; so that lever does not transfer to a product that is also a symbol address in this unit. (2) the y read moved onto the srcX base symbol (`nSrcY = g_FieldSpriteSheetRects[nRect + 1]`, i.e. one la instead of two intended) is BYTE-IDENTICAL in size and score to the park: 94.71 / 788 / 197, gcc re-forms the symbol+index as ONE memory operand (`lhu t0,2(at)`, the assembler's $at macro) instead of reusing the hoisted t3 base it already has for srcX - lever g-at-symbol-plus-register-is-assembler-only, whose only remaining trace is the reloc name (g_FieldSpriteSheetRects instead of D_800AEB6A, same linked bytes). Reverted to the D_800AEB6A spelling, which is the matched neighbour's. (3) the re-measure of the park body itself: 94.71 / 788 / 197, identical to rounds 700/720. Ledger to link is still exactly +2 andi (u8 counter, retail masks nowhere), +2 srcX own-symbol la, -1 y \$at; the first and third are each measured unreachable in isolation, so this stays parked. Below 99%, so no permuter run.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc5", func_800A8BA4);
#else
void func_800A8BA4(void) {
    POLY_FT4* pPoly;
    POLY_FT4* pPolyNext;
    int i;
    u8 nQuad;
    int nRect;
    int nX;
    int nY;
    int nW;
    int nH;
    int nSrcX;
    int nSrcY;
    int nABR;
    int nPolyOffset;

    FieldLoadSpriteSheetTIM();
    nABR = 0;
    g_FieldSpritePaletteRow = 0;
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    g_FieldSpritePolys[0] = HeapAlloc(FIELD_SPRITE_POLY_COUNT * sizeof(POLY_FT4), 0);
    g_FieldSpritePolysCopy = HeapAlloc(FIELD_SPRITE_POLY_COUNT * sizeof(POLY_FT4), 0);

    nQuad = 0;
    nPolyOffset = 0;
    for (i = 0; i < FIELD_SPRITE_POLY_COUNT; i++) {
        pPoly = (POLY_FT4*)((u8*)g_FieldSpritePolys[0] + nPolyOffset);
        pPolyNext = (POLY_FT4*)((u8*)g_FieldSpritePolysCopy + nPolyOffset);
        SetPolyFT4(pPoly);

        pPoly->r0 = 0x80;
        pPoly->g0 = 0x80;
        pPoly->b0 = 0x80;
        pPoly->clut = GetClut(0, 0xE8);

        switch ((g_FieldSpriteSheetQuads[nQuad * 4 + 1] >> 4) & 0xF) {
        case 0:
            nABR = 1;
            break;
        case 1:
            nABR = 2;
            break;
        }
        pPoly->tpage = GetTPage(0, nABR, 0x380, 0);
        SetSemiTrans(pPoly, 1);

        nX = g_FieldSpriteSheetQuads[nQuad * 4 - 2];
        nY = g_FieldSpriteSheetQuads[nQuad * 4 - 1];
        nRect = g_FieldSpriteSheetQuads[nQuad * 4] * 4;
        nW = D_800AEB6C[nRect];
        nH = D_800AEB6C[nRect + 1];
        nSrcX = D_800AEB6C[nRect - 2];
        nSrcY = D_800AEB6A[nRect];

        pPoly->x0 = nX;
        pPoly->y0 = nY;
        pPoly->x1 = nX + nW;
        pPoly->y1 = nY;
        pPoly->x2 = nX;
        pPoly->y2 = nY + nH;
        pPoly->x3 = nX + nW;
        pPoly->y3 = nY + nH;

        switch (g_FieldSpriteSheetQuads[nQuad * 4 + 1] & 0xF) {
        case 0:
            FieldClampPolyFT4UVs(pPoly, nSrcX, nSrcY, nSrcX + nW, nSrcY,
                nSrcX, nSrcY + nH, nSrcX + nW, nSrcY + nH);
            break;
        case 1:
            FieldClampPolyFT4UVs(pPoly, nSrcX + nW - 1, nSrcY, nSrcX - 1, nSrcY,
                nSrcX + nW - 1, nSrcY + nH, nSrcX - 1, nSrcY + nH);
            break;
        case 2:
            FieldClampPolyFT4UVs(pPoly, nSrcX, nSrcY + nH - 1, nSrcX + nW, nSrcY + nH - 1,
                nSrcX, nSrcY - 1, nSrcX + nW, nSrcY - 1);
            break;
        case 3:
            FieldClampPolyFT4UVs(pPoly, nSrcX + nW - 1, nSrcY + nH - 1, nSrcX - 1, nSrcY + nH - 1,
                nSrcX + nW - 1, nSrcY - 1, nSrcX - 1, nSrcY - 1);
            break;
        }
        *pPolyNext = *pPoly;
        nQuad++;
        nPolyOffset += sizeof(POLY_FT4);
    }
    g_FieldSpritePrimsAllocated = 1;
}
#endif



















// One rectangle (x0,y0,x1,y1) plus one texture rectangle (u0..v3) per shape.
extern ParticleShape D_800AF27C[];


// PARKED 96.58% - 512 bytes / 128 insns against retail's 520 / 130 (0x800A8EAC - 0x800A90B4).
// Round 466: un-parked and re-measured live, identical (96.58 / 512 / 128, the two missing insns are
// the x0s and y0s recomputes). lever a-retail-recomputes-a-shift-the-sum-also-needs is this exact
// function and says not to spend a lane on spellings, so no new spelling was tried. One new reading
// of the frame, for whoever tries again: the 0x5C of untouched local storage at 0x24..0x80 (the
// saves start at 0x80) is real - nothing in the body references it, so the pad below is the only
// honest spelling of the frame and the original's dead local says nothing about the sll shape.
// Round 453: re-measured live, unchanged, and the four-vs-six sll residual is now CLOSED as a
// cc1 cse gap rather than a source shape. Retail's eight vertex stores need four values (vx0 =
// x1s-x0s, vy0 = y1s-y0s, vx1 = x0s+x1s, vy1 = y0s+y1s, where xs = x<<4) and retail computes SIX
// sll for them: `sll a3,a3,4` (x1s) and `sll a1,a1,4` (y1s) are shared between the difference and
// the sum, but `sll a0,a1,4`/`sll v0,a2,4` (x0s, y0s) are recomputed later as `sll a1,a1,4`/
// `sll a2,a2,4` - in each `subu a0,a3,a0` the result takes the register of the SECOND operand, so
// that cse entry dies and the sum re-forms it. Every source spelling gives 4 sll instead, because
// our allocator puts the subu result in a third register and keeps x0s/y0s alive for the sum.
// Ten spellings measured with cc1_probe.sh (one run each, this unit's real cc1): the four int
// locals with the eight stores below, `u_short` locals, the four vx values then the four vy
// values, the shifted extremes in their own locals (sx0 = x0 << 4, ...), a `SVECTOR*` vertex
// pointer local, a `ParticleShape* pShape` local with inline field reads, no locals at all with the
// table read inline at all 16 sites, `x0 * 16 + x1 * 16` for the sums, and `(x0 << 4) - -(x1 << 4)`
// for the sums - all 4 sll, except the pointer-local form (sll after the subu) and the inline-read
// forms (16 lhu, the stores invalidate the load entries). A second tell that retail had one more
// live pseudo at the loads: its four lhu start at a1 with a0 left free, every spelling here starts
// at a0. -O1 73.08, -O3 also 4 sll, gcc-2.7.2-cdk 71.36, gcc-2.6.0 96.58 (identical to Default),
// so no preset recovers it either. Precedent: the companion fact of lever
// c-a-minus-chain-reassociates-the-subtract - an "extra instructions retail has" gap of one
// recompute per axis is a cse difference to park. Below 99% there is no permuter run.
// Frame: retail's 0x98 is 0x24 of o32 stack args plus ~0x5C of local storage nobody has explained;
// the `_pad[0x58]` below reproduces it, so the prologue and every stack offset match. No dlabel
// data in the stub (convertible.py: linkable), and nothing in this body depends on the pad.
// Round 571 (fresh clone, re-measured live): still 96.58 / 512 bytes / 128 insns against retail 520 / 130. Nothing new tried on purpose: lever a-retail-recomputes-a-shift-the-sum-also-needs is this very function and closes it as a cc1 cse quantity gap (retail's subu ties the result to the SECOND operand's register so the shifted x0/y0 dies there and the sum re-forms it; one source occurrence per axis can never produce that). Preset -O1 61.76 (measured again this round).
// Round 580 (fresh clone, un-parked and re-measured live, then re-parked): 96.58 / 512 bytes /
// 128 insns against retail 520 / 130 - unchanged, and the residual is exactly the two missing
// x0s/y0s recomputes: ours does sll a0,a0,0x4 (in place on the dying raw x0) plus one addu in
// place, retail does sll a0,a1,0x4 into a FRESH register for the subu and a later sll a1,a1,0x4
// for the sum. Everything else - the frame, the four lhu in a1..t0, the clamp argument list, the
// two POLY_FT4 copies - is already retail instruction for instruction (34 differing lines, all
// register names plus those 2 insns and the copy-loop bne target).
// One sharpening of the round-466 quantity proof, which is what makes it terminal: reading the
// registers off both bodies says retail has raw x0/y0 with TWO uses (its first shift writes a
// fresh register, so the raw value stays live for the second shift and dies there in place) while
// ours has raw x0/y0 with ONE use and the SHIFTED value as the 2-use qty. Six sll therefore needs
// two source occurrences of x0 << 4 that cse must not merge, and cse merges identical trees inside
// one basic block; no call, label or aliasing store sits between them in retail. lever
// a-retail-recomputes-a-shift-the-sum-also-needs is this function and says not to probe spellings,
// so none were probed this round either. Below 99% there is no permuter run.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc5", FieldInitializeParticlePrimitive);
#else
void FieldInitializeParticlePrimitive(ParticlePrimitive* pParticle, int nShape, int nTextureMode) {
    POLY_FT4* pPoly;
    POLY_FT4* pPolyNext;
    int x0;
    int y0;
    int x1;
    int y1;
    char _pad[0x58]; // unused, reproduces the original 0x98 frame

    pPoly = &pParticle->poly[0];
    pPolyNext = &pParticle->poly[1];
    SetPolyFT4(pPoly);

    x0 = D_800AF27C[nShape].x0;
    y0 = D_800AF27C[nShape].y0;
    x1 = D_800AF27C[nShape].x1;
    y1 = D_800AF27C[nShape].y1;

    pParticle->vertices[0].vz = 0;
    pParticle->vertices[1].vz = 0;
    pParticle->vertices[2].vz = 0;
    pParticle->vertices[3].vz = 0;

    setRGB0(pPoly, 0x80, 0x80, 0x80);

    pParticle->vertices[0].vx = (x1 << 4) - (x0 << 4);
    pParticle->vertices[0].vy = (y1 << 4) - (y0 << 4);
    pParticle->vertices[1].vx = (x0 << 4) + (x1 << 4);
    pParticle->vertices[1].vy = (y1 << 4) - (y0 << 4);
    pParticle->vertices[2].vx = (x1 << 4) - (x0 << 4);
    pParticle->vertices[2].vy = (y0 << 4) + (y1 << 4);
    pParticle->vertices[3].vx = (x0 << 4) + (x1 << 4);
    pParticle->vertices[3].vy = (y0 << 4) + (y1 << 4);

    FieldClampPolyFT4UVs(pPoly,
        D_800AF27C[nShape].u0, D_800AF27C[nShape].v0 + 0x40,
        D_800AF27C[nShape].u1 - 1, D_800AF27C[nShape].v1 + 0x40,
        D_800AF27C[nShape].u2, D_800AF27C[nShape].v2 + 0x3F,
        D_800AF27C[nShape].u3 - 1, D_800AF27C[nShape].v3 + 0x3F);

    SetSemiTrans(pPoly, 0x1);
    pPoly->tpage = GetTPage(0x0, nTextureMode, 0x3C0, 0x140);
    pPoly->clut = GetClut(0x100, 0xF7);

    *pPolyNext = *pPoly;
}
#endif




extern int g_FieldScreenImageStored;
extern u_long* g_FieldStoredImageBuffer;

typedef struct {
    /* 0x0 */ u_long unk0[0x2000];
} FieldStoredImage; // Size: 0x8000

void FieldMoveStoredImageToHeap(int nHeapType) {
    u_long* pImage;

    if (g_FieldScreenImageStored == 1) {
        HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
        pImage = HeapAlloc(sizeof(FieldStoredImage), nHeapType);
        *(FieldStoredImage*)pImage = *(FieldStoredImage*)g_FieldStoredImageBuffer;
        HeapFree(g_FieldStoredImageBuffer);
        g_FieldStoredImageBuffer = pImage;
    }
}

extern RECT g_FieldStoredImageDest[];

void FieldStoreScreenImage(void) {
    if (g_FieldScreenImageStored != 1) {
        g_FieldScreenImageStored = 1;
        HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
        g_FieldStoredImageBuffer = HeapAlloc(sizeof(FieldStoredImage), 0x1);
        setRECT(&g_FieldStoredImageDest[0], 0x3C0, 0x100, 0x40, 0x100);
        StoreImage(&g_FieldStoredImageDest[0], g_FieldStoredImageBuffer);
        DrawSync(0);
    }
}

void FieldRestoreScreenImage(void) {
    if (g_FieldScreenImageStored != 0) {
        g_FieldScreenImageStored = 0;
        setRECT(&g_FieldStoredImageDest[0], 0x3C0, 0x100, 0x40, 0x100);
        LoadImage(&g_FieldStoredImageDest[0], g_FieldStoredImageBuffer);
        DrawSync(0);
        HeapFree(g_FieldStoredImageBuffer);
    }
}
