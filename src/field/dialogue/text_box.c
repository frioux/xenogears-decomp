#include "common.h"
#include "main/game.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/script_vm.h"
#include "field/text_box.h"
#include "field/world.h"
#include "field/state.h"

// ActorData::faceId while the actor has no portrait face.
#define FIELD_FACE_ID_NONE 0xFF
// g_FieldRequestCode while no field request is pending.
#define FIELD_REQUEST_CODE_NONE 0xFF
// ActorData::dialogCursorPosition while the box uses the script's column range.
#define FIELD_DIALOG_CURSOR_NONE 0xFF

extern s32 g_FieldPartyActorSlots[MAX_PARTY_MEMBERS];
extern s32 D_8005A448[];
extern s32 D_8005A44C;
extern s32 g_FieldCurActorIndex;

void FieldScriptVMHandlerWaitForTextBoxClose(void) {
    int nTextBoxIndex;
    u32 lowerFlags;
    u32 upperFlags;

    // Check if there's no visible textbox owned by current actor
    if (FieldTextBoxFindCurrentActorTextBox(&nTextBoxIndex) == -1) {
        g_FieldScriptMaxInstructionCount += 8;
        FieldScriptMemoryWriteU16(0x14, g_FieldScriptVMCurActor->dialogCursorPosition);
        g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
        return;
    }
    
    if (g_FieldActors[g_FieldTextBoxes[nTextBoxIndex].talkingActorID].pActorData->flags & 0x200) {
        upperFlags = g_FieldScriptVMCurActor->dialogFlags >> 0x10;
        if (g_FieldScriptVMCurActor->dialogFlags >> 0x10 == 0) {
            lowerFlags = g_FieldScriptVMCurActor->dialogFlags & 0xFFFF;
        } else {
            lowerFlags = upperFlags & 0xFFFF;
        }
        
        if (!(lowerFlags & 0x1)) {
            if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x12 != 7) {
                FieldScriptVMHandlerEndScript();
            }
            g_FieldTextBoxes[nTextBoxIndex].status = 0;
        }
    }
    g_FieldScriptVMStopFlag = 1;
}

extern int SystemStringGetUnk6B(FieldTextBoxString* pString);
extern void SystemStringSetColor(FieldTextBoxString* pString, u8 red, u8 green, u8 blue);

#define TEXT_BOX_STRING(index) (&g_FieldTextBoxes[index].string)

// Script command: lay out the cursor columns of the text box from the script byte.
void FieldScriptVMHandlerSetTextBoxChoiceLines(void) {
    int index;
    u8 columns;

    if (FieldTextBoxFindCurrentActorTextBox(&index) == 0) {
        g_FieldScriptMaxInstructionCount += 8;

        if (SystemStringGetUnk6B(TEXT_BOX_STRING(index)) == 1 ||
            (TEXT_BOX_STRING(index)->unk84 != 0 && TEXT_BOX_STRING(index)->unk6C != 0)) {
            g_FieldTextBoxes[index].cursor.visibility = 0;
            g_FieldScriptVMCurActor->dialogCursorPosition = FIELD_DIALOG_CURSOR_NONE;
            columns = SCRIPT_READ_U8_REL(1);
            g_FieldTextBoxes[index].cursor.startPosition = columns >> 4;
            g_FieldTextBoxes[index].cursor.maxPosition = (SCRIPT_READ_U8_REL(1) & 0xF) - (columns >> 4) + 1;
            g_FieldTextBoxes[index].cursor.curPosition = 0;

            SystemStringSetColor(TEXT_BOX_STRING(index), 0xEF, 0x1E, 0xF0);
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        }
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    }

    g_FieldScriptVMStopFlag = 1;
}

s32 FieldCheckActorFacingCamera(void) {
    return ((g_FieldScriptVMCurActor->direction - (FieldGetCameraDirection() & 0xffff)) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) < 5;
}

