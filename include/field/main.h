#ifndef _XENO_FIELD_MAIN_H
#define _XENO_FIELD_MAIN_H

#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "system/sound.h"
#include "main/game.h"
#include "system/animation.h"

#define setRGB(obj, _color) obj.r0 = obj.g0 = obj.b0 = _color

#define SCREEN_WIDTH 320U
#define SCREEN_HEIGHT 224U

#define FIELD_OT_MAX_SIZE 4096
#define FIELD_ANGLE_MASK 0xFFF // a field angle is a 4096-step turn
#define FIELD_ANGLE_HALF_TURN 0x800 // opposite facing in the same 4096-step turn

// FieldScene.flags
#define FIELD_SCENE_INTERPOLATING_SCREEN_Z 0x10
// Bits of FieldScene.flags that stop the camera being rotated with L1/R1
#define FIELD_SCENE_ROTATION_LOCKED_FLAG 0x8000
#define FIELD_SCENE_CAMERA_LOCK_FLAGS 0xC000
#define FIELD_SCENE_FLOOR_CLAMP_DISABLED 0x4000 // the camera may go below the floor clamp

typedef struct {
    // There could potentially be more fields to the struct here

    /* 0x0   */ MATRIX viewMatrix;
    /* 0x20  */ MATRIX camRotationMatrix;
    /* 0x40  */ SVECTOR camRotation;
    /* 0x48  */ s32 flags; // Random encounters, scene reloads and the scene interpolations below
    /* 0x4C  */ s16 scrollLimits[4]; // Scroll limits, set by script and by the field file
    /* 0x54  */ SVECTOR sceneAngle;
    /* 0x5C  */ s32 sceneAngleStep; // 16.16 step added to sceneAngleCurrent per frame
    /* 0x60  */ s32 sceneAngleCurrent; // 16.16 sceneAngle.vy; sceneAngleYTarget is reached when it ends
    /* 0x64  */ u_char autoRotateDirections;
    /* 0x65  */ u_char blockedDirections;
    /* 0x66  */ s16 sceneAngleFrames; // Scene angle interpolation frames left
    /* 0x68  */ u_int sceneScrZ;
    /* 0x6C  */ s16 sceneDIP;
    /* 0x6E  */ s16 sceneScale;
    /* 0x70  */ s16 sceneDIPFrames; // Scene DIP interpolation duration
    /* 0x72  */ undefined16 pad72;
    /* 0x74  */ s32 sceneDIPCurrent; // 16.16 sceneDIP, stepped by sceneDIPStep
    /* 0x78  */ s32 sceneDIPStep; // Scene DIP interpolation delta per frame
    /* 0x7C  */ u_long sceneAngleYTarget; // sceneAngle.vy the angle interpolation ends on
    /* 0x80  */ s16 sceneScrZFrames; // Scene Z interpolation duration
    /* 0x82  */ undefined16 pad82;
    /* 0x84  */ s32 sceneScrZCurrent; // 16.16 sceneScrZ, stepped by sceneScrZStep
    /* 0x88  */ s32 sceneScrZStep; // Scene Z interpolation delta per frame
    /* 0x8C  */ s16 sceneScaleFrames; // Scene scale interpolation duration
    /* 0x8E  */ undefined16 pad8E;
    /* 0x90  */ s32 sceneScaleCurrent; // 16.16 sceneScale, stepped by sceneScaleStep
    /* 0x94  */ s32 sceneScaleStep; // Scene scale interpolation delta per frame
    /* 0x98  */ s16 shakeActive; // Camera shake is running
    /* 0x9A  */ s16 shakeFrames; // Shake frames left
    /* 0x9C  */ s16 shakeStopWhenFinished; // Shake was started towards 0: snap to 0 and stop when it ends
    /* 0x9E  */ undefined16 pad9E;
    /* 0xA0  */ s32 shakeAmplitudeX; // 16.16; the camera offset is rand() * its integer part
    /* 0xA4  */ s32 shakeAmplitudeY;
    /* 0xA8  */ s32 shakeAmplitudeZ;
    /* 0xAC  */ s32 shakeStepX;
    /* 0xB0  */ s32 shakeStepY;
    /* 0xB4  */ s32 shakeStepZ;
    /* 0xB8  */ s16 savedCameraDirection; // Saved by FieldScriptSaveCameraState
    /* 0xBA  */ undefined16 padBA;
    /* 0xBC  */ s32 savedSceneScrZ;
    /* 0xC0  */ s16 savedSceneDIP;
    /* 0xC2  */ undefined16 padC2;
    /* 0xC4  */ SVECTOR worldRotation;
    /* 0xCC  */ SVECTOR worldTranslation;
    /* 0xD4  */ MATRIX worldToScreenMatrix;
    /* 0xF4  */ MATRIX worldScaleMatrix; // ScaleMatrix of g_WorldScale; actor matrices are composed with it
    /* 0x114 */ MATRIX worldRotationMatrix;
} FieldScene; // Size: 0x134

