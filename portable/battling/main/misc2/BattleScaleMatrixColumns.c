// Portable BattleScaleMatrixColumns: multiplies the three columns of pMatrix's 3x3 part by
// pScale->vx, vy and vz in 4.12 fixed point, in place, saturating to s16. Like the
// assembly it leaves the GTE's rotation matrix holding the unscaled pMatrix. (IR1-3 and
// MAC1-3, which the assembly also changed, are not touched.)
//
// Verified by portable/test/run.py against the retail routine: random matrices and scales,
// large enough to saturate, comparing the result and the GTE rotation registers.
#include "portable/gte.h"

static s16 ScaleElement(s16 element, s16 scale) {
    int value = (element * scale) >> 12;

    return value < -0x8000 ? -0x8000 : value > 0x7FFF ? 0x7FFF : value;
}

void BattleScaleMatrixColumns(MATRIX* pMatrix, SVECTOR* pScale) {
    const u32* pWords = (const u32*)pMatrix->m;
    int i;

    for (i = 0; i < 5; i++) {
        GteWriteControl(GTE_RT + i, pWords[i]);
    }
    for (i = 0; i < 3; i++) {
        pMatrix->m[i][0] = ScaleElement(pMatrix->m[i][0], pScale->vx);
        pMatrix->m[i][1] = ScaleElement(pMatrix->m[i][1], pScale->vy);
        pMatrix->m[i][2] = ScaleElement(pMatrix->m[i][2], pScale->vz);
    }
}
