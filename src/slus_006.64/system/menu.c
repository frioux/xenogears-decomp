#include "common.h"
#include "psyq/libgte.h"
#include "system/controller.h"
#include "system/menu.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/font.h"
#include "system/kernel.h"
#include "main/main.h"
#include "system/memory_map.h"
#include "psyq/libetc.h"
#include "psyq/memory.h"

// Debug menu state shared with the menu overlays
extern char* g_MenuOverlayNames[];  // Per-overlay name tables, one entry per overlay
extern void* g_MenuGearShopHeapAnchorBlock;
extern void* g_MenuGearShopHeapReserve;

// Menu overlay entry points, loaded at MENU_LOAD_ADDR (config/overlay_entries.slus_006.64.txt)
extern void MenuOverlayMain(void);
extern void MemberChangeMenuMain(void);
extern void NameEntryMain(void);
extern void ShopMenuMain(void);
extern void GearShopMenuMain(void);

void MenuInitializeGfxEnvironment(GfxEnvironment* pGfxEnv) {
    pGfxEnv->drawEnv.dtd = 1;
    pGfxEnv->dispEnv.screen.y = 10;
    pGfxEnv->dispEnv.screen.w = 256;
    pGfxEnv->drawEnv.isbg = 0;
    pGfxEnv->drawEnv.r0 = 0;
    pGfxEnv->drawEnv.g0 = 0;
    pGfxEnv->drawEnv.b0 = 0;
    pGfxEnv->dispEnv.screen.x = 0;
    pGfxEnv->dispEnv.screen.h = 216;
}

void MenuInitializeGfxEnvironments(void) {
    SetGeomOffset(MENU_SCREEN_CENTER_X, MENU_SCREEN_CENTER_Y);
    SetGeomScreen(0x200);
    SetDefDispEnv(&g_Menu->gfxEnvs[0].dispEnv, 0, MENU_SCREEN_HEIGHT, MENU_SCREEN_WIDTH, MENU_SCREEN_HEIGHT);
    SetDefDrawEnv(&g_Menu->gfxEnvs[0].drawEnv, 0, 0, MENU_SCREEN_WIDTH, MENU_SCREEN_HEIGHT);
    SetDefDispEnv(&g_Menu->gfxEnvs[1].dispEnv, 0, 0, MENU_SCREEN_WIDTH, MENU_SCREEN_HEIGHT);
    SetDefDrawEnv(&g_Menu->gfxEnvs[1].drawEnv, 0, MENU_SCREEN_HEIGHT, MENU_SCREEN_WIDTH, MENU_SCREEN_HEIGHT);
    MenuInitializeGfxEnvironment(&g_Menu->gfxEnvs[0]);
    MenuInitializeGfxEnvironment(&g_Menu->gfxEnvs[1]);
}

void MenuInitializeCamera(void) {
    g_Menu->translation.vz = 0x800;
    g_Menu->cameraPosition.vz = 0x800;
    g_Menu->rotation.vz = 0;
    g_Menu->rotation.vy = 0;
    g_Menu->rotation.vx = 0;
    g_Menu->translation.vy = 0;
    g_Menu->translation.vx = 0;
    g_Menu->modelRotation.vz = 0;
    g_Menu->modelRotation.vy = 0;
    g_Menu->modelRotation.vx = 0;
    g_Menu->cameraPosition.vy = 0;
    g_Menu->cameraPosition.vx = 0;
    g_Menu->unk2E8 = 1;
    g_Menu->transitionEffectState = 0;
}

