#include "common.h"
#include "system/memory.h"
#include "field/effects.h"
#include "field/main.h"
#include "field/script_vm.h"
#include "psyq/libgte.h"

extern u_short g_FieldDistortionStripPositions[30];

/* buffer0/buffer1 and buffer2/buffer3 are the two render-context pages of the
   same pair of buffers, selected with the current context index. */
#define DISTORTION_MOVE_BUFFER() \
    (((DR_MOVE**)&g_FieldEffects.distortion.moveBuffer0)[g_FieldCurRenderContextIndex])
#define DISTORTION_PRIM_BUFFER() \
    (((POLY_FT4**)&g_FieldEffects.distortion.primBuffer0)[g_FieldCurRenderContextIndex])

#define DISTORTION_GRID_ROWS 20 /* prims per grid row */
// The grid's rows; those below the scene rows are textured from their own VRAM page
#define DISTORTION_ROWS 17
#define DISTORTION_SCENE_ROWS 14
// The 64x16 strips copied into that page, and its VRAM position
#define DISTORTION_STRIP_COUNT 15
#define DISTORTION_STRIP_VRAM_X 0x3C0
#define DISTORTION_PRIM(row, col) DISTORTION_PRIM_BUFFER()[(row) * DISTORTION_GRID_ROWS + (col)]

typedef struct {
    /* 0x0 */ u_long tag;
    /* 0x4 */ u_char unk4[0xBC];
} DistortionDrawMode; // Size: 0xC0

// Each context's element is g_FieldDrawModes[context][3], declared with the array's stride.
extern DistortionDrawMode g_FieldDistortionDrawMode[2];

void FieldDistortionFree(void) {
    g_FieldEffects.distortion.isActive = 0;
    if (g_FieldDistortionBuffersAllocated) {
        HeapFree(g_FieldEffects.distortion.moveBuffer0);
        HeapFree(g_FieldEffects.distortion.moveBuffer1);
        HeapFree(g_FieldEffects.distortion.primBuffer0);
        HeapFree(g_FieldEffects.distortion.primBuffer1);
        g_FieldDistortionBuffersAllocated = 0;
    }
}

