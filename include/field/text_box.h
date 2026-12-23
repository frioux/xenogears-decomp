#ifndef _XENO_FIELD_TEXT_BOX_H
#define _XENO_FIELD_TEXT_BOX_H

#include "psyq/libgpu.h"
#include "system/string.h"

#define TEXT_BOX_UNINITIALIZED 0xFFFF

typedef struct {
    short visibility;
    short startPosition;
    short maxPosition;
    short curPosition;
    DR_MODE drawModes[2];
    SPRT sprites[2];
} FieldTextBoxCursor;

/* size = 0x44 */
typedef struct {
    short visibility;
    u_char _pad[2];
    DR_MODE drawModes[2];
    SPRT sprites[2];
} FieldTextBoxContinueArrow;

// The window of a text box: its rect, the backdrop and the ten border pieces per context
typedef struct {
    /* 0x000 */ RECT rect;
    /* 0x008 */ undefined8 pad8[0x10];
    /* 0x018 */ DR_MODE drawModes[2];
    /* 0x030 */ TILE tiles[2];
    /* 0x050 */ DR_MODE borderDrawModes[2][10];
    /* 0x140 */ SPRT borders[2][10];
} FieldTextBoxWindow; // Size: 0x2D0

typedef struct {
    /* 0x000 */ DR_MODE drawModes[2];

    /* 0x018 */ SystemString string;
    /* 0x0A8 */ void* pDialogText; // the dialog entry FieldTextBoxRender pushes into string
    /* 0x0AC */ FieldTextBoxWindow window;

    // Cursor
    /* 0x37C */ FieldTextBoxCursor cursor;

    // Continue Arrow
    /* 0x3C4 */ FieldTextBoxContinueArrow continueArrow;
    /* 0x408 */ short windowOpenTimer;
    /* 0x40A */ short continueArrowTimer;

    /*
    0x0001 - set when top message init and bottom.
    0x0020 - flip face.
    0x0040 - don't render border and background and continue arrow.
    0x0080 - set when bottom message init.
    */
    /* 0x40C */ short flags;
    /* 0x40E */ short visibility; // 0 = Visible, -1 = Hidden
    /* 0x410 */ u_short order; // 0-top. 0xffff if window not inited
    /* 0x412 */ short drawOnTop; // drawn over the other boxes and takes input whatever its order
    /* 0x414 */ short status; // Set to 0 to close window. Usually 0xffff (not used in usual window render)
    /* 0x416 */ short ownerActorID;
    /* 0x418 */ short talkingActorID;
    /* 0x41C */ int positionOffsetX;
    /* 0x420 */ int positionOffsetY;
    /* 0x424 */ int positionOffsetDeltaX;
    /* 0x428 */ int positionOffsetDeltaY;

    // Portrait
    /* 0x42C */ DR_MODE portraitDrawModes[2];
    /* 0x444 */ POLY_FT4 portraitPolys[2];
    /* 0x494 */ u8 shouldRenderPortrait;
    /* 0x495 */ u8 portraitID;
} FieldTextBox; // Size: 0x498

extern FieldTextBox g_FieldTextBoxes[4];
// Entries of g_FieldTextBoxes: the boxes the dialogue code walks each frame.
#define FIELD_TEXTBOX_COUNT 4

// Shared by several field units
extern void FieldTextBoxFreeAll(void);
extern s32 g_FieldTextBoxOpenCount;

extern void FieldProjectActorPointToScreen(int actorIndex, int* pScreenX, int* pScreenY, int height);
extern int FieldTextBoxAllocateTop(void);
extern int FieldTextBoxFindCurrentActorTextBox(int* pTextBoxIndex);
extern int FieldTextBoxGetBottomIndex(void);
extern int FieldTextBoxHasFreeSlot(void);
extern void FieldTextBoxInitialize(void);
extern void FieldTextBoxRender(u_long* pOt, int ctx);
extern s32 FieldTextBoxSetUp(s16 x, s16 y, s32 dialogIndex, s32 textBoxIndex, s32 width, s32 height, s32 curActorIndex, s32 actorIndex, s32 mode, u32 flags, u32 faceFlags);
extern void FieldTextBoxUpdate(void);

// The text box can keep three face textures loaded at a time.
#define FIELD_PORTRAIT_SLOT_COUNT 3

typedef struct {
    /* 0x0 */ s16 portraitId;
    /* 0x2 */ s16 state; // 0 = free, 1 = loading, 2 = loaded
    /* 0x4 */ s16 hasSecondTexture;
} FieldPortraitSlot; // Size: 0x6

extern DialogDataHeader* g_FieldDialogs; // The scene's dialog bank, read by GetStringEntry, DialogGetWidth and DialogGetHeight
extern FieldPortraitSlot g_FieldPortraitSlots[FIELD_PORTRAIT_SLOT_COUNT];
extern void FieldTextBoxInitializePrimitives(int index);
extern s32 FieldTextBoxOpen(s32 actorIndex, s32 mode);

#define TEXT_BOX_STRING(index) (&g_FieldTextBoxes[index].string)

#endif
