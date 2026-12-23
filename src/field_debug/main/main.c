#include "common.h"

#include "field/main.h"
#include "field/actor.h"
#include "field/world.h"
#include "field/state.h"
#include "field/particles.h"
#include "field_debug/field_debug.h"
#include "system/font.h"
#include "psyq/libetc.h"
#include "system/controller.h"

extern int g_FieldMouseState[];

extern int func_80281B90(u_long* ot);
extern void func_802814D4(u_long* ot, FieldDebugBoxEdge* pEdge, MATRIX* pMatrix, int renderContext);

void func_802811EC(void) {
    D_80285980 = 0;
    D_8028597C = 0;
}

void func_80281204(int formation) {
    D_8028598C = 1;
    D_80285990 = 60;
    D_80285998 = formation;
    D_80285B28[formation]++;
    D_80285994++;
}

void func_8028125C(void) {
    int i;

    D_802859A4 = 0;
    D_8028598C = 0;
    D_80285990 = 30;
    D_80285994 = 0;
    for (i = 0; i < FIELD_DEBUG_FORMATION_COUNT; i++) {
        D_80285B28[i] = 0;
    }
}

void func_802812A4(void) {
    int i;

    for (i = 0; i < 16; i++) {
        setVector(&D_80285B48[i].rotation, 0, 0, 0);
        setVector(&D_80285B48[i].position, 0, 0, 0);
        SetLineG2(&D_80285B48[i].lines[0]);
        setRGB0(&D_80285B48[i].lines[0], 0x80, 0x80, 0x80);
        setRGB1(&D_80285B48[i].lines[0], 0xFF, 0xFF, 0xFF);
        D_80285B48[i].lines[1] = D_80285B48[i].lines[0];
    }
    setRGB0(&D_80285B48[1].lines[0], 0x80, 0, 0);
    setRGB1(&D_80285B48[1].lines[0], 0xFF, 0, 0);
    setRGB0(&D_80285B48[1].lines[1], 0x80, 0, 0);
    setRGB1(&D_80285B48[1].lines[1], 0xFF, 0, 0);
}

void func_80281400(void) {
    D_80285988 = 0;
    if (func_80281B90(&g_FieldCurRenderContext->ot1[1])) {
        FontDrawLetters(&g_FieldCurRenderContext->ot1[1]);
    }
    D_802859A4 = 0;
}

void func_80281450(void) {
    int i;

    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD && D_80285988 != 0) {
        for (i = 0; i < FIELD_DEBUG_BOX_EDGE_COUNT; i++) {
            func_802814D4(g_FieldCurRenderContext->ot1, &D_80285B48[i], &D_80285B48[i].matrix,
                g_FieldCurRenderContextIndex);
        }
    }
}

void func_802814D4(u_long* ot, FieldDebugBoxEdge* pEdge, MATRIX* pMatrix, int renderContext) {
    SVECTOR thirdPoint;
    long p;
    long flag;
    long otz;
    LINE_G2* pLine;

    pLine = &pEdge->lines[renderContext];
    PushMatrix();
    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    RotTransPers3(&pEdge->points[0], &pEdge->points[1], &thirdPoint, (long*)&pLine->x0,
        (long*)&pLine->x1, &p, &flag, &otz);
    addPrim(&ot[1], pLine);
    PopMatrix();
}

void func_802815B0(void) {
    long flag;
    int i;

    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        for (i = 0; i < 16; i++) {
            RotMatrix(&D_80285B48[i].rotation, &D_80285B48[i].matrix);
            PushMatrix();
            MulMatrix2(&g_Scene.worldToScreenMatrix, &D_80285B48[i].matrix);
            PopMatrix();
            RotTrans(&D_80285B48[i].position, (VECTOR*)D_80285B48[i].matrix.t, &flag);
        }
    }
}