// Reset text box?
void FieldScriptVMHandlerCloseTextBoxOrClearDialogParams(void) {
    int index;
    
    if (SCRIPT_READ_U8_REL(1) == 0) {
        if (FieldTextBoxFindCurrentActorTextBox(&index) == 0) {
            g_FieldTextBoxes[index].status = 0;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        } else {
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        }
    } else {
        g_FieldScriptVMCurActor->dialogPixelWidth = 0;
        g_FieldScriptVMCurActor->dialogPixelHeight = 0;
        g_FieldScriptVMCurActor->dialogWidth = 0;
        g_FieldScriptVMCurActor->dialogHeight = 0;
        g_FieldScriptVMCurActor->dialogFlags = 0;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    }
    g_FieldScriptVMStopFlag = 1;
}

// modifies the face id.. is this changing out the portrait?
void FieldScriptVMHandlerOpenTextBoxWithActorFace(void) {
    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        g_FieldScriptVMCurActor->faceId = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData->faceId;
        FieldScriptVMHandlerOpenTextBoxForActor();
        return;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerOpenTextBoxForActor(void) {
    u32 nActorIndex;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        nActorIndex = FieldScriptVMGetActorIndex(1);
        g_FieldScriptVMCurActor->scriptInstructionPointer++;
        if (FieldTextBoxOpen(nActorIndex, 0) == -1) {
            g_FieldScriptVMCurActor->scriptInstructionPointer--;
        }
        return;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerOpenTextBoxMode0(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, 0);
}

void FieldScriptVMHandlerOpenTextBoxMode1(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, 1);
}

void FieldScriptVMHandlerOpenTextBoxMode2(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, 2);
}

void FieldScriptVMHandlerOpenTextBoxMode3(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, 3);
}

int FieldTextBoxCheckPortraitIdAvailable(int targetId);
extern s32 ArchiveCdDataSync(s32 arg0);
extern u32 ArchiveDecodeAlignedSize(u32 entryIndex);
extern void ArchiveStartStreamQueue(void* pRequest, s32 arg1, s32 arg2);
extern void FieldLoadTIMWithClut(u_long* pTimData, short x, short y, short clutX, short clutY,
                                 short clutWidth, short clutHeight);

// The text box can keep three face textures loaded at a time.
typedef struct {
    /* 0x0 */ s16 portraitId;
    /* 0x2 */ s16 state; // 0 = free, 1 = loading, 2 = loaded
    /* 0x4 */ s16 hasSecondTexture;
} FieldPortraitSlot; // Size: 0x6

// One archive read; the array of these handed to ArchiveStartStreamQueue ends with a zero entry.
typedef struct {
    /* 0x0 */ u16 archiveIndex;
    /* 0x2 */ u16 pad2;
    /* 0x4 */ void* pBuffer;
} FieldArchiveRequest; // Size: 0x8

extern FieldPortraitSlot g_FieldPortraitSlots[3];
// Where the two TIMs of each portrait go in VRAM, eight shorts per slot:
// x, y, clutX, clutY of the first and then of the second.
extern s16 g_FieldPortraitVramPositions[];
extern FieldArchiveRequest g_FieldPortraitArchiveRequests[];
extern u8 g_FieldPortraitArchiveEntries[]; // the two archive entry indices of each portrait face
extern u_long* g_FieldPortraitTimData;
extern u_long* g_FieldPortraitSecondTimData;
extern s32 g_FieldPortraitSlotCursor; // which portrait slot the next allocation starts from

