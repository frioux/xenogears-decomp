#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// The tail of Psy-Q libgte from RotTransSV on. Lzc (the function before it)
// carries one pad word in retail -- the shipped .OBJ pads every function's tail
// to a 16-byte multiple -- and it is the `asm` subsegment at 0x3AD48 in
// config/slus_006.64.yaml, which this file starts after at 0x3AD4C.

void RotTransSV(SVECTOR *pVector, SVECTOR *pOut, long *flag) {
    long f;

    gte_ldv0(pVector);
    gte_nop();
    gte_mvmva_b(1, 0, 0, 0, 0);
    gte_stsv(pOut);
    gte_stflg_val(f);
    *flag = f;
}

SVECTOR *SquareSS12(SVECTOR *pVector, SVECTOR *pOut) {
    gte_ldsv(pVector);
    gte_nop();
    gte_sqr12_b();
    gte_stsv(pOut);
    return pOut;
}

SVECTOR *SquareSS0(SVECTOR *pVector, SVECTOR *pOut) {
    gte_ldsv(pVector);
    gte_nop();
    gte_sqr0_b();
    gte_stsv(pOut);
    return pOut;
}

VECTOR *SquareSL12(SVECTOR *pVector, VECTOR *pOut) {
    gte_ldsv(pVector);
    gte_nop();
    gte_sqr12_b();
    gte_stlvl(pOut);
    return pOut;
}

VECTOR *SquareSL0(SVECTOR *pVector, VECTOR *pOut) {
    gte_ldsv(pVector);
    gte_nop();
    gte_sqr0_b();
    gte_stlvl(pOut);
    return pOut;
}
