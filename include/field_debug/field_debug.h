#ifndef _XENO_FIELD_DEBUG_H
#define _XENO_FIELD_DEBUG_H

#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "field/actor.h"

// Edges of the box drawn around an actor
#define FIELD_DEBUG_BOX_EDGE_COUNT 12
// Edges initialised and transformed every frame, of which the first 12 are used
#define FIELD_DEBUG_BOX_EDGE_POOL_SIZE 16

// One edge of the box drawn around an actor
typedef struct {
    /* 0x00 */ MATRIX matrix;
    /* 0x20 */ SVECTOR rotation;
    /* 0x28 */ SVECTOR position;
    /* 0x30 */ SVECTOR points[2];
    /* 0x40 */ LINE_G2 lines[2]; // one per g_FieldCurRenderContextIndex
} FieldDebugBoxEdge; // Size: 0x68

// A named CPU time reading of one part of the field frame
typedef struct {
    /* 0x0 */ s32 time; // VSync(1) ticks since the previous sample
    /* 0x4 */ const char* pName;
    /* 0x8 */ s32 unk8;
} FieldDebugProfileSample; // Size: 0xC

#define FIELD_DEBUG_FORMATION_COUNT 16

// Fields of the particle bank page; the last eight rows are the angle offsets
#define FIELD_DEBUG_PARTICLE_OFFSET_FIELD 22
#define FIELD_DEBUG_PARTICLE_FIELD_LAST 29

// Pages of the debug text overlay
#define FIELD_DEBUG_PAGE_COUNT 14
// The pages, named for their headings; page 0 draws none
#define FIELD_DEBUG_PAGE_PLAYER 1
#define FIELD_DEBUG_PAGE_MEMORY 2
#define FIELD_DEBUG_PAGE_EVENT_INFO 3
#define FIELD_DEBUG_PAGE_EVENT_DEBUG 4
#define FIELD_DEBUG_PAGE_CPU_TIME 5
#define FIELD_DEBUG_PAGE_RAM_MAP 6
#define FIELD_DEBUG_PAGE_PARTICLE 7
#define FIELD_DEBUG_PAGE_ITEM 8
#define FIELD_DEBUG_PAGE_ACCESSORY 9
#define FIELD_DEBUG_PAGE_ENCOUNTER 10
#define FIELD_DEBUG_PAGE_FOG 11
#define FIELD_DEBUG_PAGE_PERFORMANCE 12
#define FIELD_DEBUG_PAGE_RGB_CALC 13

extern s32 g_FieldDebugFadeR;
extern s32 g_FieldDebugFadeG;
extern s32 g_FieldDebugFadeB;
extern u32 g_FieldDebugFadeMode;
extern s32 g_FieldDebugCursor;
extern s32 D_80285980;
extern s32 g_FieldDebugPage;
extern s32 g_FieldDebugShowActorBoxes;
extern s32 g_FieldDebugShowEncounter;
extern s32 g_FieldDebugEncounterTimer;
extern s32 g_FieldDebugEncounterCount;
extern s32 g_FieldDebugLastFormation;
extern s32 g_FieldDebugParticleField;
extern s32 g_FieldDebugParticleAxis;
extern s16 g_FieldDebugProfileSampleCount;
extern FieldDebugProfileSample g_FieldDebugProfileSamples[];
extern s16 g_FieldDebugFormationCounts[FIELD_DEBUG_FORMATION_COUNT];
extern FieldDebugBoxEdge g_FieldDebugBoxEdges[FIELD_DEBUG_BOX_EDGE_POOL_SIZE];
extern s32 g_FieldDebugParticlePageToggle;

// The last three words of g_FieldMouseState
extern int g_FieldMouseButtons;
extern int g_FieldMouseDeltaX;
extern int g_FieldMouseDeltaY;

extern void FieldDebugResetCursor(void);
extern void FieldDebugRecordEncounter(int formation);
extern void FieldDebugResetEncounterLog(void);
extern void FieldDebugInitActorBoxes(void);
extern void FieldDebugDrawOverlay(void);
extern void FieldDebugDrawActorBox(void);
extern void FieldDebugDrawBoxEdge(u_long* ot, FieldDebugBoxEdge* pEdge, MATRIX* pMatrix, int renderContext);
extern void FieldDebugTransformActorBox(void);
extern void FieldDebugSetActorBox(ActorData* pActor);
extern void FieldDebugRecordTime(const char* pName);
extern int FieldDebugDrawPage(u_long* ot);
extern void FieldDebugDrawParticlePage(void);
extern void FieldDebugPrintAxisCursor(int item, int selected, int editing);
extern int FieldDebugPrintLineCursor(int item, int selected, int* pIsSelected);
extern void FieldDebugEditParticleBank(int axis, int field);
extern void FieldDebugMoveCameraWithMouse(void);

#endif
