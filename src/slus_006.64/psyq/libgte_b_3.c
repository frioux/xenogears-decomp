#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// Psy-Q libgte from LocalLight to AverageSZ4. SetGeomScreen (before it) and
// AverageSZ4 (after it) are padded to 16 bytes in the shipped .OBJ, so their
// pads at 0x3A958 and 0x3AB30 are `asm` subsegments in config/slus_006.64.yaml,
// and this file covers 0x3A95C-0x3AB30 with psyq/libgte_b_4 after it.

// The libgte object in this binary was built with the one-nop INLINE_C.H
// revision; include/psyq/inline_c.h is 4.3's two-nop one, so the _b form plus
// an explicit gte_nop() is what the original emitted.
void LocalLight(SVECTOR *pNormal, VECTOR *pOut) {
    gte_ldv0(pNormal);
    gte_nop();
    gte_ll_b();
    gte_stlvl(pOut);
}

void DpqColor(CVECTOR *pColor, long p, CVECTOR *pColorOut) {
    gte_ldrgb(pColor);
    gte_lddp(p);
    gte_nop();
    gte_dpcs_b();
    gte_strgb(pColorOut);
}

void NormalColor(SVECTOR *pNormal, CVECTOR *pColorOut) {
    gte_ldv0(pNormal);
    gte_nop();
    gte_ncs_b();
    gte_strgb(pColorOut);
}


void NormalColor3(SVECTOR *pNormal0, SVECTOR *pNormal1, SVECTOR *pNormal2, CVECTOR *pColorOut0, CVECTOR *pColorOut1,
                  CVECTOR *pColorOut2) {
    gte_ldv3(pNormal0, pNormal1, pNormal2);
    gte_nop();
    gte_nct_b();
    gte_strgb3_gpr_stack(pColorOut0, pColorOut1, pColorOut2);
}


void NormalColorDpq(SVECTOR *pNormal, CVECTOR *pColor, long p, CVECTOR *pColorOut) {
    gte_ldv0(pNormal);
    gte_ldrgb(pColor);
    gte_lddp_a2(p);
    gte_nop();
    gte_ncds_b();
    gte_strgb(pColorOut);
}


void NormalColorDpq3(SVECTOR *pNormal0, SVECTOR *pNormal1, SVECTOR *pNormal2, CVECTOR *pColor, long p,
                     CVECTOR *pColorOut0, CVECTOR *pColorOut1, CVECTOR *pColorOut2) {
    gte_ldv3(pNormal0, pNormal1, pNormal2);
    gte_ldrgb(pColor);
    gte_lddp_stack(p);
    gte_nop();
    gte_ncdt_b();
    gte_strgb3_stack(pColorOut0, pColorOut1, pColorOut2);
}


void NormalLightCol(SVECTOR *pNormal, CVECTOR *pColor, CVECTOR *pColorOut) {
    gte_ldv0(pNormal);
    gte_ldrgb(pColor);
    gte_nop();
    gte_nccs_b();
    gte_strgb(pColorOut);
}

void NormalColorCol3(SVECTOR *pNormal0, SVECTOR *pNormal1, SVECTOR *pNormal2, CVECTOR *pColor, CVECTOR *pColorOut0,
                     CVECTOR *pColorOut1, CVECTOR *pColorOut2) {
    gte_ldv3(pNormal0, pNormal1, pNormal2);
    gte_ldrgb(pColor);
    gte_nop();
    gte_ncct_b();
    gte_strgb3_stack(pColorOut0, pColorOut1, pColorOut2);
}


void ColorDpq(VECTOR *pLight, CVECTOR *pColor, long p, CVECTOR *pColorOut) {
    gte_ldlvl(pLight);
    gte_ldrgb(pColor);
    gte_lddp_a2(p);
    gte_nop();
    gte_cdp_b();
    gte_strgb(pColorOut);
}


void ColorCol(VECTOR *pLight, CVECTOR *pColor, CVECTOR *pColorOut) {
    gte_ldlvl(pLight);
    gte_ldrgb(pColor);
    gte_nop();
    gte_cc_b();
    gte_strgb(pColorOut);
}

long AverageSZ3(void) {
    long otz;

    gte_avsz3_b();
    gte_stotz_val(otz);
    return otz;
}

long AverageSZ4(void) {
    long otz;

    gte_avsz4_b();
    gte_stotz_val(otz);
    return otz;
}

