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

// FieldLoadActorAnimationFiles passes a second argument, so its unit has no prototype
extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);

extern StreamDataQueueEntry g_FieldModelStreamQueue[];

#endif