typedef struct {
    /* 0x0  */ s16 x0;
    /* 0x2  */ s16 y0; // Height?
    /* 0x4  */ s16 z0;
    /* 0x6  */ s16 x1;
    /* 0x8  */ s16 y1; // Unused?
    /* 0xA  */ s16 z1;
    /* 0xC  */ s16 x2;
    /* 0xE  */ s16 y2; // Unused?
    /* 0x10 */ s16 z2;
    /* 0x12 */ s16 x3;
    /* 0x14 */ s16 y3; // Unused?
    /* 0x16 */ s16 z3;
} FieldTriggerZone; // Size: 0x18

extern FieldTriggerZone* g_pFieldTriggerZones;



typedef struct {
    DRAWENV drawEnvs[2];
    DISPENV dispEnv;
    u_long ot1[0x1000];
    int unk1;
    u_long ot2[0x1000];
    int unk2;
    u_long ot3[0x8];
} RenderContext;

typedef struct {
    SVECTOR vertices[4];
    POLY_FT4 polys[2];
} Quad;

typedef struct {
    short x;
    short y;
    short z;
    short w;
} SVec4;

typedef struct {
    // 0x800b11ac
    DR_MODE drawModes[10];
    
    // 0x800b1224
    RECT rects[10];

    // 0x800b1274
    POLY_FT4 polygons[10];

    // 0x800b1404
    SVECTOR vectors[20]; // Vectors for RotAverage4
} ZoomFadeEffect;

// Random assortment of control-related things
typedef struct {
    short isPlayerControlLocked;
    short angle; // Script control angle, added to a walkmesh material angle
    u_short controllerBtnMask;
} FieldControl;

// FieldControl::isPlayerControlLocked
#define FIELD_CONTROL_LOCKED (-1)
#define FIELD_CONTROL_UNLOCKED 0


extern ZoomFadeEffect g_FieldZoomFadeEffect;

#define SYSTEM_MODE_PC_HDD 0x0
#define SYSTEM_MODE_CD_ROM 0x1

extern int g_FieldSystemMode;

extern int g_FieldCurRenderContextIndex;
extern int g_FieldRenderContextUseOT2;
extern RenderContext* g_FieldCurRenderContext;
#define FIELD_RENDER_CONTEXT_COUNT 2

extern RenderContext g_FieldRenderContexts[FIELD_RENDER_CONTEXT_COUNT];

