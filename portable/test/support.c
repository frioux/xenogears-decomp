// The platform side of portable/ for the differential tests: the game's globals that the
// equivalents use, defined here, and the port.h functions over a copy of PlayStation RAM
// that portable/test/harness.py owns.
#include "portable/model_globals.h"
#include "portable/port.h"

u8* g_PortScratchpad;
u8* g_TestRam;  // 2 MB standing for guest RAM at 0x80000000

u32 PortLinkAddress(const void* p) {
    return (u32)((const u8*)p - g_TestRam) & 0xFFFFFF;
}

SVECTOR* g_pCurModelVertices;
SVECTOR* g_pCurModelNormals;
u32* g_pCurModelOt;
void* g_pCurModelPacket;
void* g_pCurModelLightData;
s32 g_ModelEmittedPacketCount;
s32 g_ModelPolyCount;
s32 g_GfxOTDepthShift;
u32 g_ModelClipRight;
u32 g_ModelClipBottom;
u8 g_NearColor;
u8 g_NearColorG;
u8 g_NearColorB;