// https://decomp.me/scratch/tL6mE
s32 FieldTextBoxLoadPortrait(s32 faceId) {
    void* pBuffer;
    s32 entryIndex;
    int found;
    int i;

    for (i = 0; i < 3; i++) {
        if (g_FieldPortraitSlots[i].state == 1) {
            if (ArchiveCdDataSync(1) == 0) {
                g_FieldPortraitSlots[i].state = 2;
                FieldLoadTIMWithClut(g_FieldPortraitTimData, g_FieldPortraitVramPositions[i * 8], g_FieldPortraitVramPositions[i * 8 + 1],
                                     g_FieldPortraitVramPositions[i * 8 + 2], g_FieldPortraitVramPositions[i * 8 + 3], 0x100, 1);
                if (g_FieldPortraitSlots[i].hasSecondTexture == 0) {
                    FieldLoadTIMWithClut(g_FieldPortraitTimData, g_FieldPortraitVramPositions[i * 8 + 4], g_FieldPortraitVramPositions[i * 8 + 5],
                                         g_FieldPortraitVramPositions[i * 8 + 6], g_FieldPortraitVramPositions[i * 8 + 7], 0x100, 1);
                } else {
                    FieldLoadTIMWithClut(g_FieldPortraitSecondTimData, g_FieldPortraitVramPositions[i * 8 + 4], g_FieldPortraitVramPositions[i * 8 + 5],
                                         g_FieldPortraitVramPositions[i * 8 + 6], g_FieldPortraitVramPositions[i * 8 + 7], 0x100, 1);
                }
            }
            return -1;
        } else if (g_FieldPortraitSlots[i].state == 2) {
            g_FieldPortraitSlots[i].state = 0;
            HeapFree(g_FieldPortraitTimData);
            if (g_FieldPortraitSlots[i].hasSecondTexture == 1) {
                HeapFree(g_FieldPortraitSecondTimData);
            }
            return -1;
        }
    }

    for (i = 0; i < 3; i++) {
        if (g_FieldPortraitSlots[i].portraitId == faceId) {
            g_FieldScriptVMCurActor->flags12C_0x2 = i;
            return 0;
        }
    }

    found = 0;
    for (i = 0; i < 3; i++) {
        g_FieldPortraitSlotCursor++;
        if (g_FieldPortraitSlotCursor >= 3) {
            g_FieldPortraitSlotCursor = 0;
        }
        if (FieldTextBoxCheckPortraitIdAvailable(g_FieldPortraitSlots[g_FieldPortraitSlotCursor].portraitId) == 0) {
            found++;
            break;
        }
    }

    if (found == 0) {
        return -1;
    }

    g_FieldScriptVMCurActor->flags12C_0x2 = g_FieldPortraitSlotCursor;
    ArchiveSetIndex(4, 0);
    g_FieldPortraitSlots[g_FieldPortraitSlotCursor].portraitId = faceId;
    g_FieldPortraitSlots[g_FieldPortraitSlotCursor].state = 1;
    g_FieldPortraitSlots[g_FieldPortraitSlotCursor].hasSecondTexture = 0;

    // i counts the queued files.
    i = 0;
    entryIndex = g_FieldPortraitArchiveEntries[faceId * 2];
    entryIndex += 0x46;
    g_FieldPortraitArchiveRequests[i].archiveIndex = entryIndex;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 0);
    g_FieldPortraitTimData = pBuffer;
    g_FieldPortraitArchiveRequests[i].pBuffer = pBuffer;

    i++;
    if (g_FieldPortraitArchiveEntries[faceId * 2 + 1] != g_FieldPortraitArchiveEntries[faceId * 2]) {
        g_FieldPortraitSlots[g_FieldPortraitSlotCursor].hasSecondTexture = 1;
        entryIndex = g_FieldPortraitArchiveEntries[faceId * 2 + 1];
        entryIndex += 0x46;
        g_FieldPortraitArchiveRequests[i].archiveIndex = entryIndex;
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 0);
        g_FieldPortraitSecondTimData = pBuffer;
        g_FieldPortraitArchiveRequests[i].pBuffer = pBuffer;
        i = 2;
    }

    g_FieldPortraitArchiveRequests[i].archiveIndex = 0;
    g_FieldPortraitArchiveRequests[i].pBuffer = NULL;
    ArchiveStartStreamQueue(g_FieldPortraitArchiveRequests, 0, 0);
    return -1;
}

// Check if there is a portrait w/ targetId that's free to use?
int FieldTextBoxCheckPortraitIdAvailable(int targetId) {
    int i;
    
    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].visibility || g_FieldTextBoxes[i].shouldRenderPortrait != 1) {
            continue;
        }
        
        if (g_FieldTextBoxes[i].portraitID == targetId) {
            return -1;
        }
    }

    return 0;
}


extern s32 g_FieldArchiveStreamActive;
extern s32 g_FieldRequestCode;
extern s32 g_FieldStreamSceneActive;
extern s32 g_FieldTransitionActive;
extern s32 g_FieldTextBoxOpenCount;

// The dialog data the two text size lookups read; system.c owns its layout.
typedef struct FieldDialogData FieldDialogData;

