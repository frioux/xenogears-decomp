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
#include "system/memory.h"
#include "system/sound.h"
#include "system/model.h"
#include "main/game.h"
#include "field/script_vm.h"
#include "field/effects.h"
#include "field/camera.h"

// Fields of the particle bank page, in the order it lists them
#define FIELD_DEBUG_PARTICLE_FIELD_BANK 0
#define FIELD_DEBUG_PARTICLE_FIELD_MAX 1
#define FIELD_DEBUG_PARTICLE_FIELD_SWAIT 2
#define FIELD_DEBUG_PARTICLE_FIELD_EWAIT 3
#define FIELD_DEBUG_PARTICLE_FIELD_SPOS 4
#define FIELD_DEBUG_PARTICLE_FIELD_EPOS 5
#define FIELD_DEBUG_PARTICLE_FIELD_SPEED 6
#define FIELD_DEBUG_PARTICLE_FIELD_GRAVITY 7
#define FIELD_DEBUG_PARTICLE_FIELD_SRANGE 8
#define FIELD_DEBUG_PARTICLE_FIELD_ERANGE 9
#define FIELD_DEBUG_PARTICLE_FIELD_PSWAIT 10
#define FIELD_DEBUG_PARTICLE_FIELD_PEWAIT 11
#define FIELD_DEBUG_PARTICLE_FIELD_SHAPE 12
#define FIELD_DEBUG_PARTICLE_FIELD_COLOR 15
#define FIELD_DEBUG_PARTICLE_FIELD_COLOR_DELTA 16
#define FIELD_DEBUG_PARTICLE_FIELD_RANDROT 17
#define FIELD_DEBUG_PARTICLE_FIELD_SORT 18
#define FIELD_DEBUG_PARTICLE_FIELD_COLOR_MODE 19
#define FIELD_DEBUG_PARTICLE_FIELD_ROTANGLE 20
#define FIELD_DEBUG_PARTICLE_FIELD_RANGE_MODE 21
// The two whose value has two components, not three
#define FIELD_DEBUG_PARTICLE_FIELD_SCALE 13
#define FIELD_DEBUG_PARTICLE_FIELD_SCALE_DELTA 14

// Frames the encounter notice stays on the encounter page
#define FIELD_DEBUG_ENCOUNTER_NOTICE_FRAMES 60

// Lines the cursor moves over on the RGB calc and fog pages
#define FIELD_DEBUG_RGB_ITEM_COUNT 4
#define FIELD_DEBUG_FOG_ITEM_COUNT 8

// The block tags of an image list: pixels and a colour table
#define FIELD_DEBUG_IMAGE_TAG 0x1100
#define FIELD_DEBUG_CLUT_TAG 0x1101

// Sound bank ids, by the names the field debugger prints for them
#define FIELD_DEBUG_SOUND_BANK_MAIN_SE 0
#define FIELD_DEBUG_SOUND_BANK_BAT_SE 1
#define FIELD_DEBUG_SOUND_BANK_GEAR_SE 2
#define FIELD_DEBUG_SOUND_BANK_AMBI 3
#define FIELD_DEBUG_SOUND_BANK_AMBI2 4
#define FIELD_DEBUG_SOUND_BANK_AMBI3 5
#define FIELD_DEBUG_SOUND_BANK_AMBI4 6
#define FIELD_DEBUG_SOUND_BANK_MOVIE14 7
#define FIELD_DEBUG_SOUND_BANK_MINATO 32
#define FIELD_DEBUG_SOUND_BANK_LAHAN 33
#define FIELD_DEBUG_SOUND_BANK_JYUKAI 34
#define FIELD_DEBUG_SOUND_BANK_SHITAN 35
#define FIELD_DEBUG_SOUND_BANK_MUSI 36
#define FIELD_DEBUG_SOUND_BANK_CHURCH 37
#define FIELD_DEBUG_SOUND_BANK_BATTLE2 38
#define FIELD_DEBUG_SOUND_BANK_CHUCHU 39
#define FIELD_DEBUG_SOUND_BANK_OVER 40
#define FIELD_DEBUG_SOUND_BANK_ORGEL 41
#define FIELD_DEBUG_SOUND_BANK_BATTLE3 42
#define FIELD_DEBUG_SOUND_BANK_AJITO 43
#define FIELD_DEBUG_SOUND_BANK_EMERADA 44
#define FIELD_DEBUG_SOUND_BANK_ELLIE 45
#define FIELD_DEBUG_SOUND_BANK_WORLD 46
#define FIELD_DEBUG_SOUND_BANK_SAD 47
#define FIELD_DEBUG_SOUND_BANK_AVE 48
#define FIELD_DEBUG_SOUND_BANK_ELLIE2 49
#define FIELD_DEBUG_SOUND_BANK_BALTO 50
#define FIELD_DEBUG_SOUND_BANK_DAJIL 51
#define FIELD_DEBUG_SOUND_BANK_MARIA1 52
#define FIELD_DEBUG_SOUND_BANK_MARIA2 53
#define FIELD_DEBUG_SOUND_BANK_HESHU 54
#define FIELD_DEBUG_SOUND_BANK_KAISOU 55
#define FIELD_DEBUG_SOUND_BANK_PINCH 56
#define FIELD_DEBUG_SOUND_BANK_PORGAN 57
#define FIELD_DEBUG_SOUND_BANK_BABEL 58
#define FIELD_DEBUG_SOUND_BANK_SOLACHU 59
#define FIELD_DEBUG_SOUND_BANK_SHINNYU 60
#define FIELD_DEBUG_SOUND_BANK_INBOU 61
#define FIELD_DEBUG_SOUND_BANK_IDO 62
#define FIELD_DEBUG_SOUND_BANK_TAKEOFF 63
#define FIELD_DEBUG_SOUND_BANK_GLAERF 64
#define FIELD_DEBUG_SOUND_BANK_LAST 65
#define FIELD_DEBUG_SOUND_BANK_SHEBAT 66
#define FIELD_DEBUG_SOUND_BANK_DUNGEON 67
#define FIELD_DEBUG_SOUND_BANK_LASTBAT 68
#define FIELD_DEBUG_SOUND_BANK_SOLARIS 69
#define FIELD_DEBUG_SOUND_BANK_VOMARIA 181
#define FIELD_DEBUG_SOUND_BANK_MELMV 182
#define FIELD_DEBUG_SOUND_BANK_YUGUMV 183
#define FIELD_DEBUG_SOUND_BANK_ZOHARUMV 184
#define FIELD_DEBUG_SOUND_BANK_VOMAGIC5 185
#define FIELD_DEBUG_SOUND_BANK_VOMAGIC4 186
#define FIELD_DEBUG_SOUND_BANK_VOMAGIC3 187
#define FIELD_DEBUG_SOUND_BANK_VOIVENT3 188
#define FIELD_DEBUG_SOUND_BANK_VOIVENT2 189
#define FIELD_DEBUG_SOUND_BANK_VOBOSSM 190
#define FIELD_DEBUG_SOUND_BANK_VOBOSSL 191
#define FIELD_DEBUG_SOUND_BANK_VOCHU6 192
#define FIELD_DEBUG_SOUND_BANK_VOMAGIC2 193
#define FIELD_DEBUG_SOUND_BANK_VOMAGIC1 194
#define FIELD_DEBUG_SOUND_BANK_MOVIE15 195
#define FIELD_DEBUG_SOUND_BANK_MOVIE16 196
#define FIELD_DEBUG_SOUND_BANK_MOVIE18 197
#define FIELD_DEBUG_SOUND_BANK_VOIVENT 198
#define FIELD_DEBUG_SOUND_BANK_DAMAGE 199
#define FIELD_DEBUG_SOUND_BANK_VOFEI 200
#define FIELD_DEBUG_SOUND_BANK_VOFEI1 201
#define FIELD_DEBUG_SOUND_BANK_VOFEI2 202
#define FIELD_DEBUG_SOUND_BANK_VOFEI3 203
#define FIELD_DEBUG_SOUND_BANK_VOFEI4 204
#define FIELD_DEBUG_SOUND_BANK_VOFEI5 205
#define FIELD_DEBUG_SOUND_BANK_VOFEI6 206
#define FIELD_DEBUG_SOUND_BANK_VOELLIE 207
#define FIELD_DEBUG_SOUND_BANK_VOELLIE1 208
#define FIELD_DEBUG_SOUND_BANK_VOELLIE2 209
#define FIELD_DEBUG_SOUND_BANK_VOELLIE3 210
#define FIELD_DEBUG_SOUND_BANK_VOELLIE4 211
#define FIELD_DEBUG_SOUND_BANK_VOELLIE5 212
#define FIELD_DEBUG_SOUND_BANK_VOELLIE6 213
#define FIELD_DEBUG_SOUND_BANK_VOELLIE7 214
#define FIELD_DEBUG_SOUND_BANK_VOELLIE8 215
#define FIELD_DEBUG_SOUND_BANK_VOSHITA 216
#define FIELD_DEBUG_SOUND_BANK_VOSHITA1 217
#define FIELD_DEBUG_SOUND_BANK_VOSHITA2 218
#define FIELD_DEBUG_SOUND_BANK_VOSHITA3 219
#define FIELD_DEBUG_SOUND_BANK_VOSHITA4 220
#define FIELD_DEBUG_SOUND_BANK_VOSHITA5 221
#define FIELD_DEBUG_SOUND_BANK_VOSHITA6 222
#define FIELD_DEBUG_SOUND_BANK_VOBALUTO 223
#define FIELD_DEBUG_SOUND_BANK_VOBALU1 224
#define FIELD_DEBUG_SOUND_BANK_VOBALU2 225
#define FIELD_DEBUG_SOUND_BANK_VOBALU3 226
#define FIELD_DEBUG_SOUND_BANK_VOBALU4 227
#define FIELD_DEBUG_SOUND_BANK_VOBALU5 228
#define FIELD_DEBUG_SOUND_BANK_VOBALU6 229
#define FIELD_DEBUG_SOUND_BANK_VOBALU7 230
#define FIELD_DEBUG_SOUND_BANK_VORICO 231
#define FIELD_DEBUG_SOUND_BANK_VORICO1 232
#define FIELD_DEBUG_SOUND_BANK_VORICO2 233
#define FIELD_DEBUG_SOUND_BANK_VORICO3 234
#define FIELD_DEBUG_SOUND_BANK_VORICO4 235
#define FIELD_DEBUG_SOUND_BANK_VORICO5 236
#define FIELD_DEBUG_SOUND_BANK_VOBILLY 237
#define FIELD_DEBUG_SOUND_BANK_VOBILLY1 238
#define FIELD_DEBUG_SOUND_BANK_VOBILLY2 239
#define FIELD_DEBUG_SOUND_BANK_VOBILLY3 240
#define FIELD_DEBUG_SOUND_BANK_VOBILLY4 241
#define FIELD_DEBUG_SOUND_BANK_VOBILLY5 242
#define FIELD_DEBUG_SOUND_BANK_VOEME 243
#define FIELD_DEBUG_SOUND_BANK_VOEME1 244
#define FIELD_DEBUG_SOUND_BANK_VOEME2 245
#define FIELD_DEBUG_SOUND_BANK_VOEME3 246
#define FIELD_DEBUG_SOUND_BANK_VOEME4 247
#define FIELD_DEBUG_SOUND_BANK_VOEME5 248
#define FIELD_DEBUG_SOUND_BANK_VOCHU 249
#define FIELD_DEBUG_SOUND_BANK_VOCHU1 250
#define FIELD_DEBUG_SOUND_BANK_VOCHU2 251
#define FIELD_DEBUG_SOUND_BANK_VOCHU3 252
#define FIELD_DEBUG_SOUND_BANK_VOCHU4 253
#define FIELD_DEBUG_SOUND_BANK_VOCHU5 254