void func_80281678(ActorData* pActor) {
    int i;

    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        for (i = 0; i < FIELD_DEBUG_BOX_EDGE_COUNT; i++) {
            D_80285B48[i].position.vx = pActor->position.vx >> 16;
            D_80285B48[i].position.vy = pActor->position.vy >> 16;
            D_80285B48[i].position.vz = pActor->position.vz >> 16;
            D_80285B48[i].points[0].vy = 0;
            D_80285B48[i].points[1].vy = 0;
        }
        D_80285B48[0].points[0].vx = -pActor->width;
        D_80285B48[0].points[0].vz = -pActor->zWidth;
        D_80285B48[0].points[1].vx = pActor->width;
        D_80285B48[0].points[1].vz = -pActor->zWidth;
        D_80285B48[1].points[0].vx = pActor->width;
        D_80285B48[1].points[0].vz = -pActor->zWidth;
        D_80285B48[1].points[1].vx = pActor->width;
        D_80285B48[1].points[1].vz = pActor->zWidth;
        D_80285B48[2].points[0].vx = pActor->width;
        D_80285B48[2].points[0].vz = pActor->zWidth;
        D_80285B48[2].points[1].vx = -pActor->width;
        D_80285B48[2].points[1].vz = pActor->zWidth;
        D_80285B48[3].points[0].vx = -pActor->width;
        D_80285B48[3].points[0].vz = pActor->zWidth;
        D_80285B48[3].points[1].vx = -pActor->width;
        D_80285B48[3].points[1].vz = -pActor->zWidth;
        D_80285B48[4].points[0].vx = -pActor->width;
        D_80285B48[4].points[0].vz = -pActor->zWidth;
        D_80285B48[4].points[1].vx = pActor->width;
        D_80285B48[4].points[1].vz = -pActor->zWidth;
        D_80285B48[4].points[0].vy = -pActor->height;
        D_80285B48[4].points[1].vy = -pActor->height;
        D_80285B48[5].points[0].vx = pActor->width;
        D_80285B48[5].points[0].vz = -pActor->zWidth;
        D_80285B48[5].points[1].vx = pActor->width;
        D_80285B48[5].points[1].vz = pActor->zWidth;
        D_80285B48[5].points[0].vy = -pActor->height;
        D_80285B48[5].points[1].vy = -pActor->height;
        D_80285B48[6].points[0].vx = pActor->width;
        D_80285B48[6].points[0].vz = pActor->zWidth;
        D_80285B48[6].points[1].vx = -pActor->width;
        D_80285B48[6].points[1].vz = pActor->zWidth;
        D_80285B48[6].points[0].vy = -pActor->height;
        D_80285B48[6].points[1].vy = -pActor->height;
        D_80285B48[7].points[0].vx = -pActor->width;
        D_80285B48[7].points[0].vz = pActor->zWidth;
        D_80285B48[7].points[1].vx = -pActor->width;
        D_80285B48[7].points[1].vz = -pActor->zWidth;
        D_80285B48[7].points[0].vy = -pActor->height;
        D_80285B48[7].points[1].vy = -pActor->height;
    }
}

void func_80281994(RECT* pRect) {
    if (g_FieldSystemMode != SYSTEM_MODE_CD_ROM) {
        FontPrintfThunk("REC %07d %07d %07d %07d\n", pRect->x, pRect->y, pRect->w, pRect->h);
    }
}

void func_802819DC(MATRIX* pMatrix) {
    if (g_FieldSystemMode != SYSTEM_MODE_CD_ROM) {
        FontPrintfThunk("MTX %06d %06d %06d %06d\n", pMatrix->m[0][0], pMatrix->m[0][1],
            pMatrix->m[0][2], pMatrix->t[0]);
        FontPrintfThunk("    %06d %06d %06d %06d\n", pMatrix->m[1][0], pMatrix->m[1][1],
            pMatrix->m[1][2], pMatrix->t[1]);
        FontPrintfThunk("    %06d %06d %06d %06d\n", pMatrix->m[2][0], pMatrix->m[2][1],
            pMatrix->m[2][2], pMatrix->t[2]);
    }
}

void func_80281A78(VECTOR* pVector) {
    if (g_FieldSystemMode != SYSTEM_MODE_CD_ROM) {
        FontPrintfThunk("VEC  %d %d %d\n", pVector->vx, pVector->vy, pVector->vz);
    }
}

void func_80281ABC(SVECTOR* pVector) {
    if (g_FieldSystemMode != SYSTEM_MODE_CD_ROM) {
        FontPrintfThunk("SVEC %d %d %d\n", pVector->vx, pVector->vy, pVector->vz);
    }
}

void func_80281B00(char* pName) {
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        D_802859AC[D_802859A4].time = Vsync(1) - g_FieldProfileStartTime;
        D_802859AC[D_802859A4].pName = pName;
        D_802859A4++;
        g_FieldProfileStartTime = Vsync(1);
    }
}

INCLUDE_ASM("asm/field_debug/nonmatchings/main/main", func_80281B90);

INCLUDE_ASM("asm/field_debug/nonmatchings/main/main", func_802835E0);

void func_80284354(int item, int selected, int editing) {
    if (selected == item && editing == 1) {
        FontPrintfThunk(">");
    } else {
        FontPrintfThunk(" ");
    }
}