// Shared by several field units
extern void FieldActorApplyRotationAndScale(int);
extern s32 FieldArchiveTryDataSync(void);
extern void FieldBeginWdsFileLoad(void);
extern void FieldBrightenVramCluts(void);
extern int FieldCharacterIdToPartySlot(int characterId);
extern void FieldClearAndSwapOTag(void);
extern void FieldCopyScreenToFadeTexture(void);
extern void FieldCreateActorSprite(s32, s32, void*, s32, s32, s32, s32);
extern void FieldDisplay(void);
extern void FieldDistortionFree(void);
extern void FieldDistortionSetTarget(int t1, int t2, int t3, int t4, int t5, int t6, int duration);
extern void FieldFadeIn(int duration);
extern void FieldFree(void);
extern void FieldFreePendingAudioManager(void);
extern int FieldGetPlayerActorDirection(void);
extern long FieldGetVec1Magnitude(long);
extern long FieldGetVec2Magnitude(long, long);
extern void FieldLoad(void);
extern void FieldLoadFont(void);
extern void FieldMoveStoredImageToHeap(int nHeapType);
extern void FieldPartyMemberBoardGear(s32);
extern int FieldPartySlotToCharacter(int);
extern void FieldPlaySoundOnPair(int, int);
extern void FieldPollControllers(void);
extern void FieldRecordLeaderTrail(int actorIndex);
extern void FieldRenderSync(void);
extern void FieldRenderSyncAndFlush(void);
extern void FieldRenderWorldFrame(void);
extern void FieldResetActorSoundSlots(void);
extern void FieldResetPortraitSlots(void);
extern void FieldRestoreScreenImage(void);
extern void FieldSnapPartyToPlayer(void);
extern void FieldStoreScreenImage(void);
extern void FieldUpdateActorRenderModes(void);
extern void FieldUpdateFrame(void);
extern int FieldWalkmeshFindTriangle(int x, int z, int walkmeshId, SVECTOR* pOut, VECTOR* pNormal);
extern void FieldZoomFadeEffectUpdate(void);
extern s32 g_FieldActiveActorCount;
extern void* g_FieldActorModelSlotDataBuffers[];
extern void* g_FieldActorModelSlotSpriteBuffers[];
extern s32 g_FieldActorUpdateComplete;
extern s32 g_FieldBattleGate;
extern s32 g_FieldBattlingGate;
extern u16 g_FieldButtonPollMask; // Mask of buttons polled by the field
extern RECT g_FieldCompassClutRect[]; // LoadImage rect of those CLUTs
extern s32 g_FieldCurActorIndex; // Current actor index
extern u_char g_FieldDisableActorRender;
extern int g_FieldDistortionBuffersAllocated;
extern DR_MODE g_FieldDrawModes[2][0x10];
extern s32 g_FieldFadeDuration;
extern s32 g_FieldFadeMode;
extern short g_FieldFadedOut;
extern RECT g_FieldFadedPaletteRect;
extern s32 g_FieldFrameBufferIndex;
extern s32 g_FieldGameStateChangeRequest;
extern void* g_FieldGearOverlayBuffer;
extern s32 g_FieldInitialWdsBankIndex;
extern s16 g_FieldJumpStandStillFrames; // Frames the player has gone without moving while interacting
extern s32 g_FieldMapNumChanged;
extern s32 g_FieldMapTransitionGate;
extern s32 g_FieldMode;
extern MATRIX g_FieldModelRotationMatrix;
extern MATRIX g_FieldModelScreenMatrix;
extern s32 g_FieldModelScriptActorIndex;
extern s32 g_FieldModelScriptWordIndex;
extern s32 g_FieldNextGameState;
extern s16 g_FieldNumPartyMembersMasks[4];
extern s32 g_FieldPartyModelLoadState;
extern s32 g_FieldPlayerInputEnabled;
extern s32 g_FieldPortraitSlotCursor; // which portrait slot the next allocation starts from
extern MATRIX g_FieldPreviousViewMatrix;
extern s32 g_FieldRequestCode;
extern void* g_FieldSavedFramebuffer1;
extern void* g_FieldSavedFramebuffers[];
extern SoundWDSEntry* g_FieldSavedWdsEntrySlot3;
extern u8 g_FieldSceneLoaded;
extern s32 g_FieldScratchpadOffset;
extern s32 g_FieldScreenImageStored;
extern s32 g_FieldScreenRestorePending;
extern s32 g_FieldScreenScrollX;
extern s32 g_FieldScreenScrollY;
extern s16 g_FieldScreenStripSpritesEnabled;
extern s32 g_FieldSkipCounter;
extern s32 g_FieldSpecialAnimLoadPending;
extern s32 g_FieldTransitionActive;
extern s32 g_FieldTransitionBusyFlag;
extern s32 g_FieldWalkOverrideActive;
extern s32 g_FieldWalkOverrideY;
extern s32 g_FieldWdsBankReloadPending;
extern s32 g_FieldZoomFadeScale;
extern s32 g_pFieldHeapTopMarker;