extern int g_FrameDeltaTime;
extern s32 g_FieldProfileRenderedTime;
extern s32 g_FieldParticleTargetActor;
extern u_char g_FieldEncounterWeights[];

void FieldDebugResetCursor(void) {
    D_80285980 = 0;
    g_FieldDebugCursor = 0;
}

void FieldDebugRecordEncounter(int formation) {
    g_FieldDebugShowEncounter = 1;
    g_FieldDebugEncounterTimer = FIELD_DEBUG_ENCOUNTER_NOTICE_FRAMES;
    g_FieldDebugLastFormation = formation;
    g_FieldDebugFormationCounts[formation]++;
    g_FieldDebugEncounterCount++;
}

void FieldDebugResetEncounterLog(void) {
    int i;

    g_FieldDebugProfileSampleCount = 0;
    g_FieldDebugShowEncounter = 0;
    g_FieldDebugEncounterTimer = 30;
    g_FieldDebugEncounterCount = 0;
    for (i = 0; i < FIELD_DEBUG_FORMATION_COUNT; i++) {
        g_FieldDebugFormationCounts[i] = 0;
    }
}

void FieldDebugInitActorBoxes(void) {
    int i;

    for (i = 0; i < FIELD_DEBUG_BOX_EDGE_POOL_SIZE; i++) {
        setVector(&g_FieldDebugBoxEdges[i].rotation, 0, 0, 0);
        setVector(&g_FieldDebugBoxEdges[i].position, 0, 0, 0);
        SetLineG2(&g_FieldDebugBoxEdges[i].lines[0]);
        setRGB0(&g_FieldDebugBoxEdges[i].lines[0], 0x80, 0x80, 0x80);
        setRGB1(&g_FieldDebugBoxEdges[i].lines[0], 0xFF, 0xFF, 0xFF);
        g_FieldDebugBoxEdges[i].lines[1] = g_FieldDebugBoxEdges[i].lines[0];
    }
    setRGB0(&g_FieldDebugBoxEdges[1].lines[0], 0x80, 0, 0);
    setRGB1(&g_FieldDebugBoxEdges[1].lines[0], 0xFF, 0, 0);
    setRGB0(&g_FieldDebugBoxEdges[1].lines[1], 0x80, 0, 0);
    setRGB1(&g_FieldDebugBoxEdges[1].lines[1], 0xFF, 0, 0);
}

void FieldDebugDrawOverlay(void) {
    g_FieldDebugShowActorBoxes = 0;
    if (FieldDebugDrawPage(&g_FieldCurRenderContext->ot1[1])) {
        FontDrawLetters(&g_FieldCurRenderContext->ot1[1]);
    }
    g_FieldDebugProfileSampleCount = 0;
}

void FieldDebugDrawActorBox(void) {
    int i;

    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD && g_FieldDebugShowActorBoxes != 0) {
        for (i = 0; i < FIELD_DEBUG_BOX_EDGE_COUNT; i++) {
            FieldDebugDrawBoxEdge(g_FieldCurRenderContext->ot1, &g_FieldDebugBoxEdges[i], &g_FieldDebugBoxEdges[i].matrix,
                g_FieldCurRenderContextIndex);
        }
    }
}

void FieldDebugDrawBoxEdge(u_long* ot, FieldDebugBoxEdge* pEdge, MATRIX* pMatrix, int renderContext) {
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

void FieldDebugTransformActorBox(void) {
    long flag;
    int i;

    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        for (i = 0; i < FIELD_DEBUG_BOX_EDGE_POOL_SIZE; i++) {
            RotMatrix(&g_FieldDebugBoxEdges[i].rotation, &g_FieldDebugBoxEdges[i].matrix);
            PushMatrix();
            MulMatrix2(&g_Scene.worldToScreenMatrix, &g_FieldDebugBoxEdges[i].matrix);
            PopMatrix();
            RotTrans(&g_FieldDebugBoxEdges[i].position, (VECTOR*)g_FieldDebugBoxEdges[i].matrix.t, &flag);
        }
    }
}

void FieldDebugSetActorBox(ActorData* pActor) {
    int i;

    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        for (i = 0; i < FIELD_DEBUG_BOX_EDGE_COUNT; i++) {
            g_FieldDebugBoxEdges[i].position.vx = pActor->position.vx >> 16;
            g_FieldDebugBoxEdges[i].position.vy = pActor->position.vy >> 16;
            g_FieldDebugBoxEdges[i].position.vz = pActor->position.vz >> 16;
            g_FieldDebugBoxEdges[i].points[0].vy = 0;
            g_FieldDebugBoxEdges[i].points[1].vy = 0;
        }
        g_FieldDebugBoxEdges[0].points[0].vx = -pActor->width;
        g_FieldDebugBoxEdges[0].points[0].vz = -pActor->zWidth;
        g_FieldDebugBoxEdges[0].points[1].vx = pActor->width;
        g_FieldDebugBoxEdges[0].points[1].vz = -pActor->zWidth;
        g_FieldDebugBoxEdges[1].points[0].vx = pActor->width;
        g_FieldDebugBoxEdges[1].points[0].vz = -pActor->zWidth;
        g_FieldDebugBoxEdges[1].points[1].vx = pActor->width;
        g_FieldDebugBoxEdges[1].points[1].vz = pActor->zWidth;
        g_FieldDebugBoxEdges[2].points[0].vx = pActor->width;
        g_FieldDebugBoxEdges[2].points[0].vz = pActor->zWidth;
        g_FieldDebugBoxEdges[2].points[1].vx = -pActor->width;
        g_FieldDebugBoxEdges[2].points[1].vz = pActor->zWidth;
        g_FieldDebugBoxEdges[3].points[0].vx = -pActor->width;
        g_FieldDebugBoxEdges[3].points[0].vz = pActor->zWidth;
        g_FieldDebugBoxEdges[3].points[1].vx = -pActor->width;
        g_FieldDebugBoxEdges[3].points[1].vz = -pActor->zWidth;
        g_FieldDebugBoxEdges[4].points[0].vx = -pActor->width;
        g_FieldDebugBoxEdges[4].points[0].vz = -pActor->zWidth;
        g_FieldDebugBoxEdges[4].points[1].vx = pActor->width;
        g_FieldDebugBoxEdges[4].points[1].vz = -pActor->zWidth;
        g_FieldDebugBoxEdges[4].points[0].vy = -pActor->height;
        g_FieldDebugBoxEdges[4].points[1].vy = -pActor->height;
        g_FieldDebugBoxEdges[5].points[0].vx = pActor->width;
        g_FieldDebugBoxEdges[5].points[0].vz = -pActor->zWidth;
        g_FieldDebugBoxEdges[5].points[1].vx = pActor->width;
        g_FieldDebugBoxEdges[5].points[1].vz = pActor->zWidth;
        g_FieldDebugBoxEdges[5].points[0].vy = -pActor->height;
        g_FieldDebugBoxEdges[5].points[1].vy = -pActor->height;
        g_FieldDebugBoxEdges[6].points[0].vx = pActor->width;
        g_FieldDebugBoxEdges[6].points[0].vz = pActor->zWidth;
        g_FieldDebugBoxEdges[6].points[1].vx = -pActor->width;
        g_FieldDebugBoxEdges[6].points[1].vz = pActor->zWidth;
        g_FieldDebugBoxEdges[6].points[0].vy = -pActor->height;
        g_FieldDebugBoxEdges[6].points[1].vy = -pActor->height;
        g_FieldDebugBoxEdges[7].points[0].vx = -pActor->width;
        g_FieldDebugBoxEdges[7].points[0].vz = pActor->zWidth;
        g_FieldDebugBoxEdges[7].points[1].vx = -pActor->width;
        g_FieldDebugBoxEdges[7].points[1].vz = -pActor->zWidth;
        g_FieldDebugBoxEdges[7].points[0].vy = -pActor->height;
        g_FieldDebugBoxEdges[7].points[1].vy = -pActor->height;
    }
}