void FieldDistortionInitialize(int isResume) {
    int i;
    int j;
    int offset;
    RECT rect;

    g_FieldEffects.distortion.isActive = 1;

    if (g_FieldDistortionBuffersAllocated == 0) {
        g_FieldEffects.distortion.moveBuffer0 = HeapAlloc((DISTORTION_STRIP_COUNT + 1) * sizeof(DR_MOVE), 0);
        g_FieldEffects.distortion.moveBuffer1 = HeapAlloc((DISTORTION_STRIP_COUNT + 1) * sizeof(DR_MOVE), 0);
        g_FieldEffects.distortion.primBuffer0 = HeapAlloc(0x3840, 0);
        g_FieldEffects.distortion.primBuffer1 = HeapAlloc(0x3840, 0);
        g_FieldDistortionBuffersAllocated = 1;

        offset = 0;
        for (i = 0; i < DISTORTION_ROWS; i++) {
            for (j = 0; j < DISTORTION_GRID_ROWS; j++) {
                POLY_FT4* pPoly = &g_FieldEffects.distortion.primBuffer0[j + offset];
                POLY_FT4* pPoly2 = &g_FieldEffects.distortion.primBuffer1[j + offset];

                SetPolyFT4(pPoly);
                SetSemiTrans(pPoly, 0);
                pPoly->r0 = 0x80;
                pPoly->g0 = 0x80;
                pPoly->b0 = 0x80;
                pPoly->x0 = j * 16;
                pPoly->y0 = i * 16;
                pPoly->x1 = (j + 1) * 16;
                pPoly->y1 = i * 16;
                pPoly->x2 = j * 16;
                pPoly->y2 = i * 16 + 16;
                pPoly->x3 = (j + 1) * 16;
                pPoly->y3 = i * 16 + 16;

                if (i >= DISTORTION_SCENE_ROWS) {
                    pPoly->u0 = (j * 16) & 0x3F;
                    pPoly->v0 = (j >> 2) * 16 + (i - DISTORTION_SCENE_ROWS) * 80;
                    pPoly->u1 = ((j * 16) & 0x3F) + 16;
                    pPoly->v1 = (j >> 2) * 16 + (i - DISTORTION_SCENE_ROWS) * 80;
                    pPoly->u2 = (j * 16) & 0x3F;
                    pPoly->v2 = (j >> 2) * 16 + ((i - DISTORTION_SCENE_ROWS) * 80 + 16);
                    pPoly->u3 = ((j * 16) & 0x3F) + 16;
                    pPoly->v3 = (j >> 2) * 16 + ((i - DISTORTION_SCENE_ROWS) * 80 + 16);
                    pPoly->tpage = GetTPage(2, 0, DISTORTION_STRIP_VRAM_X, 0);
                    *pPoly2 = *pPoly;
                } else {
                    pPoly->u0 = (j * 16) & 0x3F;
                    pPoly->v0 = i * 16;
                    pPoly->u1 = ((j * 16) & 0x3F) + 16;
                    pPoly->v1 = i * 16;
                    pPoly->u2 = (j * 16) & 0x3F;
                    pPoly->v2 = i * 16 + 16;
                    pPoly->u3 = ((j * 16) & 0x3F) + 16;
                    pPoly->v3 = i * 16 + 16;
                    pPoly->tpage = GetTPage(2, 0, (j * 16) & 0xFFC0, 0);
                    *pPoly2 = *pPoly;
                    pPoly2->tpage = GetTPage(2, 0, (j * 16) & 0xFFC0, 0x100);
                }
            }
            offset += DISTORTION_GRID_ROWS;
        }

        rect.x = 0;
        rect.y = 0x20;
        rect.w = SCREEN_WIDTH;
        rect.h = 0xC0;
        SetDrawMove(g_FieldEffects.distortion.moveBuffer0, &rect, 0, 0);
        rect.y = 0x120;
        SetDrawMove(g_FieldEffects.distortion.moveBuffer1, &rect, 0, 0x100);
        rect.w = 0x40;
        rect.h = 0x10;
        for (i = 0; i < DISTORTION_STRIP_COUNT; i++) {
            rect.x = g_FieldDistortionStripPositions[i * 2];
            rect.y = g_FieldDistortionStripPositions[i * 2 + 1];
            SetDrawMove(&g_FieldEffects.distortion.moveBuffer0[i + 1], &rect, DISTORTION_STRIP_VRAM_X, i * 16);
            rect.y = g_FieldDistortionStripPositions[i * 2 + 1] + 0x100;
            SetDrawMove(&g_FieldEffects.distortion.moveBuffer1[i + 1], &rect, DISTORTION_STRIP_VRAM_X, i * 16);
        }
    }

    if (isResume == 0) {
        FieldDistortionSetTarget(FieldScriptVMGetArgument(1), FieldScriptVMGetArgument(3),
                                 FieldScriptVMGetArgument(5), FieldScriptVMGetArgument(7),
                                 FieldScriptVMGetArgument(9), FieldScriptVMGetArgument(11),
                                 FieldScriptVMGetArgument(13));
    }

    g_FieldEffects.distortion.isStopping = 0;
}

