#ifndef _XENO_FIELD_PARTICLES_H
#define _XENO_FIELD_PARTICLES_H

#include "psyq/libgte.h"
#include "psyq/libgpu.h"

#define NUM_PARTICLE_BANKS 0x8
#define NUM_PARTICLES 0x40

#define PARTICLE_SORT_TOP 0x0
#define PARTICLE_SORT_MID 0x1
#define PARTICLE_SORT_NORMAL 0x2
#define PARTICLE_SORT_BACK 0x3

#define PARTICLE_RANGE_MODE_RANDOM 0x0
#define PARTICLE_RANGE_MODE_LINE 0x1
#define PARTICLE_RANGE_MODE_CIRCLE 0x2
// The same two modes as bits of ParticleBank::flags
#define PARTICLE_FLAG_RANGE_LINE 0x40
#define PARTICLE_FLAG_RANGE_CIRCLE 0x80

// PARTICLE_FLAG_TYPE: what a bank emits from
#define PARTICLE_TYPE_ACTOR 0        // the target actor's position
#define PARTICLE_TYPE_GEAR_JOINT 1   // a LibGear model's joint
#define PARTICLE_TYPE_CHILD_MATRIX 2 // the target actor's childMatrix
#define PARTICLE_TYPE_SCALED_ACTOR 3 // the actor's position, scaled with the actor

// FieldParticleActorStop's mode: the particles already out live on; any other value
// expires them too
#define PARTICLE_STOP_EMITTING 0

// A bank ewait that never runs out
// ParticleBank::worldScale of an unscaled bank
#define FIELD_PARTICLE_SCALE_ONE 0x1000
#define PARTICLE_EWAIT_FOREVER 0x7FFF
// Directions a bank offsets its particles by, one per octant of the camera angle
#define PARTICLE_BANK_DIRECTION_COUNT 8

#define PARTICLE_FLAG_RANDROT(flags) (flags & 0x1)
#define PARTICLE_FLAG_SORT(flags) ((flags >> 1) & 3)
#define PARTICLE_FLAG_TYPE(flags) ((flags >> 4) & 3)
#define PARTICLE_FLAG_RANGE_MODE(flags) ((flags >> 6) & 3)

// The PSX semi-transparency rate (ABR):
// 0: 0.5*Bk + 0.5*Fw
// 1: 1.0*Bk + 1.0*Fw
// 2: 1.0*Bk - 1.0*Fw
// 3: 1.0*Bk + 0.25*Fw
#define PARTICLE_FLAG_COLOR_MODE(flags) ((flags >> 8) & 3)

// Shape of a particle quad: its half extents and centre, and its texture rectangle per corner
typedef struct {
    /* 0x0  */ u_short halfWidth;
    /* 0x2  */ u_short halfHeight;
    /* 0x4  */ u_short centerX;
    /* 0x6  */ u_short centerY;
    /* 0x8  */ u_short u0;
    /* 0xA  */ u_short v0;
    /* 0xC  */ u_short u1;
    /* 0xE  */ u_short v1;
    /* 0x10 */ u_short u2;
    /* 0x12 */ u_short v2;
    /* 0x14 */ u_short u3;
    /* 0x16 */ u_short v3;
} ParticleShape; // Size: 0x18

typedef struct {
    /* 0x0 */ s_char r;
    /* 0x1 */ s_char g;
    /* 0x2 */ s_char b;
    /* 0x3 */ s_char a;
} ParticleColorDelta; // Size: 0x4

typedef struct {
    /* 0x0  */ short active;
    /* 0x2  */ u_short swait; // Delay before particle starts
    /* 0x4  */ u_short ewait; // Duration of particle
    /* 0x6  */ short zRotation;
    /* 0x8  */ VECTOR position;
    /* 0x18 */ VECTOR velocity;
    /* 0x28 */ VECTOR gravity;
    /* 0x38 */ SVECTOR scale;
    /* 0x40 */ SVECTOR scaleDelta;
    /* 0x48 */ CVECTOR color;
    /* 0x4C */ ParticleColorDelta colorDelta;
    /* 0x50 */ POLY_FT4 poly[2];
    /* 0xA0 */ SVECTOR vertices[4];
} ParticlePrimitive; // Size: 0xC0

