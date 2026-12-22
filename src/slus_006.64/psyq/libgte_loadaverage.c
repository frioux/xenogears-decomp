#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// Psy-Q libgte from LoadAverage12 to LoadAverageCol. MatrixNormal (before it)
// carries one pad word in retail -- the shipped .OBJ pads every function's tail
// to a 16-byte multiple -- so it is the `asm` subsegment at 0x39778 in
// config/slus_006.64.yaml and this file starts at 0x3977C; LoadAverageCol's own
// pad at 0x39A08 ends it and starts psyq/libgte_mulmatrix0.

void LoadAverage12(VECTOR *pVector0, VECTOR *pVector1, long p0, long p1, VECTOR *pOut) {
    long flg;

    gte_lddp(p0);
    gte_ldlvl(pVector0);
    gte_nop();
    gte_gpf12_b();
    gte_stflg_val_gpr(flg);
    gte_lddp(p1);
    gte_ldlvl(pVector1);
    gte_nop();
    gte_gpl12_b();
    gte_stlvl_gpr_stack(pOut);
}

void LoadAverage0(VECTOR *pVector0, VECTOR *pVector1, long p0, long p1, VECTOR *pOut) {
    long flg;

    gte_lddp(p0);
    gte_ldlvl(pVector0);
    gte_nop();
    gte_gpf0_b();
    gte_stflg_val_gpr(flg);
    gte_lddp(p1);
    gte_ldlvl(pVector1);
    gte_nop();
    gte_gpl0_b();
    gte_stlvl_gpr_stack(pOut);
}

void LoadAverageShort12(SVECTOR *pVector0, SVECTOR *pVector1, long p0, long p1, SVECTOR *pOut) {
    long flg;

    gte_ldv3_gpr(pVector0);
    gte_lddp_v3_gpr(p0);
    gte_nop();
    gte_gpf12_b();
    gte_ldv3_gpr(pVector1);
    gte_stflg_val_gpr(flg);
    gte_lddp_v3_gpr(p1);
    gte_nop();
    gte_gpl12_b();
    gte_stsv_gpr_stack(pOut);
}


void LoadAverageShort0(SVECTOR *pVector0, SVECTOR *pVector1, long p0, long p1, SVECTOR *pOut) {
    long flg;

    gte_ldv3_gpr(pVector0);
    gte_lddp_v3_gpr(p0);
    gte_nop();
    gte_gpf0_b();
    gte_ldv3_gpr(pVector1);
    gte_stflg_val_gpr(flg);
    gte_lddp_v3_gpr(p1);
    gte_nop();
    gte_gpl0_b();
    gte_stsv_gpr_stack(pOut);
}


// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_loadaverage", LoadAverageByte);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_loadaverage", LoadAverageCol);
