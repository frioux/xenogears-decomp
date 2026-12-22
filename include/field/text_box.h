#ifndef _XENO_FIELD_TEXT_BOX_H
#define _XENO_FIELD_TEXT_BOX_H

#include "psyq/libgpu.h"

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

// The text box's SystemString. system.c owns the full layout.
typedef struct {
    /* 0x00 */ undefined8 unk0[0x10];
    /* 0x10 */ u16 flags;
    /* 0x12 */ undefined8 unk12[0x56];
    /* 0x68 */ u8 glyphsPerStep;
    /* 0x69 */ u8 glyphBudget;
    /* 0x6A */ u8 savedGlyphsPerStep;
    /* 0x6B */ u8 stopCode;
    /* 0x6C */ u8 endPending;
    /* 0x6D */ undefined8 unk6D;
    /* 0x6E */ u8 highlightRow;
    /* 0x6F */ undefined8 unk6F;
    /* 0x70 */ s32 args[4];
    /* 0x80 */ s16 stringRef;
    /* 0x82 */ s16 bufferCount;
    /* 0x84 */ s16 waitFrames;
    /* 0x86 */ s16 charDelay;
    /* 0x88 */ s16 charDelayReload;
    /* 0x8A */ undefined8 unk8A[2];
    /* 0x8C */ void* pBufferStack;
    /* 0x90 */ void* pBuffer;
} FieldTextBoxString; // Size: 0x94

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

    /* 0x018 */ FieldTextBoxString string;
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

#endif