void FieldDebugPrintRect(RECT* pRect) {
    if (g_FieldSystemMode != SYSTEM_MODE_CD_ROM) {
        FontPrintfThunk("REC %07d %07d %07d %07d\n", pRect->x, pRect->y, pRect->w, pRect->h);
    }
}

void FieldDebugPrintMatrix(MATRIX* pMatrix) {
    if (g_FieldSystemMode != SYSTEM_MODE_CD_ROM) {
        FontPrintfThunk("MTX %06d %06d %06d %06d\n", pMatrix->m[0][0], pMatrix->m[0][1],
            pMatrix->m[0][2], pMatrix->t[0]);
        FontPrintfThunk("    %06d %06d %06d %06d\n", pMatrix->m[1][0], pMatrix->m[1][1],
            pMatrix->m[1][2], pMatrix->t[1]);
        FontPrintfThunk("    %06d %06d %06d %06d\n", pMatrix->m[2][0], pMatrix->m[2][1],
            pMatrix->m[2][2], pMatrix->t[2]);
    }
}

void FieldDebugPrintVector(VECTOR* pVector) {
    if (g_FieldSystemMode != SYSTEM_MODE_CD_ROM) {
        FontPrintfThunk("VEC  %d %d %d\n", pVector->vx, pVector->vy, pVector->vz);
    }
}

void FieldDebugPrintSVector(SVECTOR* pVector) {
    if (g_FieldSystemMode != SYSTEM_MODE_CD_ROM) {
        FontPrintfThunk("SVEC %d %d %d\n", pVector->vx, pVector->vy, pVector->vz);
    }
}

void FieldDebugRecordTime(const char* pName) {
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        g_FieldDebugProfileSamples[g_FieldDebugProfileSampleCount].time = VSync(1) - g_FieldProfileStartTime;
        g_FieldDebugProfileSamples[g_FieldDebugProfileSampleCount].pName = pName;
        g_FieldDebugProfileSampleCount++;
        g_FieldProfileStartTime = VSync(1);
    }
}

