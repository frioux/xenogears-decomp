#ifndef _XENO_MENU_RESOURCE_POLYS_H
#define _XENO_MENU_RESOURCE_POLYS_H

#include "system/menu_resources.h"

// Not in system/graphics.h beside its two siblings: the shop and gear shop menus call it
// without a declaration, and one in scope changes their code.
extern s32 MenuResourceBuildScaledPolys(MenuResourceDirectory* dir, u32 index, POLY_FT4* pPrims, s32 context, s32 posX, s32 posY, s32 size);

#endif
