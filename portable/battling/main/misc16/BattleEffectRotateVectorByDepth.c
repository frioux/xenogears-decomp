// Portable BattleEffectRotateVectorByDepth: rotates pIn by the matrix in the GTE rotation
// registers and scales the result by scale (4.12, its low 16 bits), saturating to s16;
// pOut->pad is not written. The rotated components are taken from MAC1-3 and their low 16
// bits kept, so a rotation that leaves s16 range wraps before the scale (the retail header
// says it saturates). No call to it is found in the game.
//
// Verified by portable/test/run.py against the retail routine: random matrices and vectors,
// comparing the output and the GTE data registers it leaves (IR1-3, MAC1-3, RGB FIFO).
#include "portable/gte.h"

void BattleEffectRotateVectorByDepth(SVECTOR* pIn, SVECTOR* pOut, s32 scale) {
    int i;

    GteLoadVertex(0, pIn);
    GteWriteData(GTE_IR0, scale);
    GteCommand(GTE_CMD_MVMVA_RT_V0);
    for (i = 0; i < 3; i++) {
        GteWriteData(GTE_IR1 + i, GteReadData(GTE_MAC1 + i));
    }
    GteCommand(GTE_CMD_GPF12);
    pOut->vx = GteReadData(GTE_IR1);
    pOut->vy = GteReadData(GTE_IR2);
    pOut->vz = GteReadData(GTE_IR3);
}