int FieldDebugDrawPage(u_long* ot) {
    SoundWDSEntry* pWds;
    SoundFile* pSeds;
    u_char* pWeight;
    int i;
    int count; // rows listed so far; the event info page keeps its member bit lists here

    if (g_FieldSystemMode == SYSTEM_MODE_CD_ROM) {
        return 0;
    }
    for (i = 0; i < g_FieldNumActors; i++) {
        if ((g_FieldActors[i].status & ACTOR_STATUS_MORPHING_MODEL) && g_FieldActors[i].pModelData->pPose == NULL) {
            FontPrintfThunk("MIME ERROR %d\n", i);
        }
    }
    pWds = g_SoundWdsLinkedList;
    while (1) {
        if (pWds == NULL) {
            break;
        }
        pWds = pWds->pNext;
    }
    pSeds = g_SoundSedsLinkedList;
    while (1) {
        if (pSeds == NULL) {
            break;
        }
        pSeds = pSeds->pNext;
    }
    if (g_FieldDebugPage >= FIELD_DEBUG_PAGE_COUNT) {
        g_FieldDebugPage = 0;
    }
    if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_START) {
        if (g_FieldDebugParticlePageToggle & 1) {
            g_FieldDebugPage = FIELD_DEBUG_PAGE_PARTICLE;
        } else {
            g_FieldDebugPage = 0;
        }
        g_FieldDebugParticlePageToggle = (g_FieldDebugParticlePageToggle + 1) | 0x8000;
    }
    if ((g_FieldP1ButtonsPressRepeat & CTRL_BTN_START) && (g_FieldP1ButtonsHeld & CTRL_BTN_CROSS)) {
        g_FieldDebugPage++;
        if (g_FieldDebugPage == FIELD_DEBUG_PAGE_ITEM || g_FieldDebugPage == FIELD_DEBUG_PAGE_ACCESSORY) {
            g_FieldDebugPage = FIELD_DEBUG_PAGE_ENCOUNTER;
        }
        if (g_FieldDebugPage == FIELD_DEBUG_PAGE_FOG || g_FieldDebugPage == FIELD_DEBUG_PAGE_PERFORMANCE) {
            if (g_FieldDebugPage == FIELD_DEBUG_PAGE_FOG) {
                g_FieldFogEnabled = 1;
            } else {
                g_FieldFogEnabled = 0;
            }
            FieldUpdateActorRenderModes();
        }
        g_FieldDebugCursor = 0;
        D_80285980 = 0;
        if (g_FieldDebugPage >= FIELD_DEBUG_PAGE_COUNT) {
            g_FieldDebugPage = 0;
        }
    }
    switch (g_FieldDebugPage) {
    case FIELD_DEBUG_PAGE_PERFORMANCE:
        FontPrintfThunk("\nCPU=%04d GPU=%04d\n", g_FieldProfileRenderedTime, g_FrameDeltaTime);
        FontPrintfThunk("PolyCount %d / %d\n", g_ModelEmittedPacketCount, g_ModelPolyCount);
        FontPrintfThunk("Pos X%6d Z=%6d Y=%6d\n", g_FieldActors[g_PlayerActorIndex].pActorData->position.vx >> 16,
            g_FieldActors[g_PlayerActorIndex].pActorData->position.vz >> 16, g_FieldActors[g_PlayerActorIndex].pActorData->position.vy >> 16);
        // The free size line of the memory page
        goto printFreeSize;
    case FIELD_DEBUG_PAGE_RGB_CALC:
        FontPrintfThunk("RGB CALC\n\n");
        {
            int step;

            if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_R2) {
                if (--g_FieldDebugCursor < 0) {
                    g_FieldDebugCursor = FIELD_DEBUG_RGB_ITEM_COUNT - 1;
                }
            }
            if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_L2) {
                if (++g_FieldDebugCursor >= FIELD_DEBUG_RGB_ITEM_COUNT) {
                    g_FieldDebugCursor = 0;
                }
            }
            step = 0;
            if (g_FieldMouseButtons == 8) {
                step = g_FieldMouseDeltaY;
            }
            if (g_FieldDebugCursor == 0) {
                FontPrintfThunk(">MODE %d\n", ((g_FieldDebugFadeMode += step) >> 4) & 3);
            } else {
                FontPrintfThunk(" MODE %d\n", (g_FieldDebugFadeMode >> 4) & 3);
            }
            if (g_FieldDebugCursor == 1) {
                FontPrintfThunk(">R %d\n", g_FieldDebugFadeR = (g_FieldDebugFadeR + step) & 0xFF);
            } else {
                FontPrintfThunk(" R %d\n", g_FieldDebugFadeR);
            }
            if (g_FieldDebugCursor == 2) {
                FontPrintfThunk(">G %d\n", g_FieldDebugFadeG = (g_FieldDebugFadeG + step) & 0xFF);
            } else {
                FontPrintfThunk(" G %d\n", g_FieldDebugFadeG);
            }
            if (g_FieldDebugCursor == 3) {
                FontPrintfThunk(">B %d\n", g_FieldDebugFadeB = (g_FieldDebugFadeB + step) & 0xFF);
            } else {
                FontPrintfThunk(" B %d\n", g_FieldDebugFadeB);
            }
            FieldFadeSetParameters(1, 1, g_FieldDebugFadeR, g_FieldDebugFadeG, g_FieldDebugFadeB,
                (g_FieldDebugFadeMode >> 4) & 3);
        }
        break;
    case FIELD_DEBUG_PAGE_FOG: {
        int step;

        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_R2) {
            if (--g_FieldDebugCursor < 0) {
                g_FieldDebugCursor = FIELD_DEBUG_FOG_ITEM_COUNT - 1;
            }
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_L2) {
            if (++g_FieldDebugCursor >= FIELD_DEBUG_FOG_ITEM_COUNT) {
                g_FieldDebugCursor = 0;
            }
        }
        step = 0;
        if (g_FieldMouseButtons == 8) {
            step = g_FieldMouseDeltaY;
        }
        if (g_FieldDebugCursor == 0) {
            FontPrintfThunk(">NearColor R=%d\n", g_FieldFogNearR += step);
        } else {
            FontPrintfThunk(" NearColor R=%d\n", g_FieldFogNearR);
        }
        if (g_FieldDebugCursor == 1) {
            FontPrintfThunk(">          G=%d\n", g_FieldFogNearG += step);
        } else {
            FontPrintfThunk("           G=%d\n", g_FieldFogNearG);
        }
        if (g_FieldDebugCursor == 2) {
            FontPrintfThunk(">          B=%d\n", g_FieldFogNearB += step);
        } else {
            FontPrintfThunk("           B=%d\n", g_FieldFogNearB);
        }
        if (g_FieldDebugCursor == 3) {
            FontPrintfThunk(">FarColor  R=%d\n", g_FieldFogFarR += step);
        } else {
            FontPrintfThunk(" FarColor  R=%d\n", g_FieldFogFarR);
        }
        if (g_FieldDebugCursor == 4) {
            FontPrintfThunk(">          G=%d\n", g_FieldFogFarG += step);
        } else {
            FontPrintfThunk("           G=%d\n", g_FieldFogFarG);
        }
        if (g_FieldDebugCursor == 5) {
            FontPrintfThunk(">          B=%d\n", g_FieldFogFarB += step);
        } else {
            FontPrintfThunk("           B=%d\n", g_FieldFogFarB);
        }
        if (g_FieldDebugCursor == 6) {
            FontPrintfThunk(">Near        %d\n", g_FieldFogNearDistance += step * 10);
        } else {
            FontPrintfThunk(" Near        %d\n", g_FieldFogNearDistance);
        }
        if (g_FieldDebugCursor == 7) {
            FontPrintfThunk(">Far         %d\n", g_FieldFogFarDistance += step * 10);
        } else {
            FontPrintfThunk(" Far         %d\n", g_FieldFogFarDistance);
        }
        break;
    }
    case FIELD_DEBUG_PAGE_PLAYER: {
        int cameraDirection;

        FontPrintfThunk("---------- Player Info -----\n");
        FontPrintfThunk("Pos X%6d Z%6d Y%6d\n", g_FieldActors[g_PlayerActorIndex].pActorData->position.vx >> 16,
            g_FieldActors[g_PlayerActorIndex].pActorData->position.vz >> 16, g_FieldActors[g_PlayerActorIndex].pActorData->position.vy >> 16);
        FontPrintfThunk("Pol=%d Pri=%d ID=%x:%x\n", g_FieldActors[g_PlayerActorIndex].pActorData->walkmeshTriIds[g_FieldActors[g_PlayerActorIndex].pActorData->walkmeshId],
            g_FieldActors[g_PlayerActorIndex].pActorData->walkmeshId,
            g_FieldWalkmeshTriangles[g_FieldActors[g_PlayerActorIndex].pActorData->walkmeshId][g_FieldActors[g_PlayerActorIndex].pActorData->walkmeshTriIds[g_FieldActors[g_PlayerActorIndex].pActorData->walkmeshId]].material,
            g_FieldActors[g_PlayerActorIndex].pActorData->curWalkmeshTriMaterial);
        FontPrintfThunk("P0=%d P1=%d P2=%d C=%d\n", g_FieldActors[g_PlayerActorIndex].pActorData->walkmeshTriIds[0],
            g_FieldActors[g_PlayerActorIndex].pActorData->walkmeshTriIds[1], g_FieldActors[g_PlayerActorIndex].pActorData->walkmeshTriIds[2], g_FieldJumpStandStillFrames);
        FontPrintfThunk("MFflag=%x MFlag2=%x N=%d\n", g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags, g_FieldActors[g_PlayerActorIndex].pActorData->flags,
            g_FieldActors[g_PlayerActorIndex].pActorData->canInteract);
        FontPrintfThunk("\n---------- Scene Info ------\n");
        FontPrintfThunk("SCRZ=%d DIP=%d Scale=%d\n", g_Scene.sceneScrZ, g_Scene.sceneDIP,
            g_Scene.sceneScale);
        cameraDirection = (u16)FieldGetCameraDirection();
        FontPrintfThunk("CamDIR=%d ChrDIR=%d MapNum=%d\n\n", cameraDirection,
            (u16)FieldGetPlayerActorDirection(), g_GameSceneMapNum & WORLD_MAP_MAP_NUM_MASK);
        FontPrintfThunk("Cam AT   X%6d Z%6d Y%6d\n", g_CameraAt.vx >> 16, g_CameraAt.vz >> 16,
            g_CameraAt.vy >> 16);
        FontPrintfThunk("Cam EYE  X%6d Z%6d Y%6d\n", g_CameraEye.vx >> 16, g_CameraEye.vz >> 16,
            g_CameraEye.vy >> 16);
        FontPrintfThunk("Cam AT2  X%6d Z%6d Y%6d\n", g_CameraAt2.vx >> 16, g_CameraAt2.vz >> 16,
            g_CameraAt2.vy >> 16);
        FontPrintfThunk("Cam EYE2 X%6d Z%6d Y%6d\n", g_CameraEye2.vx >> 16,
            g_CameraEye2.vz >> 16, g_CameraEye2.vy >> 16);
        FontPrintfThunk("DollySet=%02x DollyStop=%02x\n", g_Scene.autoRotateDirections,
            g_Scene.blockedDirections);
        FontPrintfThunk("Angle=%d\n", g_Scene.sceneAngle.vy);
        FontPrintfThunk("Length=%d (%d)\n", (int)(g_Scene.sceneScrZ * g_Scene.sceneScale) >> 12,
            (int)(g_Scene.sceneScrZ * g_Scene.sceneScale * 2) >> 12);
        FontPrintfThunk("Wave=%02x Music=%02x\n", g_GameLoadedWdsStreamId,
            g_GameLoadedWdsBankIndex);
        FontPrintfThunk("Total Aactor =%d\n", g_FieldActiveActorCount);
        FontPrintfThunk("Total Object =%d\n", g_FieldNumActors);
        break;
    }
    case FIELD_DEBUG_PAGE_MEMORY:
        FontPrintfThunk("---------- Memory Info -----\n");
        HeapDebugDump(0, g_FieldDebugCursor, 15, HEAP_DEBUG_PRINT_CONTENTS | HEAP_DEBUG_PRINT_FUNCTION |
                      HEAP_DEBUG_PRINT_USER | HEAP_DEBUG_PRINT_SIZE | HEAP_DEBUG_PRINT_ADDRESS);
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_L2) {
            g_FieldDebugCursor += 4;
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_R2) {
            g_FieldDebugCursor -= 4;
        }
    printFreeSize:
        FontPrintfThunk("Free Size=%x\n", HeapGetTotalFreeSize());
        break;
    case FIELD_DEBUG_PAGE_EVENT_INFO: {
        int material;

        FontPrintfThunk("---------- Event Info ------\n");
        FontPrintfThunk("Event  Time=%d:%d\n", FieldScriptVMGetVariableValue(SCRIPT_VAR_EVENT_TIME) >> 8,
            FieldScriptVMGetVariableValue(SCRIPT_VAR_EVENT_TIME) & 0xFF);
        FontPrintfThunk("System Time=%d:%d:%d\n", FieldScriptVMGetVariableValue(SCRIPT_VAR_SYSTEM_TIME_HIGH),
            FieldScriptVMGetVariableValue(SCRIPT_VAR_SYSTEM_TIME_LOW) >> 8, FieldScriptVMGetVariableValue(SCRIPT_VAR_SYSTEM_TIME_LOW) & 0xFF);
        for (i = 0; i < MAX_GAME_CHARACTERS; i++) {
            FontPrintfThunk("Num=%x HP=%3d MP=%2d\n", i, g_pGameState->characters[i].hp,
                g_pGameState->characters[i].mp);
        }
        FontPrintfThunk("Gold=%d\n", g_pGameState->gold);
        FontPrintfThunk("SinarioFlag=%d\n", g_FieldScriptMemory[SCRIPT_VAR_SCENARIO_FLAG]);
        FontPrintfThunk("Party=%d %d %d\n", g_GamePartyMembers[0], g_GamePartyMembers[1],
            g_GamePartyMembers[2]);
        count = g_pGameState->characterFlags;
        FontPrintfThunk("Member ");
        for (i = 0; i < MAX_GAME_CHARACTERS; i++) {
            if (count & 1) {
                FontPrintfThunk("%d ", i);
            }
            count >>= 1;
        }
        FontPrintfThunk("\n");
        count = g_pGameState->FrMask;
        FontPrintfThunk("FrMask ");
        for (i = 0; i < MAX_GAME_CHARACTERS; i++) {
            if (!(count & 1)) {
                FontPrintfThunk("%d ", i);
            }
            count >>= 1;
        }
        FontPrintfThunk("\n");
        count = g_pGameState->lockedCharacterFlags;
        FontPrintfThunk("FrLock ");
        for (i = 0; i < MAX_GAME_CHARACTERS; i++) {
            if (count & 1) {
                FontPrintfThunk("%d ", i);
            }
            count >>= 1;
        }
        FontPrintfThunk("\n");
        FontPrintfThunk("GearRide=%d %d %d\n", g_pGameState->gearRide[0],
            g_pGameState->gearRide[1], g_pGameState->gearRide[2]);
        FontPrintfThunk("GearNum=");
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_GamePartyMembers[i] == CHARACTER_ID_NONE) {
                break;
            }
            FontPrintfThunk(" %d", g_pGameState->characters[g_GamePartyMembers[i]].gearId);
        }
        FontPrintfThunk("\nTYPE=");
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_GamePartyMembers[i] == CHARACTER_ID_NONE) {
                break;
            }
            if (g_FieldPartyActorSlots[i] == ACTOR_ID_INVALID) {
                break;
            }
            switch ((g_FieldActors[g_FieldPartyActorSlots[i]].pActorData->scriptFlags.flags >> 8) & 7) {
            case FIELD_SCRIPT_FLAG_TYPE_PEOPLE >> 8:
                FontPrintfThunk("People ");
                break;
            case FIELD_SCRIPT_FLAG_TYPE_ROBOT >> 8:
                FontPrintfThunk("Robo ");
                break;
            case FIELD_SCRIPT_FLAG_TYPE_PLAYER >> 8:
                FontPrintfThunk("Play ");
                break;
            default:
                FontPrintfThunk("?%d ",
                    (g_FieldActors[g_FieldPartyActorSlots[i]].pActorData->scriptFlags.flags >> 8) & 7);
                break;
            }
        }
        FontPrintfThunk(" ID=");
        material = g_FieldActors[g_PlayerActorIndex].pActorData->curWalkmeshTriMaterial;
        if (!(material & 0x80)) {
            FontPrintfThunk("C");
        } else {
            FontPrintfThunk("-");
        }
        if (!(material & 0x40)) {
            FontPrintfThunk("G");
        } else {
            FontPrintfThunk("-");
        }
        if (!(material & 0x20)) {
            FontPrintfThunk("P");
        } else {
            FontPrintfThunk("-");
        }
        break;
    }
    case FIELD_DEBUG_PAGE_EVENT_DEBUG:
        FontPrintfThunk("---------- Event DEBUG -----\n");
        for (i = g_FieldDebugCursor, count = 0; i < g_FieldActiveActorCount; i++, count++) {
            FontPrintfThunk("ActNum=%3d RUN=%04x\n", i,
                g_FieldActors[i].pActorData->scripts[g_FieldActors[i].pActorData->curScriptIndex].currentIP);
            FontPrintfThunk("P0=%d P1=%d P2=%d P=%d I=%x:%x\n", g_FieldActors[i].pActorData->walkmeshTriIds[0],
                g_FieldActors[i].pActorData->walkmeshTriIds[1], g_FieldActors[i].pActorData->walkmeshTriIds[2], g_FieldActors[i].pActorData->walkmeshId,
                g_FieldWalkmeshTriangles[g_FieldActors[i].pActorData->walkmeshId]
                                        [g_FieldActors[i].pActorData->walkmeshTriIds[g_FieldActors[i].pActorData->walkmeshId]]
                                            .material,
                g_FieldActors[i].pActorData->curWalkmeshTriMaterial);
            FontPrintfThunk("Pos X%6d Z%6d Y%6d\n", g_FieldActors[i].pActorData->position.vx >> 16,
                g_FieldActors[i].pActorData->position.vz >> 16, g_FieldActors[i].pActorData->position.vy >> 16);
            FontPrintfThunk("M1=%x M2=%x", g_FieldActors[i].pActorData->scriptFlags.flags, g_FieldActors[i].pActorData->flags);
            if (!(g_FieldActors[i].pActorData->flags & ACTOR_FLAG_TALK_DISABLED)) {
                FontPrintfThunk("\n\n");
            } else {
                FontPrintfThunk(" TALK OFF\n\n");
            }
            if (count >= 6) {
                break;
            }
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_L2) {
            g_FieldDebugCursor++;
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_R2) {
            g_FieldDebugCursor--;
        }
        break;
    case FIELD_DEBUG_PAGE_CPU_TIME:
        FontPrintfThunk("---------- CPU Time --------\n");
        for (i = 0; i < g_FieldDebugProfileSampleCount; i++) {
            FontPrintfThunk("%s = %6d\n", g_FieldDebugProfileSamples[i].pName, g_FieldDebugProfileSamples[i].time);
        }
        FontPrintfThunk("\nCPU=%6d GPU=%6d\n", g_FieldProfileRenderedTime, g_FrameDeltaTime);
        FontPrintfThunk("PolyCount %d / %d\n", g_ModelEmittedPacketCount, g_ModelPolyCount);
        break;
    case FIELD_DEBUG_PAGE_RAM_MAP:
        FontPrintfThunk("---------- RAM MAP ---------\n");
        for (i = g_FieldDebugCursor, count = 0; i < 0x400; i++, count++) {
            FontPrintfThunk("ADD %04x:%08x %06d\n", i * 2, FieldScriptVMGetVariableValue(i * 2),
                FieldScriptVMGetVariableValue(i * 2));
            if (count >= 16) {
                break;
            }
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_L2) {
            g_FieldDebugCursor += 4;
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_R2) {
            g_FieldDebugCursor -= 4;
        }
        break;
    case FIELD_DEBUG_PAGE_PARTICLE:
        FontPrintfThunk("---------- PARTICLE -----------\n");
        if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_SELECT) {
            FieldParticleActorStop(g_PlayerActorIndex, 1);
            for (i = 0; i < NUM_PARTICLE_BANKS; i++) {
                if (g_FieldParticleTargetActor == ACTOR_ID_INVALID) {
                    g_FieldDefaultParticleBanks[i].targetActorID = g_PlayerActorIndex;
                } else {
                    g_FieldDefaultParticleBanks[i].targetActorID = g_FieldParticleTargetActor;
                }
            }
            FieldInitializeParticleBanks(g_PlayerActorIndex);
        }
        FieldDebugDrawParticlePage();
        break;
    case FIELD_DEBUG_PAGE_ITEM:
        FontPrintfThunk("---------- ITEM -------------\n");
        for (i = g_FieldDebugCursor, count = 0; i < MAX_INVENTORY_ITEMS; i += 4, count++) {
            FontPrintfThunk("%03d=%03d %03d=%03d %03d=%03d %03d=%03d\n",
                g_pGameState->itemIDs[i], g_pGameState->itemQuantities[i],
                g_pGameState->itemIDs[i + 1], g_pGameState->itemQuantities[i + 1],
                g_pGameState->itemIDs[i + 2], g_pGameState->itemQuantities[i + 2],
                g_pGameState->itemIDs[i + 3], g_pGameState->itemQuantities[i + 3]);
            if (count >= 16) {
                break;
            }
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_L2) {
            g_FieldDebugCursor += 4;
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_R2) {
            g_FieldDebugCursor -= 4;
        }
        break;
    case FIELD_DEBUG_PAGE_ACCESSORY:
        FontPrintfThunk("---------- ACC --------------\n");
        for (i = g_FieldDebugCursor, count = 0; i < MAX_INVENTORY_ACCESSORIES; i += 4, count++) {
            FontPrintfThunk("%03d=%03d %03d=%03d %03d=%03d %03d=%03d\n",
                g_pGameState->accessoryIDs[i], g_pGameState->accessoryQuantities[i],
                g_pGameState->accessoryIDs[i + 1], g_pGameState->accessoryQuantities[i + 1],
                g_pGameState->accessoryIDs[i + 2], g_pGameState->accessoryQuantities[i + 2],
                g_pGameState->accessoryIDs[i + 3], g_pGameState->accessoryQuantities[i + 3]);
            if (count >= 16) {
                break;
            }
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_L2) {
            g_FieldDebugCursor += 4;
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_R2) {
            g_FieldDebugCursor -= 4;
        }
        break;
    case FIELD_DEBUG_PAGE_ENCOUNTER:
        FontPrintfThunk("---------- ENCOUNT -------------\n");
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_L2) {
            g_FieldDebugCursor++;
        }
        if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_R2) {
            g_FieldDebugCursor--;
        }
        pWeight = g_FieldEncounterWeights;
        for (i = 0; i < FIELD_DEBUG_FORMATION_COUNT; i++) {
            FontPrintfThunk("%2d %3d %d\n", i, pWeight[i], g_FieldDebugFormationCounts[i]);
        }
        switch (g_FieldDebugCursor & 3) {
        case 0:
            FontPrintfThunk(">TIME   =%d\n", g_FieldState.encounterSlotPeriod);
            FontPrintfThunk(" ENCOUNT=%d\n", g_FieldState.encounterSlotCount);
            FontPrintfThunk(" SET");
            if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_L1) {
                g_FieldState.encounterSlotPeriod++;
            }
            if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_R1) {
                g_FieldState.encounterSlotPeriod--;
            }
            break;
        case 1:
            FontPrintfThunk(" TIME   =%d\n", g_FieldState.encounterSlotPeriod);
            FontPrintfThunk(">ENCOUNT=%d\n", g_FieldState.encounterSlotCount);
            FontPrintfThunk(" SET");
            if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_L1) {
                g_FieldState.encounterSlotCount++;
            }
            if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_R1) {
                g_FieldState.encounterSlotCount--;
            }
            g_FieldState.encounterSlotCount &= FIELD_ENCOUNTER_SLOT_COUNT - 1;
            break;
        case 2:
            FontPrintfThunk(" TIME   =%d\n", g_FieldState.encounterSlotPeriod);
            FontPrintfThunk(" ENCOUNT=%d\n", g_FieldState.encounterSlotCount);
            FontPrintfThunk(">SET");
            FieldScheduleRandomEncounters();
            break;
        }
        if (g_FieldDebugShowEncounter != 0) {
            if (--g_FieldDebugEncounterTimer == 0) {
                g_FieldDebugShowEncounter = 0;
            }
            FontPrintfThunk("COUNT=%d NUM=%d\n", g_FieldDebugEncounterCount, g_FieldDebugLastFormation);
        } else {
            g_FieldDebugEncounterTimer = FIELD_DEBUG_ENCOUNTER_NOTICE_FRAMES;
        }
        FieldSaveStateToSaveBlock();
        break;
    }
    if (g_FieldDebugCursor < 0) {
        g_FieldDebugCursor = 0;
    }
    return g_FieldDebugPage;
}