extern FieldDialogData* g_FieldDialogs;
extern int DialogGetWidth(FieldDialogData* pDialogData, int dialogIndex);
extern int DialogGetHeight(FieldDialogData* pDialogData, int dialogIndex);
extern s32 FieldArchiveTryDataSync(void);
extern s32 FieldTextBoxLoadPortrait(s32 faceId);
extern int FieldTextBoxHasFreeSlot(void);
extern int FieldTextBoxGetBottomIndex(void);
extern int FieldTextBoxAllocateTop(void);
extern void FieldTextBoxMarkInUse(int textBoxIndex);
extern void FieldProjectActorPointToScreen(int actorIndex, int* pScreenX, int* pScreenY, int height);
extern void FieldTextBoxSetUp(short x, short y, u16 dialogIndex, s32 textBoxIndex, s32 width,
                          s32 height, s32 curActorIndex, s32 actorIndex, s32 mode,
                          s32 flags, u32 faceFlags);

// Text box flag bits, see g_FieldTextBoxes[].flags in include/field/text_box.h.
#define FIELD_TEXT_BOX_FLAG_TOP 0x1
#define FIELD_TEXT_BOX_FLAG_NO_BORDER 0x40
#define FIELD_TEXT_BOX_FLAG_BOTTOM 0x80

// Where the window ends up relative to the actor, from the two bits the script
// byte at +4 keeps in its nibble.
#define FIELD_TEXT_BOX_POSITION_FROM_ACTOR 0
#define FIELD_TEXT_BOX_POSITION_ABOVE 1
#define FIELD_TEXT_BOX_POSITION_BELOW 2

// Narrowest window the layout will draw.
#define FIELD_TEXT_BOX_MIN_WIDTH 24

