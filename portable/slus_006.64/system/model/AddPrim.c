// Portable AddPrim* (src/slus_006.64/system/model/AddPrim*.s): one routine per primitive
// type, linking a primitive at the head of an ordering table entry like addPrim and writing
// its length in words into the tag, so that the caller needs no setlen. The entry's top
// byte must be 0 (it is ORed into the length).
//
// Verified by portable/test/run.py against all of the retail routines: random entries and
// primitives.
#include "common.h"
#include "portable/port.h"

#define ADD_PRIM(name, words)                        \
    void name(void* pOt, void* pPrim) {              \
        LinkPrim((u32*)pOt, (u32*)pPrim, (words));   \
    }

static void LinkPrim(u32* pEntry, u32* pTag, u32 words) {
    u32 next = *pEntry;

    *pEntry = PortLinkAddress(pTag);
    *pTag = next | words << 24;
}

ADD_PRIM(AddPrimLineF2, 3)
ADD_PRIM(AddPrimLineF3, 5)
ADD_PRIM(AddPrimLineF4, 6)
ADD_PRIM(AddPrimLineG2, 4)
ADD_PRIM(AddPrimLineG3, 7)
ADD_PRIM(AddPrimLineG4, 9)
ADD_PRIM(AddPrimPolyF3, 4)
ADD_PRIM(AddPrimPolyF4, 5)
ADD_PRIM(AddPrimPolyFT3, 7)
ADD_PRIM(AddPrimPolyFT4, 9)
ADD_PRIM(AddPrimPolyG3, 6)
ADD_PRIM(AddPrimPolyG4, 8)
ADD_PRIM(AddPrimPolyGT3, 9)
ADD_PRIM(AddPrimPolyGT4, 11)
ADD_PRIM(AddPrimSprt, 4)
ADD_PRIM(AddPrimSprt16, 3)
ADD_PRIM(AddPrimSprt8, 3)
ADD_PRIM(AddPrimTile, 3)
ADD_PRIM(AddPrimTile1, 2)
ADD_PRIM(AddPrimTile16, 2)
ADD_PRIM(AddPrimTile8, 2)