void FieldDebugDrawParticlePage(void) {
    s32 isSelected;
    int field;
    int axis;
    int line;
    int i;

    field = g_FieldDebugParticleField;
    axis = g_FieldDebugParticleAxis;
    line = 0;
    if (field < FIELD_DEBUG_PARTICLE_OFFSET_FIELD) {
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("BANK    = %d\n", g_FieldParticleBankIndex);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("MAX     = %d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].max);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("SWAIT   = %d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].swait);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("EWAIT   = %d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].ewait);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("SPOS    =");
        FieldDebugPrintAxisCursor(0, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pos.vx);
        FieldDebugPrintAxisCursor(1, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pos.vy);
        FieldDebugPrintAxisCursor(2, axis, isSelected);
        FontPrintfThunk("%d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pos.vz);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("EPOS    =");
        FieldDebugPrintAxisCursor(0, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].epos.vx);
        FieldDebugPrintAxisCursor(1, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].epos.vy);
        FieldDebugPrintAxisCursor(2, axis, isSelected);
        FontPrintfThunk("%d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].epos.vz);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("SPEED   = ");
        FieldDebugPrintAxisCursor(0, axis, isSelected);
        FontPrintfThunk("%d * ", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].speed);
        FieldDebugPrintAxisCursor(1, axis, isSelected);
        FontPrintfThunk("%d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].speedMultiplier);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("GRAVITE =");
        FieldDebugPrintAxisCursor(0, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].gravity.vx);
        FieldDebugPrintAxisCursor(1, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].gravity.vy);
        FieldDebugPrintAxisCursor(2, axis, isSelected);
        FontPrintfThunk("%d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].gravity.vz);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("SRANGE  = %d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].srange);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("ERANGE  = %d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].erange);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("PSWAIT  = %d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pswait);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("PEWAIT  = %d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pewait);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("SHAPE   = %d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].shape);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("SCALE   =");
        FieldDebugPrintAxisCursor(0, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scale.vx);
        FieldDebugPrintAxisCursor(1, axis, isSelected);
        FontPrintfThunk("%d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scale.vy);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("SCALEOFS=");
        FieldDebugPrintAxisCursor(0, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scaleDelta.vx);
        FieldDebugPrintAxisCursor(1, axis, isSelected);
        FontPrintfThunk("%d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scaleDelta.vy);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("COLOR   =");
        FieldDebugPrintAxisCursor(0, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].color.r);
        FieldDebugPrintAxisCursor(1, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].color.g);
        FieldDebugPrintAxisCursor(2, axis, isSelected);
        FontPrintfThunk("%d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].color.b);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("COLOROFS=");
        FieldDebugPrintAxisCursor(0, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].colorDelta.r);
        FieldDebugPrintAxisCursor(1, axis, isSelected);
        FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].colorDelta.g);
        FieldDebugPrintAxisCursor(2, axis, isSelected);
        FontPrintfThunk("%d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].colorDelta.b);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        if (!PARTICLE_FLAG_RANDROT(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags)) {
            FontPrintfThunk("RANDROT = OFF\n");
        } else {
            FontPrintfThunk("RANDROT = ON\n");
        }
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("SORT    = ");
        switch (PARTICLE_FLAG_SORT(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags)) {
        case PARTICLE_SORT_TOP:
            FontPrintfThunk("TOP\n");
            break;
        case PARTICLE_SORT_MID:
            FontPrintfThunk("MID\n");
            break;
        case PARTICLE_SORT_NORMAL:
            FontPrintfThunk("NORMAL\n");
            break;
        case PARTICLE_SORT_BACK:
            FontPrintfThunk("BACK\n");
            break;
        }
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("COLMODE = ");
        switch (PARTICLE_FLAG_COLOR_MODE(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags)) {
        case 0:
            FontPrintfThunk("1.0*Bk + 1.0*Fw\n");
            break;
        case 1:
            FontPrintfThunk("1.0*Bk - 1.0*Fw\n");
            break;
        case 2:
            FontPrintfThunk("1.0*Bk + 0.25*Fw\n");
            break;
        case 3:
            FontPrintfThunk("0.5*Bk + 0.5*Fw\n");
            break;
        }
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("ROTANGLE= %d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].rotAngle);
        line = FieldDebugPrintLineCursor(line, field, &isSelected);
        FontPrintfThunk("RANGEMOD= ");
        switch (PARTICLE_FLAG_RANGE_MODE(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags)) {
        case PARTICLE_RANGE_MODE_RANDOM:
            FontPrintfThunk("RANDUM (0)");
            break;
        case PARTICLE_RANGE_MODE_CIRCLE:
            FontPrintfThunk("CIRCLE (1)");
            break;
        case PARTICLE_RANGE_MODE_LINE:
            FontPrintfThunk("LINE (2)");
            break;
        }
        FontPrintfThunk("ROTANGLE= %d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].rotAngle);
    } else {
        line = FIELD_DEBUG_PARTICLE_OFFSET_FIELD;
        for (i = 0; i < 8; i++) {
            line = FieldDebugPrintLineCursor(line, field, &isSelected);
            FontPrintfThunk("ANGOFFS%d=", i);
            FieldDebugPrintAxisCursor(0, axis, isSelected);
            FontPrintfThunk("%d", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].directions[i].x);
            FieldDebugPrintAxisCursor(1, axis, isSelected);
            FontPrintfThunk("%d\n", g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].directions[i].z);
        }
    }
    FontSetColor(0xFF, 0xFF, 0xFF);
    if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_DOWN) {
        axis = 0;
        if (field < FIELD_DEBUG_PARTICLE_FIELD_LAST) {
            field++;
        }
    }
    if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_UP) {
        axis = 0;
        if (field > 0) {
            field--;
        }
    }
    if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_RIGHT) {
        if (field == FIELD_DEBUG_PARTICLE_FIELD_SCALE || field == FIELD_DEBUG_PARTICLE_FIELD_SCALE_DELTA) {
            if (axis < 1) {
                axis++;
            }
        } else if (axis < 2) {
            axis++;
        }
    }
    if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_LEFT) {
        if (axis > 0) {
            axis--;
        }
    }
    FieldDebugEditParticleBank(axis, field);
    g_FieldDebugParticleField = field;
    g_FieldDebugParticleAxis = axis;
}

