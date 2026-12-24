// The model renderer's globals that no header under include/ declares, beside the
// headers for those they do.
#ifndef PORTABLE_MODEL_GLOBALS_H
#define PORTABLE_MODEL_GLOBALS_H

#include "common.h"
#include "system/graphics.h"
#include "system/model.h"

extern u32 g_ModelClipRight;
extern u32 g_ModelClipBottom;
extern void* g_pCurModelLightData;
extern SVECTOR* g_pCurModelNormals;
extern u8 g_NearColor;
extern u8 g_NearColorG;
extern u8 g_NearColorB;

#endif