void MenuProcessControllerInput(void) {
    u_char input = MENU_INPUT_IDLE;
    if (ControllerIsStateStackFull() != 0) {
        ControllerResetState();
        g_Menu->input = input;
        return;
    }
    while (ControllerPopState()) {
        if (g_C1ButtonStatePressRepeat & CTRL_BTN_RIGHT) {
            input = MENU_INPUT_RIGHT;
            break;
        }
        if (g_C1ButtonStatePressRepeat & CTRL_BTN_DOWN) {
            input = MENU_INPUT_DOWN;
            break;
        }
        if (g_C1ButtonStatePressRepeat & CTRL_BTN_LEFT) {
            input = MENU_INPUT_LEFT;
            break;
        }
        if (g_C1ButtonStatePressRepeat & CTRL_BTN_UP) {
            input = MENU_INPUT_UP;
            break;
        }
        if (g_C1ButtonStatePressRepeat & CTRL_BTN_CIRCLE) {
            input = MENU_INPUT_CONFIRM;
            break;
        }
        if (g_C1ButtonStatePressRepeat & CTRL_BTN_SELECT) {
            input = MENU_INPUT_SELECT;
            g_Menu->debuggerEnabled = g_Menu->debuggerEnabled == 0;
            break;
        }
        if (g_C1ButtonStatePressRepeat & CTRL_BTN_L1) {
            if (g_Menu->debuggerPage) {
                g_Menu->debuggerPage -= 1;
            }
            break;
        }
        if (g_C1ButtonStatePressRepeat & CTRL_BTN_L2) {
            g_Menu->debuggerPage += 1;
            break;
        }
    }
    g_Menu->input = input;
}

void MenuUpdateAndRender(void) {
    GfxEnvironment* pNextGfxEnv;

    MenuProcessControllerInput();

    // Rotate the graphics environment
    pNextGfxEnv = &g_Menu->gfxEnvs[0];
    if (g_Menu->pGfxEnv == &g_Menu->gfxEnvs[0]) {
        pNextGfxEnv = &g_Menu->gfxEnvs[1];
    }
    g_Menu->pGfxEnv = pNextGfxEnv;

    g_Menu->renderContext = g_Menu->renderContext == 0;
    ClearOTagR(g_Menu->pGfxEnv->ot, MENU_OT_SIZE);
    if (*g_DebuggerState != -1) {
        if (g_Menu->debuggerEnabled) {
            // debuggerPage is volatile for MenuProcessControllerInput's sake only; the
            // original read it plainly here
            HeapDebugDump(3, *(u_char*)&g_Menu->debuggerPage, 0xF,
                          HEAP_DEBUG_PRINT_ADDRESS | HEAP_DEBUG_PRINT_SIZE | HEAP_DEBUG_PRINT_GETADD |
                              HEAP_DEBUG_PRINT_CONTENTS | HEAP_DEBUG_PRINT_TOTAL_FREE_SIZE);
        }
        if (*g_DebuggerState != -1) {
            FontDrawLetters(g_Menu->pGfxEnv->ot);
        }
    }
    DrawSync(0);
    VSync(0);
    PutDrawEnv(&g_Menu->pGfxEnv->drawEnv);
    PutDispEnv(&g_Menu->pGfxEnv->dispEnv);
    DrawOTag(&g_Menu->pGfxEnv->ot[MENU_OT_SIZE - 1]);
}

