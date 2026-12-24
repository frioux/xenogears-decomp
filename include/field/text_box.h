#ifndef _XENO_FIELD_TEXT_BOX_H
#define _XENO_FIELD_TEXT_BOX_H

#include "psyq/libgpu.h"
#include "system/string.h"

#define TEXT_BOX_UNINITIALIZED 0xFFFF

// FieldTextBox::flags
#define FIELD_TEXT_BOX_FLAG_TOP 0x1
#define FIELD_TEXT_BOX_FLAG_FLIP_FACE 0x20
#define FIELD_TEXT_BOX_FLAG_NO_BORDER 0x40 // nor background and continue arrow
#define FIELD_TEXT_BOX_FLAG_BOTTOM 0x80

// Flags of a dialog, passed to FieldTextBoxSetUp
#define FIELD_DIALOG_FLAG_KEEP_OFFSCREEN 0x1 // stays open though the actor is off screen
#define FIELD_DIALOG_FLAG_NO_PORTRAIT 0x2
#define FIELD_DIALOG_FLAG_NO_GROW 0x100 // the window does not grow open
#define FIELD_DIALOG_FLAG_PORTRAIT_RIGHT 0x400
#define FIELD_DIALOG_FLAG_ON_TOP 0x800 // drawn over the other boxes
// The bits that choose the portrait's side; neither leaves it to the actor's facing
#define FIELD_DIALOG_FACE_SIDE_MASK 0xC
#define FIELD_DIALOG_FACE_SIDE_RIGHT 0x4

// visibility of a FieldTextBox, its cursor and its continue arrow
#define FIELD_TEXT_BOX_VISIBLE 0
#define FIELD_TEXT_BOX_HIDDEN (-1)
// FieldTextBox::status; CLOSE asks FieldTextBoxUpdate to free the box
#define FIELD_TEXT_BOX_STATUS_CLOSE 0
#define FIELD_TEXT_BOX_STATUS_OPEN (-1)
// FieldTextBox::order of the box that takes input
#define FIELD_TEXT_BOX_ORDER_TOP 0
// The height above an actor's origin its box is laid out from
#define FIELD_TEXT_BOX_ACTOR_HEIGHT (-64)
// g_FieldTextBoxOpenFrames at each frame delay the script can set
#define FIELD_TEXT_BOX_OPEN_FRAMES_DELAY_0 8
#define FIELD_TEXT_BOX_OPEN_FRAMES_DELAY_1 6
#define FIELD_TEXT_BOX_OPEN_FRAMES_DELAY_2 4

#define FIELD_PORTRAIT_SIZE 0x40

// The instruction's mode: a box laid out by the actor, centred on the screen, or at the
// fixed screen position; the actor and fixed modes take the script's layout
#define FIELD_TEXT_BOX_MODE_ACTOR 0
#define FIELD_TEXT_BOX_MODE_CENTERED 2
#define FIELD_TEXT_BOX_MODE_FIXED 3

// Window layout. A character cell is 4 x 14 pixels, the window keeps an 8 pixel border
// on every side and x is its centre; then the size of a box with a portrait or of a
// full-width message, the width added for the portrait, and how near the screen edges
// it may go
#define FIELD_TEXT_BOX_CHAR_WIDTH 4
#define FIELD_TEXT_BOX_LINE_HEIGHT 14
#define FIELD_TEXT_BOX_BORDER_WIDTH 8
#define FIELD_TEXT_BOX_CENTER_X 160
#define FIELD_TEXT_BOX_PORTRAIT_LINES 4
#define FIELD_TEXT_BOX_MESSAGE_WIDTH 72
#define FIELD_TEXT_BOX_PORTRAIT_WIDTH 17
#define FIELD_TEXT_BOX_MIN_X 12
#define FIELD_TEXT_BOX_MIN_Y 16
#define FIELD_TEXT_BOX_BOTTOM_Y 148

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

// ActorData::faceId while the actor has no portrait face, and the portraitId of an empty slot
#define FIELD_FACE_ID_NONE 0xFF

#define FIELD_PORTRAIT_SLOT_FREE 0
#define FIELD_PORTRAIT_SLOT_LOADING 1
#define FIELD_PORTRAIT_SLOT_LOADED 2

typedef struct {
    /* 0x0 */ s16 portraitId;
    /* 0x2 */ s16 state; // FIELD_PORTRAIT_SLOT_*
    /* 0x4 */ s16 hasSecondTexture;
} FieldPortraitSlot; // Size: 0x6

extern DialogDataHeader* g_FieldDialogs; // The scene's dialog bank, read by GetStringEntry, DialogGetWidth and DialogGetHeight
extern FieldPortraitSlot g_FieldPortraitSlots[FIELD_PORTRAIT_SLOT_COUNT];
extern void FieldTextBoxInitializePrimitives(int index);
extern s32 FieldTextBoxOpen(s32 actorIndex, s32 mode);

#define TEXT_BOX_STRING(index) (&g_FieldTextBoxes[index].string)

#endif