void FieldDebugPrintAxisCursor(int item, int selected, int editing) {
    if (selected == item && editing == 1) {
        FontPrintfThunk(">");
    } else {
        FontPrintfThunk(" ");
    }
}

int FieldDebugPrintLineCursor(int item, int selected, int* pIsSelected) {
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

int FieldDebugAdjustValue(int value, int min, int max) {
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

void FieldDebugSetVectorAxis(SVECTOR* pVector, int axis, int value) {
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

int FieldDebugGetVectorAxis(SVECTOR* pVector, int axis) {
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

void FieldDebugSetColorChannel(CVECTOR* pColor, int channel, int value) {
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

int FieldDebugGetColorChannel(CVECTOR* pColor, int channel) {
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

void FieldDebugSetColorDeltaChannel(ParticleColorDelta* pColor, int channel, int value) {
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

int FieldDebugGetColorDeltaChannel(ParticleColorDelta* pColor, int channel) {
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

void FieldDebugEditParticleBank(int axis, int field) {
    s32 flags;
    int value;

    switch (field) {
    case FIELD_DEBUG_PARTICLE_FIELD_BANK:
        g_FieldParticleBankIndex = FieldDebugAdjustValue(g_FieldParticleBankIndex, 0, NUM_PARTICLE_BANKS - 1);
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_MAX:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].max = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].max, 0, 0xFF);
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_SWAIT:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].swait = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].swait, 0, 0x7FFF);
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_EWAIT:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].ewait = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].ewait, 1, 0x7FFF);
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_SPOS:
        FieldDebugSetVectorAxis(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pos, axis,
            FieldDebugAdjustValue(FieldDebugGetVectorAxis(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pos, axis), -0x8000, 0x7FFF));
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_EPOS:
        FieldDebugSetVectorAxis(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].epos, axis,
            FieldDebugAdjustValue(FieldDebugGetVectorAxis(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].epos, axis), -0x8000, 0x7FFF));
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_SPEED:
        if (axis == 0) {
            g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].speed = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].speed, -0x8000, 0x7FFF);
        } else {
            g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].speedMultiplier = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].speedMultiplier, 1, 0x7FFF);
        }
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_GRAVITY:
        FieldDebugSetVectorAxis(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].gravity, axis,
            FieldDebugAdjustValue(FieldDebugGetVectorAxis(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].gravity, axis), -0x8000, 0x7FFF));
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_SRANGE:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].srange = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].srange, 0, 0xFFFF);
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_ERANGE:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].erange = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].erange, 0, 0xFFFF);
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_PSWAIT:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pswait = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pswait, 1, 0x7FFF);
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_PEWAIT:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pewait = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].pewait, 1, 0x7FFF);
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_SHAPE:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].shape = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].shape, 0, 0x7FFF);
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_SCALE:
        FieldDebugSetVectorAxis(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scale, axis,
            FieldDebugAdjustValue(FieldDebugGetVectorAxis(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scale, axis), -0x8000, 0x7FFF));
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_SCALE_DELTA:
        FieldDebugSetVectorAxis(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scaleDelta, axis,
            FieldDebugAdjustValue(FieldDebugGetVectorAxis(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].scaleDelta, axis), -0x8000, 0x7FFF));
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_COLOR:
        FieldDebugSetColorChannel(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].color, axis,
            FieldDebugAdjustValue(FieldDebugGetColorChannel(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].color, axis), 0, 0xFF));
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_COLOR_DELTA:
        FieldDebugSetColorDeltaChannel(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].colorDelta, axis,
            FieldDebugAdjustValue(FieldDebugGetColorDeltaChannel(&g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].colorDelta, axis), -0x80, 0x7F));
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_RANDROT:
        flags = (s16)g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags;
        value = flags & 1;
        flags &= 0xFFFE;
        flags |= FieldDebugAdjustValue(value, 0, 1);
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags = flags;
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_SORT:
        flags = (s16)g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags;
        value = (flags >> 1) & 3;
        flags &= 0xFFF9;
        flags |= FieldDebugAdjustValue(value, 0, 3) << 1;
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags = flags;
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_COLOR_MODE:
        flags = (s16)g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags;
        value = (flags >> 8) & 3;
        flags &= 0xFCFF;
        flags |= FieldDebugAdjustValue(value, 0, 3) << 8;
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags = flags;
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_ROTANGLE:
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].rotAngle = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].rotAngle, 0, 0xFFF);
        break;
    case FIELD_DEBUG_PARTICLE_FIELD_RANGE_MODE:
        flags = (s16)g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags;
        value = (flags >> 6) & 3;
        flags &= 0xFF3F;
        flags |= FieldDebugAdjustValue(value, 0, 2) << 6;
        g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].flags = flags;
        break;
    case FIELD_DEBUG_PARTICLE_OFFSET_FIELD:
    case FIELD_DEBUG_PARTICLE_OFFSET_FIELD + 1:
    case FIELD_DEBUG_PARTICLE_OFFSET_FIELD + 2:
    case FIELD_DEBUG_PARTICLE_OFFSET_FIELD + 3:
    case FIELD_DEBUG_PARTICLE_OFFSET_FIELD + 4:
    case FIELD_DEBUG_PARTICLE_OFFSET_FIELD + 5:
    case FIELD_DEBUG_PARTICLE_OFFSET_FIELD + 6:
    case FIELD_DEBUG_PARTICLE_FIELD_LAST:
        if (axis == 0) {
            g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].directions[field - FIELD_DEBUG_PARTICLE_OFFSET_FIELD].x = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].directions[field - FIELD_DEBUG_PARTICLE_OFFSET_FIELD].x, -0x8000, 0x7FFF);
        } else {
            g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].directions[field - FIELD_DEBUG_PARTICLE_OFFSET_FIELD].z = FieldDebugAdjustValue(g_FieldDefaultParticleBanks[g_FieldParticleBankIndex].directions[field - FIELD_DEBUG_PARTICLE_OFFSET_FIELD].z, -0x8000, 0x7FFF);
        }
        break;
    }
}

