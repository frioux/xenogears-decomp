// Portable BattleProjectVertsToGround: projects n vertices (n at least 1), transformed by
// the GTE rotation and translation already loaded, onto the plane y = 0 along rays from the
// light at g_BattleShadowPlaneNormal. Products are kept to 32 bits. A vertex level with the
// light leaves its pDst entry as it was; vy and pad of pDst are never written. One SVECTOR
// past the end of pSrc was read by the assembly and is not here.
//
// Verified by portable/test/run.py against the retail routine: 1 to 20 vertices, random
// transforms and light positions, including vertices level with the light. The assembler's
// division traps (a zero divisor, -0x80000000 / -1) are the instructions never reached.
#include "portable/gte.h"
#include "portable/battling.h"

// One component of the intersection with y = 0.
static s16 ProjectToGround(s32 point, s32 pointY, s32 light, s32 lightY) {
    s32 numerator = (s32)((u32)point * (u32)lightY - (u32)light * (u32)pointY);
    s32 denominator = (s32)((u32)lightY - (u32)pointY);

    return (s16)((s64)numerator / denominator);
}

void BattleProjectVertsToGround(SVECTOR* pSrc, SVECTOR* pDst, s32 n) {
    s32 lightX = g_BattleShadowPlaneNormal.vx;
    s32 lightY = g_BattleShadowPlaneNormal.vy;
    s32 lightZ = g_BattleShadowPlaneNormal.vz;
    s32 x, y, z;

    do {
        GteLoadVertex(0, pSrc);
        GteCommand(GTE_CMD_MVMVA_RT_V0_TR);
        x = GteReadData(GTE_MAC1);
        y = GteReadData(GTE_MAC2);
        z = GteReadData(GTE_MAC3);
        if (lightY != y) {
            pDst->vx = ProjectToGround(x, y, lightX, lightY);
            pDst->vz = ProjectToGround(z, y, lightZ, lightY);
        }
        pSrc++;
        pDst++;
    } while (--n != 0);
}
