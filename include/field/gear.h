#ifndef _XENO_FIELD_GEAR_H
#define _XENO_FIELD_GEAR_H

// The lib_gear overlay's functions the field calls to load, pose and draw gear models

#include "common.h"
#include "psyq/libgte.h"

extern void LibGearCreateModel(s32 modelSlot, u16 flags, void* pSource, void* pArchive, s16 texX, s16 texY, s16 clutX, s16 clutY, SVECTOR* pPosition);
extern void LibGearFreeModel(s32 modelIndex);
extern void LibGearGetJointMatrix(MATRIX* pMatrix, void* pUnused, int modelSlot, int jointIndex);
extern void LibGearRenderFrame(MATRIX* pViewMatrix, MATRIX* pLightMatrix, u_long* pOT, s32 packetIndex, s32 frameSkip);
extern void LibGearSetDirectKeyframes(u32 isEnabled);
extern void LibGearSetModelAnimation(u16 modelIndex, u16 bits, s32 animId);
extern void LibGearShutdown(void);

#endif