void FieldDistortionSetTarget(int t1, int t2, int t3, int t4, int t5, int t6, int duration) {
    if (duration == 0)
        duration = 1;
    
    g_FieldEffects.distortion.duration = duration;
    g_FieldEffects.distortion.amplitudeXDelta = (t1 * 0x10000 - g_FieldEffects.distortion.amplitudeX) / duration;
    g_FieldEffects.distortion.amplitudeYDelta = (t2 * 0x10000 - g_FieldEffects.distortion.amplitudeY) / duration;
    g_FieldEffects.distortion.columnPhaseStepDelta = (t3 * 0x10000 - g_FieldEffects.distortion.columnPhaseStep) / duration;
    g_FieldEffects.distortion.rowPhaseStepDelta = (t4 * 0x10000 - g_FieldEffects.distortion.rowPhaseStep) / duration;
    g_FieldEffects.distortion.columnPhaseSpeedDelta = (t5 * 0x10000 - g_FieldEffects.distortion.columnPhaseSpeed) / duration;
    g_FieldEffects.distortion.rowPhaseSpeedDelta = (t6 * 0x10000 - g_FieldEffects.distortion.rowPhaseSpeed) / duration;
}

void FieldDistortionDraw(void) {
    s32 angle1;
    s32 angle2;
    s32 angle3;
    s32 angle4;
    s32 phase1;
    s32 phase2;
    s32 offsetX;
    s32 offsetY;
    s32 row;
    s32 col;
    POLY_FT4* pPrim;

    if (g_FieldEffects.distortion.isActive == 0) {
        return;
    }

    if (g_FieldEffects.distortion.isStopping == 0) {
        if (g_FieldEffects.distortion.duration > 0) {
advance:
            g_FieldEffects.distortion.amplitudeX += g_FieldEffects.distortion.amplitudeXDelta;
            g_FieldEffects.distortion.amplitudeY += g_FieldEffects.distortion.amplitudeYDelta;
            g_FieldEffects.distortion.columnPhaseStep += g_FieldEffects.distortion.columnPhaseStepDelta;
            g_FieldEffects.distortion.rowPhaseStep += g_FieldEffects.distortion.rowPhaseStepDelta;
            g_FieldEffects.distortion.columnPhaseSpeed += g_FieldEffects.distortion.columnPhaseSpeedDelta;
            g_FieldEffects.distortion.rowPhaseSpeed += g_FieldEffects.distortion.rowPhaseSpeedDelta;
            g_FieldEffects.distortion.duration--;
        }
    } else if (g_FieldEffects.distortion.duration > 0) {
        goto advance;
    } else {
        g_FieldEffects.distortion.rowPhaseSpeed = 0;
        g_FieldEffects.distortion.columnPhaseSpeed = 0;
        g_FieldEffects.distortion.rowPhaseStep = 0;
        g_FieldEffects.distortion.columnPhaseStep = 0;
        g_FieldEffects.distortion.amplitudeY = 0;
        g_FieldEffects.distortion.amplitudeX = 0;
        g_FieldEffects.distortion.isActive = 0;
    }

    g_FieldEffects.distortion.columnPhase += (s16)(g_FieldEffects.distortion.columnPhaseSpeed >> 16);
    g_FieldEffects.distortion.rowPhase += (s16)(g_FieldEffects.distortion.rowPhaseSpeed >> 16);
    angle1 = (s16)(g_FieldEffects.distortion.amplitudeX >> 16);
    angle2 = (s16)(g_FieldEffects.distortion.amplitudeY >> 16);
    angle3 = (s16)(g_FieldEffects.distortion.columnPhaseStep >> 16);
    angle4 = (s16)(g_FieldEffects.distortion.rowPhaseStep >> 16);
    phase1 = g_FieldEffects.distortion.rowPhase + angle4 * 11;

    // The bottom three rows are queued before the first move packet, the other fourteen after it.
    for (row = DISTORTION_SCENE_ROWS; row < DISTORTION_ROWS; row++) {
        offsetY = (rsin(phase1) * angle2) >> 12;
        phase1 += angle4;
        phase2 = g_FieldEffects.distortion.columnPhase;
        for (col = 0; col < DISTORTION_GRID_ROWS; col++) {
            offsetX = (rsin(phase2) * angle1) >> 12;
            phase2 += angle3;
            pPrim = &DISTORTION_PRIM(row, col);
            if (col != 0) {
                DISTORTION_PRIM(row, col).x0 = DISTORTION_PRIM(row, col).x2 =
                    DISTORTION_PRIM(row, col - 1).x1 = DISTORTION_PRIM(row, col - 1).x3 =
                    (col << 4) + offsetX;
                if (col == DISTORTION_GRID_ROWS - 1) {
                    DISTORTION_PRIM(row, col).x1 = DISTORTION_PRIM(row, col).x3 = offsetX + SCREEN_WIDTH;
                }
            } else {
                DISTORTION_PRIM(row, col).x0 = DISTORTION_PRIM(row, col).x2 = 0;
            }
            DISTORTION_PRIM(row, col).y0 = DISTORTION_PRIM(row, col).y1 =
                DISTORTION_PRIM(row - 1, col).y2 = DISTORTION_PRIM(row - 1, col).y3 =
                (row << 4) + offsetY - 0x30;
            if (row == DISTORTION_ROWS - 1) {
                DISTORTION_PRIM(row, col).y2 = DISTORTION_PRIM(row, col).y3 = 0xE0;
            }
            addPrim(&g_FieldCurRenderContext->ot1[1], pPrim);
        }
    }

    addPrim(&g_FieldCurRenderContext->ot1[1], DISTORTION_MOVE_BUFFER());

    phase1 = g_FieldEffects.distortion.rowPhase;
    for (row = 0; row < DISTORTION_SCENE_ROWS; row++) {
        offsetY = (rsin(phase1) * angle2) >> 12;
        phase1 += angle4;
        phase2 = g_FieldEffects.distortion.columnPhase;
        for (col = 0; col < DISTORTION_GRID_ROWS; col++) {
            offsetX = (rsin(phase2) * angle1) >> 12;
            phase2 += angle3;
            pPrim = &DISTORTION_PRIM(row, col);
            if (row != 0) {
                if (row == DISTORTION_SCENE_ROWS - 1) {
                    DISTORTION_PRIM(row - 1, col).y2 = DISTORTION_PRIM(row - 1, col).y3 =
                        DISTORTION_PRIM(row, col).y0 = DISTORTION_PRIM(row, col).y1 =
                        offsetY + 0xF0;
                    offsetY = (rsin(phase1) * angle2) >> 12;
                    DISTORTION_PRIM(row, col).y2 = DISTORTION_PRIM(row, col).y3 = offsetY + 0xF0;
                } else {
                    DISTORTION_PRIM(row, col).y0 = DISTORTION_PRIM(row, col).y1 =
                        DISTORTION_PRIM(row - 1, col).y2 = DISTORTION_PRIM(row - 1, col).y3 =
                        (row << 4) + (s16)(offsetY + 0x20);
                }
            } else {
                DISTORTION_PRIM(row, col).y0 = DISTORTION_PRIM(row, col).y1 = 0x20;
            }
            if (col != 0) {
                DISTORTION_PRIM(row, col).x0 = DISTORTION_PRIM(row, col).x2 =
                    DISTORTION_PRIM(row, col - 1).x1 = DISTORTION_PRIM(row, col - 1).x3 =
                    (col << 4) + offsetX;
                if (col == DISTORTION_GRID_ROWS - 1) {
                    DISTORTION_PRIM(row, col).x1 = DISTORTION_PRIM(row, col).x3 = SCREEN_WIDTH;
                }
            } else {
                DISTORTION_PRIM(row, col).x0 = DISTORTION_PRIM(row, col).x2 = 0;
            }
            addPrim(&g_FieldCurRenderContext->ot1[1], pPrim);
        }
    }

    for (row = 0; row < DISTORTION_STRIP_COUNT; row++) {
        addPrim(&g_FieldCurRenderContext->ot1[1], &DISTORTION_MOVE_BUFFER()[row + 1]);
    }

    addPrim(&g_FieldCurRenderContext->ot1[1], &g_FieldDistortionDrawMode[g_FieldCurRenderContextIndex]);
}