extern int FieldAllocScratchpad(int size);
extern void FieldAdvanceGameState(int state);
extern int FieldAnyActorUsesOT2(void);
extern int FieldCameraFindBoundaryEdge(VECTOR* pPos, SVECTOR* pPoints, SVec4* pOut);
extern s32 FieldCheckLoadsPending(void);
extern void FieldClearAndSwapOTagInternal(void);
extern void FieldCopyScreenToVram(int x, int y);
extern void FieldEnterScene(void);
extern void FieldFreeScratchpad(int size);
extern int FieldGetMouseState(int controllerIndex, int* pOut);
extern long FieldGetVec3Magnitude(long x, long y, long z);
extern void FieldImageConvert24BitTo15Bit(int nIndex);
extern void FieldInitCompassQuad(Quad* pPart, int x, int y, int tex);
extern void FieldInitCompassShadowQuads(void);
extern void FieldInitScreenStripSprites(void);
extern void FieldInitShadowQuad(Quad* pQuad);
extern void FieldInitializeControllersAndMouse(void);
extern void FieldInitializeRenderContexts(void);
extern s32 FieldInventoryFindEmptySlotById(s32 itemId);
extern s32 FieldInventoryFindSlotById(s32 itemId);
extern u_char* FieldInventoryGetIdsArray(int itemId);
extern u_char* FieldInventoryGetQuantitiesArray(int itemId);
extern void FieldLoadAndCreateObjectModels(void);
extern void FieldLoadTIM(u_long* pTimData);
extern int FieldMathInterpolateAngle(int from, int to, int delta);
extern void FieldMatrixCopyRotation(MATRIX* dest, MATRIX* source);
extern void FieldMatrixCopyTranslation(MATRIX* dest, MATRIX* source);
extern void FieldMatrixLookAt(MATRIX* pMatLookAt, VECTOR* pEye, VECTOR* pAt, VECTOR* pUp);
extern void FieldMatrixSetIdentity(MATRIX* dest);
extern void FieldRenderFrame(void);
extern void FieldRenderQuad(u_long* ot, Quad* pQuad, MATRIX* pMatTransform, int renderContext);
extern void FieldRenderQuadScreenRect(u_long* ot, Quad* pQuad, MATRIX* pMatTransform, int renderContext);
extern void FieldResetCamera(void);
extern void FieldRunMapTransition(void);
extern void FieldRunMenu(void);
extern void FieldRunScriptFadeEffect(void);
extern void FieldRunStreamedSequence(void);
extern void FieldScheduleRandomEncounters(void);
extern void FieldSetClipDimensions(int x, int y, int w, int h);
extern void FieldSetControllerBuffers(void* controllerBuffer1, void* controllerBuffer2);
extern void FieldSetMatrix(MATRIX* pOut, int x0, int x1, int x2, int x3, int x4, int x5, int x6, int x7, int x8);
extern void FieldSetMouseLimits(int minX, int maxX, int minY, int maxY);
extern void FieldSetMousePosition(int mouseIndex, int xMovement, int yMovement);
extern void FieldSetMouseSpeed(u_short xSpeed, u_short ySpeed);
extern void FieldSetScreenDimensions(void);
extern void FieldShowAreaMap(void);
extern int FieldTickSkipCounter(void);
extern void FieldUpdateActors(void);
extern void FieldUpdateGearToggleBlocked(void);
extern void FieldUpdateLineScrolls(void);
extern int FieldUpdateRandomEncounter(void);
extern void FieldWaitForArchiveSync(void);
extern void FieldWaitForSceneMapFileLoad(void);
extern void FieldZoomFadeEffectInitialize(int nSemiTrans, int nABR);
extern void FieldZoomFadeEffectLoadTextures(int nSemiTrans, int nABR);
extern void FieldZoomFadeEffectSetPolygonColor(int color);

// The text crawl and the sprite sheets drawn over the field
extern void FieldDrawScreenStripSprites(void);
extern void FieldDrawSprite(int index, int x, int y, int type);
extern void FieldDrawTextCrawl(void);
extern void FieldFreeSpriteList(void);
extern void FieldFreeSpritePrimitives(void);
extern void FieldFreeTextRender(void);
extern void FieldInitSpriteList(void);
extern void FieldInitSpriteSheetPrims(void);
extern void FieldInitTextRender(void);
extern void FieldSetSpriteColor(int index, int red, int green, int blue);
extern void FieldUpdateSpriteSheetPrims(void);
extern void FieldUpdateTextRender(void);
extern void FieldUploadTextCrawlTextures(void);

// Sequences, wave banks and the sounds actors play
extern void FieldAdvanceSedsSequence(void);
extern void FieldClearActorSoundSlots(void);
extern int FieldFinishWdsFileLoad(void);
extern void FieldFreeSedsFile(void);
extern void FieldLoadSedsFile(int unused);
extern void FieldLoadStreamSeds(void);
extern void FieldPlaySoundElementPair(int soundId, int volume, int pan, int pairIndex);
extern void FieldReleaseActorSoundSlot(u_int actorIndex);
extern void FieldStartWdsBankLoad(int bankIndex, int unused);
extern void FieldStopSedsPlayback(void);
extern void FieldUpdateProximitySoundSlots(void);
extern int FieldUpdateWdsAndAudioLoad(s32 bankIndex);