int func_8028439C(int item, int selected, int* pIsSelected) {
    if (selected == item) {
        FontSetColor(0, 0xFF, 0xFF);
        FontPrintfThunk(">");
        *pIsSelected = 1;
    } else {
        FontSetColor(0x40, 0x40, 0x40);
        FontPrintfThunk(" ");
        *pIsSelected = 0;
    }
    item++;
    return item;
}

int func_80284424(int value, int min, int max) {
    int step;

    step = 1;
    if (g_FieldP2ButtonsHeld & CTRL_BTN_L1) {
        step = 10;
    }
    if (g_FieldP2ButtonsHeld & CTRL_BTN_L2) {
        step = 100;
    }
    if (g_FieldP2ButtonsHeld & CTRL_BTN_R2) {
        step = 1000;
    }
    if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_SQUARE) {
        value -= step;
        if (value < min) {
            value = min;
        }
    }
    if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_CIRCLE) {
        value += step;
        if (value > max) {
            value = max;
        }
    }
    return value;
}

void func_802844BC(SVECTOR* pVector, int axis, int value) {
    switch (axis) {
    case 0:
        pVector->vx = value;
        break;
    case 1:
        pVector->vy = value;
        break;
    case 2:
        pVector->vz = value;
        break;
    }
}

int func_80284510(SVECTOR* pVector, int axis) {
    switch (axis) {
    case 0:
        return pVector->vx;
    case 1:
        return pVector->vy;
    case 2:
        return pVector->vz;
    }
    return 0;
}

void func_8028456C(CVECTOR* pColor, int channel, int value) {
    switch (channel) {
    case 0:
        pColor->r = value;
        break;
    case 1:
        pColor->g = value;
        break;
    case 2:
        pColor->b = value;
        break;
    }
}

int func_802845C0(CVECTOR* pColor, int channel) {
    switch (channel) {
    case 0:
        return pColor->r;
    case 1:
        return pColor->g;
    case 2:
        return pColor->b;
    }
    return 0;
}

void func_8028461C(ParticleColorDelta* pColor, int channel, int value) {
    switch (channel) {
    case 0:
        pColor->r = value;
        break;
    case 1:
        pColor->g = value;
        break;
    case 2:
        pColor->b = value;
        break;
    }
}

int func_80284670(ParticleColorDelta* pColor, int channel) {
    switch (channel) {
    case 0:
        return pColor->r;
    case 1:
        return pColor->g;
    case 2:
        return pColor->b;
    }
    return 0;
}

void func_802846CC(int axis, int field) {
    s32 flags;
    int value;

    switch (field) {
    case 0:
        g_FieldParticleBankIndex = func_80284424(g_FieldParticleBankIndex, 0, NUM_PARTICLE_BANKS - 1);
        break;
    case 1:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].max = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].max, 0, 0xFF);
        break;
    case 2:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].swait = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].swait, 0, 0x7FFF);
        break;
    case 3:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].ewait = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].ewait, 1, 0x7FFF);
        break;
    case 4:
        func_802844BC(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pos, axis,
            func_80284424(func_80284510(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pos, axis), -0x8000, 0x7FFF));
        break;
    case 5:
        func_802844BC(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].epos, axis,
            func_80284424(func_80284510(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].epos, axis), -0x8000, 0x7FFF));
        break;
    case 6:
        if (axis == 0) {
            g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].speed = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].speed, -0x8000, 0x7FFF);
        } else {
            g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].speedMultiplier = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].speedMultiplier, 1, 0x7FFF);
        }
        break;
    case 7:
        func_802844BC(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].gravity, axis,
            func_80284424(func_80284510(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].gravity, axis), -0x8000, 0x7FFF));
        break;
    case 8:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].srange = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].srange, 0, 0xFFFF);
        break;
    case 9:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].erange = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].erange, 0, 0xFFFF);
        break;
    case 10:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pswait = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pswait, 1, 0x7FFF);
        break;
    case 11:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pewait = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pewait, 1, 0x7FFF);
        break;
    case 12:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].shape = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].shape, 0, 0x7FFF);
        break;
    case 13:
        func_802844BC(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scale, axis,
            func_80284424(func_80284510(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scale, axis), -0x8000, 0x7FFF));
        break;
    case 14:
        func_802844BC(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scaleDelta, axis,
            func_80284424(func_80284510(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scaleDelta, axis), -0x8000, 0x7FFF));
        break;
    case 15:
        func_8028456C(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].color, axis,
            func_80284424(func_802845C0(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].color, axis), 0, 0xFF));
        break;
    case 16:
        func_8028461C(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].colorDelta, axis,
            func_80284424(func_80284670(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].colorDelta, axis), -0x80, 0x7F));
        break;
    case 17:
        flags = (s16)g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags;
        value = flags & 1;
        flags &= 0xFFFE;
        flags |= func_80284424(value, 0, 1);
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags = flags;
        break;
    case 18:
        flags = (s16)g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags;
        value = (flags >> 1) & 3;
        flags &= 0xFFF9;
        flags |= func_80284424(value, 0, 3) << 1;
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags = flags;
        break;
    case 19:
        flags = (s16)g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags;
        value = (flags >> 8) & 3;
        flags &= 0xFCFF;
        flags |= func_80284424(value, 0, 3) << 8;
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags = flags;
        break;
    case 20:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].rotAngle = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].rotAngle, 0, 0xFFF);
        break;
    case 21:
        flags = (s16)g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags;
        value = (flags >> 6) & 3;
        flags &= 0xFF3F;
        flags |= func_80284424(value, 0, 2) << 6;
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags = flags;
        break;
    case 22:
    case 23:
    case 24:
    case 25:
    case 26:
    case 27:
    case 28:
    case 29:
        if (axis == 0) {
            g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].directions[field - 22].x = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].directions[field - 22].x, -0x8000, 0x7FFF);
        } else {
            g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].directions[field - 22].z = func_80284424(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].directions[field - 22].z, -0x8000, 0x7FFF);
        }
        break;
    }
}

