#ifndef _XENO_FIELD_STREAM_H
#define _XENO_FIELD_STREAM_H

#include "common.h"
#include "system/archive.h"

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
    /* 0x12 */ u16 imageWidth; // The scripts set the size next to the positions; nothing reads it
    /* 0x14 */ u16 imageHeight;
    /* 0x16 */ s16 rgb24;
    /* 0x18 */ s16 id;
    /* 0x1A */ s16 loopPlayback;
} FieldStream; // Size: 0x1C

extern FieldStream g_FieldStream;

// The type argument of the stream instructions: FieldStream::type in the low bits...
#define FIELD_STREAM_TYPE_MASK 0x0F
#define FIELD_STREAM_TYPE_SCENE 0      // 16-bit, played while the field keeps drawing
#define FIELD_STREAM_TYPE_FULL_16BIT 1
#define FIELD_STREAM_TYPE_FULL_24BIT 2
#define FIELD_STREAM_TYPE_STEP_LOOP 0xFE // a step stream that loops
// ...and g_FieldStreamFlags above them
#define FIELD_STREAM_FLAG_NO_XA 0x40     // MOVIE_PLAYER_MODE_NO_XA
#define FIELD_STREAM_FLAG_SKIPPABLE 0x80 // circle ends it

// Shared by several field units
extern void FieldCreateStreamedObjectModels(void);
extern void FieldFinishMapImageStream(void);
extern void FieldStartMapImageStream(void);
extern void FieldStartObjectModelStream(void);
extern s32 g_FieldArchiveStreamActive;
extern int* g_FieldMapImageStream; // Field script data stream
extern s32 g_FieldMapImageStreamActive; // Field script data stream allocated?
extern s32 g_FieldStreamFlags;
extern s32 g_FieldStreamFramePosition;
extern s32 g_FieldStreamPlayerInitialized;
extern s32 g_FieldStreamReadyFlag;
extern s32 g_FieldStreamSceneActive;
extern s32 g_FieldStreamStepRequests;

extern StreamDataQueueEntry g_FieldModelStreamQueue[];

// FieldStream::id while no stream is playing (u_short, so the id never reaches 0xFF)
#define FIELD_STREAM_ID_NONE 0xFF

#endif