// The two pads as FieldPollControllers last sampled them
extern u16 g_FieldP1ButtonsHeld;
extern u16 g_FieldP1ButtonsNewlyPressed;
extern u16 g_FieldP1ButtonsPressRepeat;
extern u16 g_FieldP2ButtonsHeld;
extern u16 g_FieldP2ButtonsNewlyPressed;
extern u16 g_FieldP2ButtonsPressRepeat;
// Read by the menu and the shop as their mode when a script opens them
extern u16 g_FieldScriptMainMenuMode;
extern s32 g_FieldFadeUpdateMode; // Fades advance only while FIELD_FADE_UPDATE_ENABLED, the one value FieldMain stores
extern s32 g_FieldProfileStartTime; // A VSync(1) sample
extern u16 g_FieldCompassClut[]; // CLUT copied once per direction into g_FieldCompassDirectionCluts
extern Quad g_FieldCompassQuads[]; // The compass plate (0x0-0xF), its four markers, the needle (0x14), then the shadows
extern void FieldMatrixCopy(MATRIX* dest, MATRIX* source);
extern int FieldInventoryAddItem(u_int nItemId);
extern void FieldReleaseWdsEntry(void);
extern u16* g_FieldFadedPaletteBuffer;

// Field archive entry of the first full-screen map image; the area map and the script
// image handler add an image number to it
#define FIELD_MAP_IMAGE_FIRST_FILE 0x7FB

// Field archive entries: the texture file of the UI, the overlay that runs the streamed
// gear models and, two to a model, the files of those models
#define FIELD_UI_TEXTURE_FILE 0xA7
#define FIELD_GEAR_OVERLAY_FILE 0x6B9
#define FIELD_ARCHIVE_MODEL_ENTRY 0x6BA

// The size of each of g_PartyDataBuffers
#define FIELD_PARTY_DATA_BUFFER_SIZE 0x14000

// g_FieldRequestCode while no field request is pending
#define FIELD_REQUEST_CODE_NONE 0xFF

// g_FieldPartyModelLoadState while no party model is being loaded
#define FIELD_PARTY_MODEL_LOAD_IDLE 0xFF
// g_FieldGearToggleBlockedOverride value that leaves the computed material alone
#define FIELD_GEAR_TOGGLE_OVERRIDE_NONE 0xFF
// g_FieldFadeDuration after a transition
#define FIELD_FADE_DURATION_DEFAULT 32
// The second render context's buffer sits this far down VRAM
#define FIELD_SECOND_BUFFER_Y 0x100
// g_GameRequestedWdsBankIndex while no bank is asked for
#define FIELD_WDS_BANK_NONE 0xFF
// g_FieldButtonPollMask: every button, and all but the four directions
#define FIELD_BUTTON_POLL_ALL 0xFFFF
#define FIELD_BUTTON_POLL_NO_DIRECTIONS 0xFFF
// VRAM position of the copy of the screen the field fades and draws images over
#define FIELD_SCREEN_VRAM_X 0x2C0
#define FIELD_SCREEN_VRAM_Y 0x100
#define FIELD_SCREEN_CENTER_X (SCREEN_WIDTH / 2)
#define FIELD_SCREEN_CENTER_Y (SCREEN_HEIGHT / 2)
// g_GameSceneMapNum: the map's number, the bits below the gear skin ones, and the two
// bits that run the map with the party in its gears
#define FIELD_MAP_NUM_MASK 0xFFF
#define FIELD_MAP_NUM_BITS 0x3FFF
#define FIELD_MAP_GEAR_SKINS_MASK 0xC000
// Field archive entry a party member's skin file sits at, above its skin id, and the
// g_GamePartyMemberSkins value of a member with none
#define FIELD_PARTY_SKIN_ARCHIVE_OFFSET 5
#define FIELD_PARTY_SKIN_NONE 0xFF
// Sound levels: full volume and the middle of the pan range
#define FIELD_SOUND_VOLUME_MAX 127
#define FIELD_SOUND_PAN_CENTER 64
// Entries of the leader's trail the followers walk
#define FIELD_PARTY_TRAIL_LENGTH 32
// One of the eight facing directions
#define FIELD_ANGLE_DIRECTION_STEP 0x200
// Width of the double-width screen modes
#define FIELD_SCREEN_HIRES_WIDTH 640
// Entries of RenderContext::ot3
#define FIELD_OT3_SIZE 8
// What FieldMain leaves the field for, FieldAdvanceGameState's argument
#define FIELD_EXIT_BATTLE 0
#define FIELD_EXIT_WORLD_MAP 1
#define FIELD_EXIT_BATTLING 2
#define FIELD_EXIT_NEXT_GAME_STATE 3
// g_FieldFadeMode: how FieldRunMapTransition leaves one map and shows the next
#define FIELD_TRANSITION_ZOOM 0              // zoom out to black
#define FIELD_TRANSITION_WHITE 1             // zoom through white
#define FIELD_TRANSITION_ZOOM_LOADING 2      // zooms while the map image loads
#define FIELD_TRANSITION_ZOOM_AFTER_LOAD 3   // holds the old screen over the new map
#define FIELD_TRANSITION_ZOOM_LOADING_HELD 4 // as ZOOM_LOADING, screen already copied
#define FIELD_TRANSITION_COPY_AFTER_LOAD 5   // as ZOOM_AFTER_LOAD, from a second copy
#define FIELD_TRANSITION_BLACK 6             // plain fade out and in
// Each of r0/g0/b0 of a textured primitive drawn untinted
#define FIELD_COLOR_NEUTRAL 0x80
// The pending request: the low bits are the MENU_OVERLAY_* (system/menu.h) that serves
// it. A script asks for the main menu with MENU_OVERLAY_MAIN, the player's button with
// the FIELD_REQUEST_MAIN_MENU bit
#define FIELD_REQUEST_MAIN_MENU 0x80
#define FIELD_REQUEST_CODE_MASK 0x7F