void func_80284EA4(void) {
    if ((g_FieldP1ButtonsHeld & CTRL_BTN_L2) && (g_FieldP1ButtonsHeld & CTRL_BTN_CROSS)) {
        if (g_FieldMouseState[2] == 4) {
            g_FieldWalkOverrideActive = 1;
            g_FieldWalkOverrideY += g_FieldMouseState[4];
        } else if (g_FieldMouseState[2] == 8) {
            s32 dip;

            g_CamInterpolation.atStepDistance = 1;
            g_CamInterpolation.eyeStepDistance = 1;
            dip = g_Scene.sceneDIP;
            dip += (u32)(g_FieldMouseState[4] << 4) >> 5;
            g_Scene.sceneDIP = dip;
        } else {
            g_CamInterpolation.atStepDistance = 1;
            g_CamInterpolation.eyeStepDistance = 1;
            g_Scene.sceneScale += g_FieldMouseState[4] << 4;
            g_Scene.sceneAngleCurrent += g_FieldMouseState[3] << 18;
            g_Scene.sceneAngle.vy = g_Scene.sceneAngleCurrent >> 16;
        }
    }
}

int func_80284FB4(u32* pData, s16 mode, s16 x, s16 y, s16 clutMode, s16 clutX, s16 clutY) {
    RECT rect;
    u8* p;
    int count;
    int i;
    u32 tag;

    count = pData[0];
    p = (u8*)pData + (count * 4 + 4);
    for (i = 0; i < count; i++) {
        tag = *(u32*)p;
        p += 4;
        if (tag == 0x1100) {
            switch (mode) {
                case 1:
                    rect.x = x + ((u16*)p)[2];
                    rect.y = y + ((u16*)p)[3];
                    break;
                case 2:
                    rect.x = x + ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = y + ((u16*)p)[1] + ((u16*)p)[3];
                    break;
                default:
                    rect.x = ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = ((u16*)p)[1] + ((u16*)p)[3];
                    break;
            }
            p += 8;
            rect.w = *(u16*)p;
            p += 2;
            rect.h = *(u16*)p;
            p += 2;
            LoadImage(&rect, (u_long*)p);
            p += rect.w * rect.h * 2;
        } else if (tag == 0x1101) {
            switch (clutMode) {
                case 1:
                    rect.x = clutX + ((u16*)p)[2];
                    rect.y = clutY + ((u16*)p)[3];
                    break;
                case 2:
                    rect.x = clutX + ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = clutY + ((u16*)p)[1] + ((u16*)p)[3];
                    break;
                default:
                    rect.x = ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = ((u16*)p)[1] + ((u16*)p)[3];
                    break;
            }
            p += 8;
            rect.w = *(u16*)p;
            p += 2;
            rect.h = *(u16*)p;
            p += 2;
            LoadImage(&rect, (u_long*)p);
            p += rect.w * rect.h * 2;
        } else {
            return 1;
        }
    }
    return 0;
}

INCLUDE_ASM("asm/field_debug/nonmatchings/main/main", func_802851B0);