void FieldDebugMoveCameraWithMouse(void) {
    if ((g_FieldP1ButtonsHeld & CTRL_BTN_L2) && (g_FieldP1ButtonsHeld & CTRL_BTN_CROSS)) {
        if (g_FieldMouseButtons == 4) {
            g_FieldWalkOverrideActive = 1;
            g_FieldWalkOverrideY += g_FieldMouseDeltaY;
        } else if (g_FieldMouseButtons == 8) {
            s32 dip;

            g_CamInterpolation.atStepDistance = 1;
            g_CamInterpolation.eyeStepDistance = 1;
            dip = g_Scene.sceneDIP;
            dip += (u32)(g_FieldMouseDeltaY << 4) >> 5;
            g_Scene.sceneDIP = dip;
        } else {
            g_CamInterpolation.atStepDistance = 1;
            g_CamInterpolation.eyeStepDistance = 1;
            g_Scene.sceneScale += g_FieldMouseDeltaY << 4;
            g_Scene.sceneAngleCurrent += g_FieldMouseDeltaX << 18;
            g_Scene.sceneAngle.vy = g_Scene.sceneAngleCurrent >> 16;
        }
    }
}

int FieldDebugLoadImageList(u32* pData, s16 mode, s16 x, s16 y, s16 clutMode, s16 clutX, s16 clutY) {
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
        if (tag == FIELD_DEBUG_IMAGE_TAG) {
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
        } else if (tag == FIELD_DEBUG_CLUT_TAG) {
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

void FieldDebugPrintSoundBankName(u32 bank) {
    switch (bank) {
    case FIELD_DEBUG_SOUND_BANK_MAIN_SE:
        FontPrintfThunk("main_se");
        break;
    case FIELD_DEBUG_SOUND_BANK_BAT_SE:
        FontPrintfThunk("bat_se");
        break;
    case FIELD_DEBUG_SOUND_BANK_GEAR_SE:
        FontPrintfThunk("gear_se");
        break;
    case FIELD_DEBUG_SOUND_BANK_AMBI:
        FontPrintfThunk("ambi");
        break;
    case FIELD_DEBUG_SOUND_BANK_AMBI2:
        FontPrintfThunk("ambi2");
        break;
    case FIELD_DEBUG_SOUND_BANK_AMBI3:
        FontPrintfThunk("ambi3");
        break;
    case FIELD_DEBUG_SOUND_BANK_AMBI4:
        FontPrintfThunk("ambi4");
        break;
    case FIELD_DEBUG_SOUND_BANK_MINATO:
        FontPrintfThunk("minato");
        break;
    case FIELD_DEBUG_SOUND_BANK_LAHAN:
        FontPrintfThunk("lahan");
        break;
    case FIELD_DEBUG_SOUND_BANK_JYUKAI:
        FontPrintfThunk("jyukai");
        break;
    case FIELD_DEBUG_SOUND_BANK_SHITAN:
        FontPrintfThunk("shitan");
        break;
    case FIELD_DEBUG_SOUND_BANK_MUSI:
        FontPrintfThunk("musi");
        break;
    case FIELD_DEBUG_SOUND_BANK_CHURCH:
        FontPrintfThunk("church");
        break;
    case FIELD_DEBUG_SOUND_BANK_BATTLE2:
        FontPrintfThunk("battle2");
        break;
    case FIELD_DEBUG_SOUND_BANK_CHUCHU:
        FontPrintfThunk("chuchu");
        break;
    case FIELD_DEBUG_SOUND_BANK_OVER:
        FontPrintfThunk("over");
        break;
    case FIELD_DEBUG_SOUND_BANK_ORGEL:
        FontPrintfThunk("orgel");
        break;
    case FIELD_DEBUG_SOUND_BANK_BATTLE3:
        FontPrintfThunk("battle3");
        break;
    case FIELD_DEBUG_SOUND_BANK_AJITO:
        FontPrintfThunk("ajito");
        break;
    case FIELD_DEBUG_SOUND_BANK_EMERADA:
        FontPrintfThunk("emerada");
        break;
    case FIELD_DEBUG_SOUND_BANK_ELLIE:
        FontPrintfThunk("ellie");
        break;
    case FIELD_DEBUG_SOUND_BANK_WORLD:
        FontPrintfThunk("world");
        break;
    case FIELD_DEBUG_SOUND_BANK_SAD:
        FontPrintfThunk("sad");
        break;
    case FIELD_DEBUG_SOUND_BANK_AVE:
        FontPrintfThunk("ave");
        break;
    case FIELD_DEBUG_SOUND_BANK_ELLIE2:
        FontPrintfThunk("ellie2");
        break;
    case FIELD_DEBUG_SOUND_BANK_BALTO:
        FontPrintfThunk("balto");
        break;
    case FIELD_DEBUG_SOUND_BANK_DAJIL:
        FontPrintfThunk("dajil");
        break;
    case FIELD_DEBUG_SOUND_BANK_MARIA1:
        FontPrintfThunk("maria1");
        break;
    case FIELD_DEBUG_SOUND_BANK_MARIA2:
        FontPrintfThunk("maria2");
        break;
    case FIELD_DEBUG_SOUND_BANK_HESHU:
        FontPrintfThunk("heshu");
        break;
    case FIELD_DEBUG_SOUND_BANK_KAISOU:
        FontPrintfThunk("kaisou");
        break;
    case FIELD_DEBUG_SOUND_BANK_PINCH:
        FontPrintfThunk("pinch");
        break;
    case FIELD_DEBUG_SOUND_BANK_PORGAN:
        FontPrintfThunk("porgan");
        break;
    case FIELD_DEBUG_SOUND_BANK_BABEL:
        FontPrintfThunk("babel");
        break;
    case FIELD_DEBUG_SOUND_BANK_SOLACHU:
        FontPrintfThunk("solachu");
        break;
    case FIELD_DEBUG_SOUND_BANK_SHINNYU:
        FontPrintfThunk("shinnyu");
        break;
    case FIELD_DEBUG_SOUND_BANK_INBOU:
        FontPrintfThunk("inbou");
        break;
    case FIELD_DEBUG_SOUND_BANK_IDO:
        FontPrintfThunk("ido");
        break;
    case FIELD_DEBUG_SOUND_BANK_TAKEOFF:
        FontPrintfThunk("takeoff");
        break;
    case FIELD_DEBUG_SOUND_BANK_GLAERF:
        FontPrintfThunk("glaerf");
        break;
    case FIELD_DEBUG_SOUND_BANK_LAST:
        FontPrintfThunk("last");
        break;
    case FIELD_DEBUG_SOUND_BANK_SHEBAT:
        FontPrintfThunk("shebat");
        break;
    case FIELD_DEBUG_SOUND_BANK_DUNGEON:
        FontPrintfThunk("dungeon");
        break;
    case FIELD_DEBUG_SOUND_BANK_LASTBAT:
        FontPrintfThunk("lastbat");
        break;
    case FIELD_DEBUG_SOUND_BANK_SOLARIS:
        FontPrintfThunk("solaris");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOMARIA:
        FontPrintfThunk("vomaria");
        break;
    case FIELD_DEBUG_SOUND_BANK_MELMV:
        FontPrintfThunk("melmv");
        break;
    case FIELD_DEBUG_SOUND_BANK_YUGUMV:
        FontPrintfThunk("yugumv");
        break;
    case FIELD_DEBUG_SOUND_BANK_ZOHARUMV:
        FontPrintfThunk("zoharumv");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOMAGIC5:
        FontPrintfThunk("vomagic5");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOMAGIC4:
        FontPrintfThunk("vomagic4");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOMAGIC3:
        FontPrintfThunk("vomagic3");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOIVENT3:
        FontPrintfThunk("voivent3");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOIVENT2:
        FontPrintfThunk("voivent2");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBOSSM:
        FontPrintfThunk("vobossm");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBOSSL:
        FontPrintfThunk("vobossl");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOCHU6:
        FontPrintfThunk("vochu6");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOMAGIC2:
        FontPrintfThunk("vomagic2");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOMAGIC1:
        FontPrintfThunk("vomagic1");
        break;
    case FIELD_DEBUG_SOUND_BANK_MOVIE14:
        FontPrintfThunk("movie14");
        break;
    case FIELD_DEBUG_SOUND_BANK_MOVIE15:
        FontPrintfThunk("movie15");
        break;
    case FIELD_DEBUG_SOUND_BANK_MOVIE16:
        FontPrintfThunk("movie16");
        break;
    case FIELD_DEBUG_SOUND_BANK_MOVIE18:
        FontPrintfThunk("movie18");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOIVENT:
        FontPrintfThunk("voivent");
        break;
    case FIELD_DEBUG_SOUND_BANK_DAMAGE:
        FontPrintfThunk("damage");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOFEI:
        FontPrintfThunk("vofei");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOFEI1:
        FontPrintfThunk("vofei1");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOFEI2:
        FontPrintfThunk("vofei2");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOFEI3:
        FontPrintfThunk("vofei3");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOFEI4:
        FontPrintfThunk("vofei4");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOFEI5:
        FontPrintfThunk("vofei5");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOFEI6:
        FontPrintfThunk("vofei6");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOELLIE:
        FontPrintfThunk("voellie");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOELLIE1:
        FontPrintfThunk("voellie1");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOELLIE2:
        FontPrintfThunk("voellie2");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOELLIE3:
        FontPrintfThunk("voellie3");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOELLIE4:
        FontPrintfThunk("voellie4");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOELLIE5:
        FontPrintfThunk("voellie5");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOELLIE6:
        FontPrintfThunk("voellie6");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOELLIE7:
        FontPrintfThunk("voellie7");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOELLIE8:
        FontPrintfThunk("voellie8");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOSHITA:
        FontPrintfThunk("voshita");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOSHITA1:
        FontPrintfThunk("voshita1");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOSHITA2:
        FontPrintfThunk("voshita2");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOSHITA3:
        FontPrintfThunk("voshita3");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOSHITA4:
        FontPrintfThunk("voshita4");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOSHITA5:
        FontPrintfThunk("voshita5");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOSHITA6:
        FontPrintfThunk("voshita6");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBALUTO:
        FontPrintfThunk("vobaluto");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBALU1:
        FontPrintfThunk("vobalu1");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBALU2:
        FontPrintfThunk("vobalu2");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBALU3:
        FontPrintfThunk("vobalu3");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBALU4:
        FontPrintfThunk("vobalu4");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBALU5:
        FontPrintfThunk("vobalu5");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBALU6:
        FontPrintfThunk("vobalu6");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBALU7:
        FontPrintfThunk("vobalu7");
        break;
    case FIELD_DEBUG_SOUND_BANK_VORICO:
        FontPrintfThunk("vorico");
        break;
    case FIELD_DEBUG_SOUND_BANK_VORICO1:
        FontPrintfThunk("vorico1");
        break;
    case FIELD_DEBUG_SOUND_BANK_VORICO2:
        FontPrintfThunk("vorico2");
        break;
    case FIELD_DEBUG_SOUND_BANK_VORICO3:
        FontPrintfThunk("vorico3");
        break;
    case FIELD_DEBUG_SOUND_BANK_VORICO4:
        FontPrintfThunk("vorico4");
        break;
    case FIELD_DEBUG_SOUND_BANK_VORICO5:
        FontPrintfThunk("vorico5");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBILLY:
        FontPrintfThunk("vobilly");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBILLY1:
        FontPrintfThunk("vobilly1");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBILLY2:
        FontPrintfThunk("vobilly2");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBILLY3:
        FontPrintfThunk("vobilly3");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBILLY4:
        FontPrintfThunk("vobilly4");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOBILLY5:
        FontPrintfThunk("vobilly5");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOEME:
        FontPrintfThunk("voeme");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOEME1:
        FontPrintfThunk("voeme1");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOEME2:
        FontPrintfThunk("voeme2");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOEME3:
        FontPrintfThunk("voeme3");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOEME4:
        FontPrintfThunk("voeme4");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOEME5:
        FontPrintfThunk("voeme5");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOCHU:
        FontPrintfThunk("vochu");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOCHU1:
        FontPrintfThunk("vochu1");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOCHU2:
        FontPrintfThunk("vochu2");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOCHU3:
        FontPrintfThunk("vochu3");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOCHU4:
        FontPrintfThunk("vochu4");
        break;
    case FIELD_DEBUG_SOUND_BANK_VOCHU5:
        FontPrintfThunk("vochu5");
        break;
    }
}