// Opens the text box a script instruction asked for: picks the slot, sizes the
// window from the dialog string and the instruction's mode, and records the
// layout in the text box table. Returns 0 when a box was opened, -1 otherwise.
s32 FieldTextBoxOpen(s32 actorIndex, s32 mode) {
    s32 foundIndex;
    s32 textBoxIndex;
    s32 x;
    s32 screenY;
    s32 left;
    s32 y;
    s32 projectedY;
    s32 width;
    s32 height;
    s32 visibleCount;
    s32 flagsUnion;
    s32 i;
    u32 dialogFlags;
    u32 faceFlags;
    s32 flags;
    u16 dialogIndex;

    g_FieldScriptMaxInstructionCount += 0x20;

    if (g_FieldArchiveStreamActive != 0 || g_FieldTransitionActive != 0 || g_FieldTextBoxOpenCount != 0 ||
        g_FieldRequestCode != FIELD_REQUEST_CODE_NONE ||
        (g_FieldStreamSceneActive == 0 && FieldArchiveTryDataSync() != 0)) {
        g_FieldScriptVMStopFlag = 1;
        return -1;
    }

    if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && FieldTextBoxLoadPortrait(g_FieldScriptVMCurActor->faceId) == -1) {
        g_FieldScriptVMStopFlag = 1;
        return -1;
    }

    g_FieldTextBoxOpenCount++;

    if (FieldTextBoxFindCurrentActorTextBox(&foundIndex) != -1) {
        goto textBoxOpen;
    }

    g_FieldScriptMaxInstructionCount += 8;
    dialogIndex = FieldScriptVMGetInstructionArgument(1);

    if (FieldTextBoxHasFreeSlot() == 0) {
        textBoxIndex = FieldTextBoxAllocateTop();
    } else {
        textBoxIndex = FieldTextBoxGetBottomIndex();
        if (textBoxIndex != TEXT_BOX_UNINITIALIZED) {
            g_FieldTextBoxes[textBoxIndex].status = 0;
            g_FieldScriptVMStopFlag = 1;
            return -1;
        }
    }

    i = 0;
    visibleCount = 0;
    flagsUnion = 0;
    for (; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].visibility == 0) {
            visibleCount++;
            flagsUnion |= g_FieldTextBoxes[i].flags;
        }
    }

    width = DialogGetWidth(g_FieldDialogs, dialogIndex);
    height = DialogGetHeight(g_FieldDialogs, dialogIndex);

    if (mode == 0 || mode == 3) {
        if (g_FieldScriptVMCurActor->dialogWidth != 0) {
            width = g_FieldScriptVMCurActor->dialogWidth;
        }
        if (g_FieldScriptVMCurActor->dialogHeight != 0) {
            height = g_FieldScriptVMCurActor->dialogHeight;
        }
    }

    dialogFlags = g_FieldScriptVMCurActor->dialogFlags;
    g_FieldScriptVMCurActor->dialogFlags = dialogFlags & 0xFFFF;
    faceFlags = dialogFlags & 0xFFFF;
    if (SCRIPT_READ_U8_REL(3) != 0) {
        faceFlags = (dialogFlags & 0xFF00) | SCRIPT_READ_U8_REL(3);
        g_FieldScriptVMCurActor->dialogFlags = (dialogFlags & 0xFFFF) | (faceFlags << 16);
    }

    y = 0x10;
    switch ((faceFlags >> 4) & 0x3) {
    case FIELD_TEXT_BOX_POSITION_FROM_ACTOR:
        if (!(((g_FieldScriptVMCurActor->direction - (FieldGetCameraDirection() & 0xFFFF)) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) < 5)) {
            if (flagsUnion & FIELD_TEXT_BOX_FLAG_BOTTOM) {
                goto layoutBelow;
            }
            if (visibleCount == 0) {
                goto layoutAbove;
            }
            goto layoutBelow;
        } else if (!(flagsUnion & FIELD_TEXT_BOX_FLAG_BOTTOM)) {
            goto layoutBelow;
        }
        // Falls through into the layout above the actor.
    case FIELD_TEXT_BOX_POSITION_ABOVE:
    layoutAbove:
        g_FieldTextBoxes[textBoxIndex].flags = FIELD_TEXT_BOX_FLAG_TOP;
        if (mode == 0 || mode == 3) {
            FieldProjectActorPointToScreen(actorIndex, &x, &screenY, -0x40);
            if (mode == 0) {
                projectedY = screenY;
                projectedY = projectedY - height * 14;
                y = projectedY - 0x24;
            } else {
                y = 0x14;
                x = 0xA0;
            }
            if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && !(faceFlags & 0x2)) {
                height = 4;
                if (width < FIELD_TEXT_BOX_MIN_WIDTH) {
                    width = FIELD_TEXT_BOX_MIN_WIDTH;
                }
                width += 0x11;
                y = 0x10;
            }
        } else {
            width = 0x48;
            height = 4;
            y = 0x10;
            x = 0xA0;
        }
        break;
    case FIELD_TEXT_BOX_POSITION_BELOW:
    layoutBelow:
        g_FieldTextBoxes[textBoxIndex].flags = FIELD_TEXT_BOX_FLAG_TOP | FIELD_TEXT_BOX_FLAG_BOTTOM;
        if (mode == 0 || mode == 3) {
            FieldProjectActorPointToScreen(actorIndex, &x, &screenY, -0x40);
            if (mode == 0) {
                y = screenY + 0x30;
            } else {
                y = 0x94;
                x = 0xA0;
            }
            if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && !(faceFlags & 0x2)) {
                if (width < FIELD_TEXT_BOX_MIN_WIDTH) {
                    width = FIELD_TEXT_BOX_MIN_WIDTH;
                }
                width += 0x11;
                height = 4;
                y = 0x94;
            }
        } else {
            y = 0x94;
            width = 0x48;
            height = 4;
            x = 0xA0;
        }
        break;
    }

    // Keep the window inside the visible area.
    i = 8;
    left = x - i - width * 2;
    if (left < 0xC) {
        left = 0xC;
    }
    i = 0x10;
    if (left + i + width * 4 >= 0x135) {
        left = 0x124 - width * 4;
    }
    if (y < 0x10) {
        y = 0x10;
    }
    i = 8;
    if (y + i + height * 14 >= 0xD5) {
        y = 0xCC - height * 14;
    }

    if (mode == 0 || mode == 3) {
        if (g_FieldScriptVMCurActor->dialogPixelWidth != 0) {
            left = g_FieldScriptVMCurActor->dialogPixelWidth;
        }
        if (g_FieldScriptVMCurActor->dialogPixelHeight != 0) {
            y = g_FieldScriptVMCurActor->dialogPixelHeight;
        }
        if (g_FieldScriptVMCurActor->dialogWidth != 0) {
            width = g_FieldScriptVMCurActor->dialogWidth;
        }
        if (g_FieldScriptVMCurActor->dialogHeight != 0) {
            height = g_FieldScriptVMCurActor->dialogHeight;
        }
        if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && !(faceFlags & 0x2)) {
            height = 4;
        }
    }

    if (faceFlags & FIELD_TEXT_BOX_FLAG_NO_BORDER) {
        g_FieldTextBoxes[textBoxIndex].flags |= FIELD_TEXT_BOX_FLAG_NO_BORDER;
    }

    flags = 0;
    if ((faceFlags & 0xC) == 0) {
        if ((((g_FieldActors[actorIndex].pActorData->rotation.vy >> 9) - (FieldGetCameraDirection() & 0xFFFF) + 1) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) >= 4) {
            flags = 0x400;
        }
    } else if (faceFlags & 0x4) {
        flags = 0x400;
    }

    FieldTextBoxSetUp(left, y, dialogIndex, textBoxIndex, width, height, g_FieldCurActorIndex, actorIndex,
        mode, flags, faceFlags);
    FieldTextBoxMarkInUse(textBoxIndex);

    g_FieldScriptVMCurActor->rotation.vx |= 0x8000;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
    return 0;

