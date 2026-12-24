#include "common.h"
#include "main/game.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/script_vm.h"
#include "field/text_box.h"
#include "field/world.h"
#include "field/state.h"
#include "field/camera.h"
#include "field/stream.h"
#include "system/archive.h"
#include "field/graphics.h"
#include "system/memory.h"

// ActorData::dialogCursorPosition while the box uses the script's choice lines.
#define FIELD_DIALOG_CURSOR_NONE 0xFF
// The first portrait file; g_FieldPortraitArchiveEntries holds offsets from it
#define FIELD_PORTRAIT_FIRST_FILE 0x46

void FieldScriptVMHandlerWaitForTextBoxClose(void) {
    int nTextBoxIndex;
    u32 lowerFlags;
    u32 upperFlags;

    // Check if there's no visible textbox owned by current actor
    if (FieldTextBoxFindCurrentActorTextBox(&nTextBoxIndex) == -1) {
        g_FieldScriptMaxInstructionCount += 8;
        FieldScriptMemoryWriteU16(SCRIPT_VAR_DIALOG_CURSOR, g_FieldScriptVMCurActor->dialogCursorPosition);
        g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
        return;
    }
    
    if (g_FieldActors[g_FieldTextBoxes[nTextBoxIndex].talkingActorID].pActorData->flags & ACTOR_FLAG_OFFSCREEN) {
        upperFlags = g_FieldScriptVMCurActor->dialogFlags >> 0x10;
        if (g_FieldScriptVMCurActor->dialogFlags >> 0x10 == 0) {
            lowerFlags = g_FieldScriptVMCurActor->dialogFlags & 0xFFFF;
        } else {
            lowerFlags = upperFlags & 0xFFFF;
        }
        
        if (!(lowerFlags & 0x1)) {
            if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].priority != ACTOR_SCRIPT_PRIORITY_UPDATE) {
                FieldScriptVMHandlerEndScript();
            }
            g_FieldTextBoxes[nTextBoxIndex].status = 0;
        }
    }
    g_FieldScriptVMStopFlag = 1;
}

// Script command: set the first and number of selectable lines from the script byte.
void FieldScriptVMHandlerSetTextBoxChoiceLines(void) {
    int index;
    u8 choiceLines;

    if (FieldTextBoxFindCurrentActorTextBox(&index) == 0) {
        g_FieldScriptMaxInstructionCount += 8;

        if (SystemStringGetStopCode(TEXT_BOX_STRING(index)) == 1 ||
            (TEXT_BOX_STRING(index)->waitFrames != 0 && TEXT_BOX_STRING(index)->endPending != 0)) {
            g_FieldTextBoxes[index].cursor.visibility = 0;
            g_FieldScriptVMCurActor->dialogCursorPosition = FIELD_DIALOG_CURSOR_NONE;
            choiceLines = SCRIPT_READ_U8_REL(1);
            g_FieldTextBoxes[index].cursor.startPosition = choiceLines >> 4;
            g_FieldTextBoxes[index].cursor.maxPosition = (SCRIPT_READ_U8_REL(1) & 0xF) - (choiceLines >> 4) + 1;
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
    return ((g_FieldScriptVMCurActor->flags12C.fields.direction - (FieldGetCameraDirection() & 0xffff)) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) < 5;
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
        g_FieldScriptVMCurActor->dialogX = 0;
        g_FieldScriptVMCurActor->dialogY = 0;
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
        if (FieldTextBoxOpen(nActorIndex, FIELD_TEXT_BOX_MODE_ACTOR) == -1) {
            g_FieldScriptVMCurActor->scriptInstructionPointer--;
        }
        return;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerOpenTextBoxMode0(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, FIELD_TEXT_BOX_MODE_ACTOR);
}

void FieldScriptVMHandlerOpenTextBoxMode1(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, 1);
}

void FieldScriptVMHandlerOpenTextBoxMode2(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, 2);
}

void FieldScriptVMHandlerOpenTextBoxMode3(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, FIELD_TEXT_BOX_MODE_FIXED);
}

