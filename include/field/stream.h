#ifndef _XENO_FIELD_STREAM_H
#define _XENO_FIELD_STREAM_H

#include "common.h"

// The CD stream (a movie, or a run of still images) a script asked the field to play
typedef struct {
    /* 0x00 */ s16 fileIndex;
    /* 0x02 */ u16 imageX1; // VRAM position of the image in each frame buffer
    /* 0x04 */ u16 imageY1;
    /* 0x06 */ u16 imageX2;
    /* 0x08 */ u16 imageY2;
    /* 0x0A */ u16 startSector; // Disc sector the movie starts at
    /* 0x0C */ u16 frameBase;
    /* 0x0E */ u16 totalFrames;
    /* 0x10 */ u16 type;
    /* 0x12 */ u16 unk12;
    /* 0x14 */ u16 unk14;
    /* 0x16 */ s16 rgb24;
    /* 0x18 */ s16 id;
    /* 0x1A */ s16 loopPlayback;
} FieldStream; // Size: 0x1C

extern FieldStream g_FieldStream;

#endif