textBoxOpen:
    g_FieldScriptVMStopFlag = 1;
    g_FieldTextBoxes[foundIndex].status = 0;
    return -1;
}

void FieldTextBoxMarkInUse(int textBoxIndex) {
    g_FieldTextBoxInUseMask |= 1 << textBoxIndex;
}
// find_first_unused()?
int FieldTextBoxFindCurrentActorTextBox(int* pTextBoxIndex) {
    int i;

    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].ownerActorID == g_FieldCurActorIndex && g_FieldTextBoxes[i].visibility == 0) {
            *pTextBoxIndex = i;
            return 0;
        }
    }

    return -1;
}

u32 FieldScriptVMGetActorIndexOrDefault(int bytecodeOffset) {
    u32 nActorIndex = FieldScriptVMGetActorIndex(bytecodeOffset);
    if (nActorIndex == ACTOR_ID_INVALID) {
        return g_FieldPartyActorSlots[0];
    }
    return nActorIndex;
}

u32 FieldScriptVMGetActorIndex(int bytecodeOffset) {
    u32 actorID = SCRIPT_READ_U8_REL(bytecodeOffset);
    if (actorID == ACTOR_ID_INVALID) {
        actorID = g_FieldPartyActorSlots[0];  
    } else if (actorID == 0xFE) {
        actorID = D_8005A448[0];
    } else if (actorID == 0xFD) {
        actorID = D_8005A44C;
    } else if (actorID == 0xFB) {
        actorID = g_FieldCurActorIndex;
    }
    return actorID;
}


// Set up dialog window / text box
void FieldScriptVMHandlerSetTextBoxLayoutFromBytes(void) {
    g_FieldScriptVMCurActor->dialogPixelWidth = SCRIPT_READ_U8_REL(1) * 2;
    g_FieldScriptVMCurActor->dialogPixelHeight = SCRIPT_READ_U8_REL(2);
    g_FieldScriptVMCurActor->dialogWidth = SCRIPT_READ_U8_REL(3) * 3;
    g_FieldScriptVMCurActor->dialogHeight = SCRIPT_READ_U8_REL(4);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}


// Set up dialog window / text box
void FieldScriptVMHandlerSetTextBoxLayoutFromArguments(void) {
    g_FieldScriptVMCurActor->dialogPixelWidth = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->dialogPixelHeight = FieldScriptVMGetArgument(3);
    g_FieldScriptVMCurActor->dialogWidth = FieldScriptVMGetArgument(5) * 3;
    g_FieldScriptVMCurActor->dialogHeight = FieldScriptVMGetArgument(7);
    g_FieldScriptVMCurActor->dialogFlags = FieldScriptVMGetArgument(9);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
}