void MenuExecute(void) {
    int nMenuIndex;
    int nSubIndex;
    u_char bShouldContinue;
    void* pResources;
    void* pDebugData;
    void* pBlockReserve;
    void* pOverlayReserve;

    nMenuIndex = 0;
    nSubIndex = 0;
    bShouldContinue = 1;

    if (g_MenuDebugEnabled) {
        // Debug screen: pick a menu overlay and a sub-parameter, then run it
        do {
            FontPrintf("\n\n     Menu=(%d)%s\n", nMenuIndex, g_MenuOverlayNames[nMenuIndex]);
            if (nMenuIndex < MENU_OVERLAY_SHOP) {
                if (nSubIndex < MAX_GAME_CHARACTERS) {
                    FontPrintf("\n\n     Chr =(%d)\n", nSubIndex);
                } else {
                    FontPrintf("\n\n     Robo =(%d)\n", nSubIndex - MAX_GAME_CHARACTERS);
                }
            } else {
                FontPrintf(nMenuIndex != MENU_OVERLAY_DISC_CHANGE ? "\n\n     ShopNo =(%d)\n" : "\n\n     CdNo =(%d)\n", nSubIndex);
            }

            switch (g_Menu->input) {
                case MENU_INPUT_CONFIRM:
                    bShouldContinue = 0;
                    break;
                case MENU_INPUT_RIGHT:
                    nMenuIndex += 1;
                    nSubIndex = 0;
                    if (nMenuIndex >= MENU_OVERLAY_COUNT) {
                        nMenuIndex = 0;
                    }
                    break;
                case MENU_INPUT_LEFT:
                    nMenuIndex -= 1;
                    nSubIndex = 0;
                    if (nMenuIndex < 0) {
                        nMenuIndex = MENU_OVERLAY_COUNT - 1;
                    }
                    break;
                case MENU_INPUT_UP:
                    if (nMenuIndex < MENU_OVERLAY_SHOP) {
                        nSubIndex += 1;
                        if (nSubIndex >= MAX_GAME_CHARACTERS + MAX_GAME_GEARS) {
                            nSubIndex = 0;
                        }
                    } else if (nMenuIndex == MENU_OVERLAY_DISC_CHANGE) {
                        nSubIndex = !nSubIndex;
                    } else {
                        nSubIndex += 1;
                    }
                    break;
                case MENU_INPUT_DOWN:
                    nSubIndex -= 1;
                    if (nSubIndex < 0) {
                        if (nMenuIndex < MENU_OVERLAY_SHOP) {
                            nSubIndex = MAX_GAME_CHARACTERS + MAX_GAME_GEARS - 1;
                        } else if (nMenuIndex != MENU_OVERLAY_DISC_CHANGE) {
                            nSubIndex = 255;
                        } else {
                            nSubIndex = !nSubIndex;
                        }
                    }
                    break;
            }

            MenuUpdateAndRender();
        } while (bShouldContinue);

        g_MenuOverlayIndex = nMenuIndex;
        g_ShopIndex = nSubIndex;
        g_Menu->gfxEnvs[0].drawEnv.isbg = 0;
        g_Menu->gfxEnvs[1].drawEnv.isbg = 0;
        SetDispMask(0);
        g_Menu->pGfxEnv = &g_Menu->gfxEnvs[1];
        SetDispMask(1);
    }

    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
    if (g_MenuDebugEnabled) {
        g_GameState.gold = 999999999;
        HeapChangeCurrentUser(HEAP_USER_HIG, NULL);
        pResources = HeapAlloc(ArchiveDecodeAlignedSize(MENU_ARCHIVE_RESOURCES), 0);
        g_MenuResourcesFile = pResources;
        ArchiveReadFileToBuffer(MENU_ARCHIVE_RESOURCES, pResources, 0, CdlModeSpeed);
        ArchiveCdDataSync(0);
        if (g_MenuOverlayIndex == MENU_OVERLAY_GEAR_SHOP) {
            ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
            pDebugData = HeapAlloc(4, 1);
            g_MenuGearShopHeapAnchorBlock = pDebugData;
            // Reserve the rest of the heap, up to the top of memory
            g_MenuGearShopHeapReserve = HeapAlloc((u32)pDebugData - LIB_GEAR_LOAD_ADDR, 1);
            ArchiveReadFileToBuffer(0x6B9, (void*)LIB_GEAR_LOAD_ADDR, 0, CdlModeSpeed);
            ArchiveCdDataSync(0);
            ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
            g_MenuGfxEnvOtBuffer0[0] = HeapAlloc(0x4000, 0);
            g_MenuGfxEnvOtBuffer0[1] = HeapAlloc(0x4000, 0);
        }
        // Reserve the rest of the heap, up to where the menu overlay is loaded
        pBlockReserve = HeapAlloc(4, 1);
        pOverlayReserve = HeapAlloc((u32)pBlockReserve - MENU_LOAD_ADDR, 1);
        ArchiveReadFileToBuffer(g_MenuOverlayIndex + 5, (void*)MENU_LOAD_ADDR, 0, CdlModeSpeed);
        ArchiveCdDataSync(0);
    }

    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
    switch (g_MenuOverlayIndex) {
        case MENU_OVERLAY_MAIN:
            MenuOverlayMain();
            break;
        case MENU_OVERLAY_MEMBER_CHANGE:
            MemberChangeMenuMain();
            break;
        case MENU_OVERLAY_NAME_ENTRY:
            NameEntryMain();
            break;
        case MENU_OVERLAY_SHOP:
            ShopMenuMain();
            break;
        case MENU_OVERLAY_LOAD_GAME:
        case MENU_OVERLAY_DISC_CHANGE:
            MenuOverlayMain();
            ChangeGameState(GAME_STATE_FIELD);
            break;
        case MENU_OVERLAY_GEAR_SHOP:
            GearShopMenuMain();
            break;
    }

    if (g_MenuDebugEnabled) {
        HeapFree(pBlockReserve);
        HeapFree(pOverlayReserve);
        if (g_MenuOverlayIndex == MENU_OVERLAY_GEAR_SHOP) {
            HeapFree(g_MenuGearShopHeapAnchorBlock);
            HeapFree(g_MenuGearShopHeapReserve);
            HeapFree(g_MenuGfxEnvOtBuffer0[0]);
            HeapFree(g_MenuGfxEnvOtBuffer0[1]);
        }
        g_MenuDebugEnabled = 1;
        MainLoop(0);
    }
}

