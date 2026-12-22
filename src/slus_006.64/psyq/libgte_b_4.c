#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// Psy-Q libgte from LightColor to Lzc. AverageSZ4 (the function before it)
// carries three pad words in retail -- the shipped .OBJ pads every function's
// tail to a 16-byte multiple -- and they are the `asm` subsegment at 0x3AB30 in
// config/slus_006.64.yaml, which this file starts after at 0x3AB3C; Lzc's own
// pad word at 0x3AD48 ends it and starts psyq/libgte_b_4_b.

void LightColor(VECTOR *pLocalLight, VECTOR *pOut) {
    gte_ldlvl(pLocalLight);
    gte_nop();
    gte_lc_b();
    gte_stlvl(pOut);
}

void DpqColorLight(VECTOR *pLight, CVECTOR *pColor, long p, CVECTOR *pColorOut) {
    gte_ldlvl(pLight);
    gte_ldrgb(pColor);
    gte_lddp_a2(p);
    gte_nop();
    gte_dpcl_b();
    gte_strgb(pColorOut);
}


void DpqColor3(CVECTOR *pColor0, CVECTOR *pColor1, CVECTOR *pColor2, long p, CVECTOR *pColorOut0,
               CVECTOR *pColorOut1, CVECTOR *pColorOut2) {
    gte_ldrgb3(pColor0, pColor1, pColor2);
    gte_lddp(p);
    gte_nop();
    gte_dpct_b();
    gte_strgb3_stack(pColorOut0, pColorOut1, pColorOut2);
}

void Intpl(VECTOR *pVector, long p, CVECTOR *pColorOut) {
    gte_ldlvl(pVector);
    gte_lddp(p);
    gte_nop();
    gte_intpl_b();
    gte_strgb(pColorOut);
}

VECTOR *Square12(VECTOR *pVector, VECTOR *pOut) {
    gte_ldlvl(pVector);
    gte_nop();
    gte_sqr12_b();
    gte_stlvnl_gpr(pOut);
    return pOut;
}


VECTOR *Square0(VECTOR *pVector, VECTOR *pOut) {
    gte_ldlvl(pVector);
    gte_nop();
    gte_sqr0_b();
    gte_stlvnl_gpr(pOut);
    return pOut;
}


long AverageZ3(long sz0, long sz1, long sz2) {
    long otz;

    gte_ldsz3(sz0, sz1, sz2);
    gte_nop();
    gte_avsz3_b();
    gte_stotz_val(otz);
    return otz;
}

long AverageZ4(long sz0, long sz1, long sz2, long sz3) {
    long otz;

    gte_ldsz4(sz0, sz1, sz2, sz3);
    gte_nop();
    gte_avsz4_b();
    gte_stotz_val(otz);
    return otz;
}

void OuterProduct12(VECTOR *pVector0, VECTOR *pVector1, VECTOR *pOut) {
    gte_stR11R22R33();
    gte_ldopv1(pVector0);
    gte_ldopv2(pVector1);
    gte_nop();
    gte_op12_b();
    gte_stlvnl(pOut);
    gte_ldR11R22R33();
}

void OuterProduct0(VECTOR *pVector0, VECTOR *pVector1, VECTOR *pOut) {
    gte_stR11R22R33();
    gte_ldopv1(pVector0);
    gte_ldopv2(pVector1);
    gte_nop();
    gte_op0_b();
    gte_stlvnl(pOut);
    gte_ldR11R22R33();
}

long Lzc(long data) {
    long lzcr;

    gte_ldlzc(data);
    gte_nop();
    gte_nop();
    gte_stlzc_val(lzcr);
    return lzcr;
}