int FieldTextBoxCheckPortraitIdAvailable(int targetId);

// Where the two TIMs of each portrait go in VRAM, eight shorts per slot:
// x, y, clutX, clutY of the first and then of the second.
extern s16 g_FieldPortraitVramPositions[];
extern StreamDataQueueEntry g_FieldPortraitArchiveRequests[];
extern u8 g_FieldPortraitArchiveEntries[]; // the two archive entry indices of each portrait face
extern u_long* g_FieldPortraitTimData;
extern u_long* g_FieldPortraitSecondTimData;

// https://decomp.me/scratch/tL6mE
s32 FieldTextBoxLoadPortrait(s32 faceId) {
    void* pBuffer;
    s32 entryIndex;
    int found;
    int i;

    for (i = 0; i < FIELD_PORTRAIT_SLOT_COUNT; i++) {
        if (g_FieldPortraitSlots[i].state == FIELD_PORTRAIT_SLOT_LOADING) {
            if (ArchiveCdDataSync(1) == 0) {
                g_FieldPortraitSlots[i].state = FIELD_PORTRAIT_SLOT_LOADED;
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
        } else if (g_FieldPortraitSlots[i].state == FIELD_PORTRAIT_SLOT_LOADED) {
            g_FieldPortraitSlots[i].state = FIELD_PORTRAIT_SLOT_FREE;
            HeapFree(g_FieldPortraitTimData);
            if (g_FieldPortraitSlots[i].hasSecondTexture == 1) {
                HeapFree(g_FieldPortraitSecondTimData);
            }
            return -1;
        }
    }

    for (i = 0; i < FIELD_PORTRAIT_SLOT_COUNT; i++) {
        if (g_FieldPortraitSlots[i].portraitId == faceId) {
            g_FieldScriptVMCurActor->flags12C.fields.portraitSlot = i;
            return 0;
        }
    }

    found = 0;
    for (i = 0; i < FIELD_PORTRAIT_SLOT_COUNT; i++) {
        g_FieldPortraitSlotCursor++;
        if (g_FieldPortraitSlotCursor >= FIELD_PORTRAIT_SLOT_COUNT) {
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

    g_FieldScriptVMCurActor->flags12C.fields.portraitSlot = g_FieldPortraitSlotCursor;
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    g_FieldPortraitSlots[g_FieldPortraitSlotCursor].portraitId = faceId;
    g_FieldPortraitSlots[g_FieldPortraitSlotCursor].state = FIELD_PORTRAIT_SLOT_LOADING;
    g_FieldPortraitSlots[g_FieldPortraitSlotCursor].hasSecondTexture = 0;

    // i counts the queued files.
    i = 0;
    entryIndex = g_FieldPortraitArchiveEntries[faceId * 2];
    entryIndex += FIELD_PORTRAIT_FIRST_FILE;
    g_FieldPortraitArchiveRequests[i].archiveIndex = entryIndex;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 0);
    g_FieldPortraitTimData = pBuffer;
    g_FieldPortraitArchiveRequests[i].pData = pBuffer;

    i++;
    if (g_FieldPortraitArchiveEntries[faceId * 2 + 1] != g_FieldPortraitArchiveEntries[faceId * 2]) {
        g_FieldPortraitSlots[g_FieldPortraitSlotCursor].hasSecondTexture = 1;
        entryIndex = g_FieldPortraitArchiveEntries[faceId * 2 + 1];
        entryIndex += FIELD_PORTRAIT_FIRST_FILE;
        g_FieldPortraitArchiveRequests[i].archiveIndex = entryIndex;
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 0);
        g_FieldPortraitSecondTimData = pBuffer;
        g_FieldPortraitArchiveRequests[i].pData = pBuffer;
        i = 2;
    }

    g_FieldPortraitArchiveRequests[i].archiveIndex = 0;
    g_FieldPortraitArchiveRequests[i].pData = NULL;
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

extern void FieldTextBoxMarkInUse(int textBoxIndex);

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

    g_FieldScriptMaxInstructionCount += 32;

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

    if (mode == FIELD_TEXT_BOX_MODE_ACTOR || mode == FIELD_TEXT_BOX_MODE_FIXED) {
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

    y = FIELD_TEXT_BOX_MIN_Y;
    switch ((faceFlags >> 4) & 0x3) {
    case FIELD_TEXT_BOX_POSITION_FROM_ACTOR:
        if (!(((g_FieldScriptVMCurActor->flags12C.fields.direction - (FieldGetCameraDirection() & 0xFFFF)) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) < 5)) {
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
        if (mode == FIELD_TEXT_BOX_MODE_ACTOR || mode == FIELD_TEXT_BOX_MODE_FIXED) {
            FieldProjectActorPointToScreen(actorIndex, &x, &screenY, -0x40);
            if (mode == FIELD_TEXT_BOX_MODE_ACTOR) {
                projectedY = screenY;
                projectedY = projectedY - height * FIELD_TEXT_BOX_LINE_HEIGHT;
                y = projectedY - 0x24;
            } else {
                y = 0x14;
                x = FIELD_TEXT_BOX_CENTER_X;
            }
            if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && !(faceFlags & FIELD_DIALOG_FLAG_NO_PORTRAIT)) {
                height = FIELD_TEXT_BOX_PORTRAIT_LINES;
                if (width < FIELD_TEXT_BOX_MIN_WIDTH) {
                    width = FIELD_TEXT_BOX_MIN_WIDTH;
                }
                width += FIELD_TEXT_BOX_PORTRAIT_WIDTH;
                y = FIELD_TEXT_BOX_MIN_Y;
            }
        } else {
            width = FIELD_TEXT_BOX_MESSAGE_WIDTH;
            height = FIELD_TEXT_BOX_PORTRAIT_LINES;
            y = FIELD_TEXT_BOX_MIN_Y;
            x = FIELD_TEXT_BOX_CENTER_X;
        }
        break;
    case FIELD_TEXT_BOX_POSITION_BELOW:
    layoutBelow:
        g_FieldTextBoxes[textBoxIndex].flags = FIELD_TEXT_BOX_FLAG_TOP | FIELD_TEXT_BOX_FLAG_BOTTOM;
        if (mode == FIELD_TEXT_BOX_MODE_ACTOR || mode == FIELD_TEXT_BOX_MODE_FIXED) {
            FieldProjectActorPointToScreen(actorIndex, &x, &screenY, -0x40);
            if (mode == FIELD_TEXT_BOX_MODE_ACTOR) {
                y = screenY + 0x30;
            } else {
                y = FIELD_TEXT_BOX_BOTTOM_Y;
                x = FIELD_TEXT_BOX_CENTER_X;
            }
            if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && !(faceFlags & FIELD_DIALOG_FLAG_NO_PORTRAIT)) {
                if (width < FIELD_TEXT_BOX_MIN_WIDTH) {
                    width = FIELD_TEXT_BOX_MIN_WIDTH;
                }
                width += FIELD_TEXT_BOX_PORTRAIT_WIDTH;
                height = FIELD_TEXT_BOX_PORTRAIT_LINES;
                y = FIELD_TEXT_BOX_BOTTOM_Y;
            }
        } else {
            y = FIELD_TEXT_BOX_BOTTOM_Y;
            width = FIELD_TEXT_BOX_MESSAGE_WIDTH;
            height = FIELD_TEXT_BOX_PORTRAIT_LINES;
            x = FIELD_TEXT_BOX_CENTER_X;
        }
        break;
    }

    // Keep the window inside the visible area.
    i = 8;
    left = x - i - width * 2;
    if (left < FIELD_TEXT_BOX_MIN_X) {
        left = FIELD_TEXT_BOX_MIN_X;
    }
    i = 0x10;
    if (left + i + width * 4 >= 0x135) {
        left = 0x124 - width * 4;
    }
    if (y < FIELD_TEXT_BOX_MIN_Y) {
        y = FIELD_TEXT_BOX_MIN_Y;
    }
    i = 8;
    if (y + i + height * FIELD_TEXT_BOX_LINE_HEIGHT >= 0xD5) {
        y = 0xCC - height * FIELD_TEXT_BOX_LINE_HEIGHT;
    }

    if (mode == FIELD_TEXT_BOX_MODE_ACTOR || mode == FIELD_TEXT_BOX_MODE_FIXED) {
        if (g_FieldScriptVMCurActor->dialogX != 0) {
            left = g_FieldScriptVMCurActor->dialogX;
        }
        if (g_FieldScriptVMCurActor->dialogY != 0) {
            y = g_FieldScriptVMCurActor->dialogY;
        }
        if (g_FieldScriptVMCurActor->dialogWidth != 0) {
            width = g_FieldScriptVMCurActor->dialogWidth;
        }
        if (g_FieldScriptVMCurActor->dialogHeight != 0) {
            height = g_FieldScriptVMCurActor->dialogHeight;
        }
        if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && !(faceFlags & FIELD_DIALOG_FLAG_NO_PORTRAIT)) {
            height = FIELD_TEXT_BOX_PORTRAIT_LINES;
        }
    }

    if (faceFlags & FIELD_TEXT_BOX_FLAG_NO_BORDER) {
        g_FieldTextBoxes[textBoxIndex].flags |= FIELD_TEXT_BOX_FLAG_NO_BORDER;
    }

    flags = 0;
    if ((faceFlags & 0xC) == 0) {
        if ((((g_FieldActors[actorIndex].pActorData->rotation.vy >> 9) - (FieldGetCameraDirection() & 0xFFFF) + 1) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) >= 4) {
            flags = FIELD_DIALOG_FLAG_PORTRAIT_RIGHT;
        }
    } else if (faceFlags & 0x4) {
        flags = FIELD_DIALOG_FLAG_PORTRAIT_RIGHT;
    }

    FieldTextBoxSetUp(left, y, dialogIndex, textBoxIndex, width, height, g_FieldCurActorIndex, actorIndex,
        mode, flags, faceFlags);
    FieldTextBoxMarkInUse(textBoxIndex);

    g_FieldScriptVMCurActor->rotation.vx |= ACTOR_HEADING_STOPPED;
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
    if (actorID == FIELD_SCRIPT_ACTOR_PARTY_0) {
        actorID = g_FieldPartyActorSlots[0];  
    } else if (actorID == FIELD_SCRIPT_ACTOR_PARTY_1) {
        actorID = g_FieldPartyActorSlots[1];
    } else if (actorID == FIELD_SCRIPT_ACTOR_PARTY_2) {
        actorID = g_FieldPartyActorSlots[2];
    } else if (actorID == FIELD_SCRIPT_ACTOR_SELF) {
        actorID = g_FieldCurActorIndex;
    }
    return actorID;
}

// Set up dialog window / text box
void FieldScriptVMHandlerSetTextBoxLayoutFromBytes(void) {
    g_FieldScriptVMCurActor->dialogX = SCRIPT_READ_U8_REL(1) * 2;
    g_FieldScriptVMCurActor->dialogY = SCRIPT_READ_U8_REL(2);
    g_FieldScriptVMCurActor->dialogWidth = SCRIPT_READ_U8_REL(3) * 3;
    g_FieldScriptVMCurActor->dialogHeight = SCRIPT_READ_U8_REL(4);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

// Set up dialog window / text box
void FieldScriptVMHandlerSetTextBoxLayoutFromArguments(void) {
    g_FieldScriptVMCurActor->dialogX = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->dialogY = FieldScriptVMGetArgument(3);
    g_FieldScriptVMCurActor->dialogWidth = FieldScriptVMGetArgument(5) * 3;
    g_FieldScriptVMCurActor->dialogHeight = FieldScriptVMGetArgument(7);
    g_FieldScriptVMCurActor->dialogFlags = FieldScriptVMGetArgument(9);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
}