// Before calling this, it's expected that the caller have loaded the correct
// menu overlay to the correct address (MENU_LOAD_ADDR).
void MenuMain() {
    g_Menu = HeapAlloc(sizeof(SystemMenu), 0);
    bzero(g_Menu, sizeof(SystemMenu));
    g_Menu->input = MENU_INPUT_IDLE;
    HeapChangeCurrentUser(HEAP_USER_HIG, NULL);
    g_Menu->pGfxEnv = &g_Menu->gfxEnvs[1];
    g_Menu->debuggerEnabled = 0;
    g_Menu->debuggerPage = 1;
    g_Menu->idleFrameCount = 0;
    g_Menu->shouldDrawMenu = FALSE;
    MenuInitializeGfxEnvironments();
    if (g_MenuDebugEnabled) {
        g_Menu->gfxEnvs[0].drawEnv.isbg = 1;
        g_Menu->gfxEnvs[1].drawEnv.isbg = 1;
    }
    MenuInitializeCamera();
    VSync(0);
    PutDrawEnv(&g_Menu->gfxEnvs[0].drawEnv);
    PutDrawEnv(&g_Menu->gfxEnvs[1].drawEnv);
    PutDispEnv(&g_Menu->gfxEnvs[0].dispEnv);
    PutDispEnv(&g_Menu->gfxEnvs[1].dispEnv);
    SetDispMask(1);

    // This call takes over control flow and runs the loaded menu until it returns
    MenuExecute();

    g_MenuDebugEnabled = 1;
}

// Model data that lives in .text, used by the battle overlay's slot marker.
// The 3D marker of a battle slot: an untextured model in the Psy-Q TMD format (file header,
// object header, primitive records with their own colours, vertices, normals). It is data that
// lies in .text. BattleStartSlotMarker (src/battle/main/misc32.c) reads the object header as a
// BattleModelFrame and builds the marker's GPU packets; BattleDrawSlotMarker draws them.
INCLUDE_ASSET(.text, function, g_BattleSlotMarkerModel, "disc/SLUS_006.64", 0xCF6C, 0x170)