typedef struct {
    /* 0x0 */ short x;
    /* 0x2 */ short z;
} ParticleBankAngleOffset;

typedef struct {
    /* 0x0   */ undefined16 unk0;
    /* 0x2   */ u_short swait;
    /* 0x4   */ u_short ewait;
    /* 0x6   */ short max;
    /* 0x8   */ int speed;
    /* 0xC   */ SVECTOR pos;
    /* 0x14  */ SVECTOR epos;
    /* 0x1C  */ SVECTOR gravity;
    /* 0x24  */ short speedMultiplier;
    /* 0x26  */ u_short srange;
    /* 0x28  */ u_short erange;
    /* 0x2A  */ u_short flags;
    /* 0x2C  */ ParticlePrimitive* pPrimitives;
    /* 0x30  */ ParticleBankAngleOffset directions[PARTICLE_BANK_DIRECTION_COUNT];
    /* 0x50  */ s16 worldScale; // 4.12: the actor's scaleX for type 3 banks, else 0x1000
    /* 0x52  */ short targetActorID;
    /* 0x54  */ short shape;
    /* 0x56  */ u_short pswait;
    /* 0x58  */ u_short pewait;
    /* 0x5A  */ SVECTOR scale;
    /* 0x62  */ SVECTOR scaleDelta;
    /* 0x6A  */ CVECTOR color;
    /* 0x6E  */ ParticleColorDelta colorDelta;
    /* 0x72  */ s16 modelIndex; // LibGear model and joint that type 1 banks emit from
    /* 0x74  */ s16 jointIndex;
    /* 0x76  */ short rotAngle;
} ParticleBank; // Size: 0x78

typedef struct { 
    ParticleBank banks[8]; 
} ParticleBanks;

extern int g_FieldParticleCurActor;

extern int g_FieldParticleBankIndex;
extern ParticleBank g_FieldDefaultParticleBanks[NUM_PARTICLE_BANKS];

extern short g_FieldParticleActorIDs[NUM_PARTICLES];
extern u_char g_FieldParticleStatuses[NUM_PARTICLES];
extern ParticleBank* g_FieldParticleBanks[NUM_PARTICLES];

// The particle bank the script handlers are filling in, and the settings
// FieldScriptInitializeParticleSystem gives every bank
typedef struct {
    /* 0x00 */ s32 targetActor;
    /* 0x04 */ s32 modeBits;
    /* 0x08 */ s32 modelIndex; // ParticleBank::modelIndex
    /* 0x0C */ s32 jointIndex; // ParticleBank::jointIndex
    /* 0x10 */ s32 bankIndex;
    /* 0x14 */ undefined8 pad14[0xC];
} FieldParticleScript; // Size: 0x20

extern FieldParticleScript g_FieldParticleScript;

// Shared by several field units
extern void FieldParticlesFreeAll(void);

extern void FieldInitializeDefaultParticleBanks(int targetActorID);
extern int FieldInitializeParticleBanks(int actorIndex);
extern void FieldInitializeParticlePrimitive(ParticlePrimitive* pParticle, int nShape, int nTextureMode);
extern void FieldInitializeParticles(void);
extern void FieldParticleActorStop(int actorIndex, int mode);
extern void FieldParticlesTickAndRender(void);

extern void FieldParticleStart(ParticleBank* pParticleBank, ParticlePrimitive* pPrim, int* pTimer);
extern void FieldParticleUpdateAndRender(ParticleBank* pParticleBank, ParticlePrimitive* pPrim, MATRIX* pMatWorldToScreen);

#endif