// g_FieldMode: how the streamed sequence runs. FIELD_MODE_PLAYBACK keeps the stream
// frames coming, FIELD_MODE_STEP is the one that is stepped by hand
#define FIELD_MODE_PLAIN 0
#define FIELD_MODE_PLAYBACK 1
#define FIELD_MODE_STEP 2
// What every slot of g_FieldState.encounterSlots is reset to before the distinct step
// counts are drawn, so a slot still holding it was never filled
#define FIELD_ENCOUNTER_SLOT_EMPTY 0xFFFF
// FieldScene.flags, beside FIELD_SCENE_INTERPOLATING_SCREEN_Z
#define FIELD_SCENE_INTERPOLATING_SCALE 0x1
#define FIELD_SCENE_INTERPOLATING_DIP 0x8
// The field fades between black and this 16.16 fixed point polygon colour (>> 16 is the
// 0..0xFF channel value)
#define FIELD_FADE_COLOR_MAX 0x800000
// g_FieldZoomFadeScale is ramped by the step per frame up to the maximum (0x1000 is 1:1)
#define FIELD_ZOOM_FADE_SCALE_MAX 0x22C0
#define FIELD_ZOOM_FADE_SCALE_STEP 0x20
// The Field*Gate flags and g_FieldGameStateChangeRequest: OPEN while that exit from the
// field (or that map change) is pending
#define FIELD_GATE_OPEN 0
#define FIELD_GATE_CLOSED (-1)
// g_GameWdsBankLoadState: a wave bank is still loading, or none is
#define FIELD_WDS_LOAD_PENDING (-1)
#define FIELD_WDS_LOAD_IDLE 0
// g_GameStagedFileTag while no staged file is held
#define FIELD_STAGED_FILE_TAG_NONE (-1)
// g_FieldFadeUpdateMode: the value the fades advance in
#define FIELD_FADE_UPDATE_ENABLED 2
// The field archive holds this many entries per map
#define FIELD_ARCHIVE_ENTRIES_PER_MAP 2
// VRAM layout of the gear models' textures and CLUTs: slot N's page sits this far left
// of the first one and its CLUT this many rows below the first
#define FIELD_MODEL_TEXTURE_X 0x240
#define FIELD_MODEL_TEXTURE_Y 0x100
#define FIELD_MODEL_TEXTURE_WIDTH 0x40
#define FIELD_MODEL_CLUT_Y 0xFC

extern void FieldClampPolyFT4UVs(POLY_FT4* poly, short u0, short v0, short u1, short v1, short u2, short v2, short u3, short v3);

extern void FieldPartyMemberLeaveGear(s32 partyIndex);

#endif
