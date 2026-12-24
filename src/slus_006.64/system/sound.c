#include "common.h"
#include "system/sound.h"
#include "psyq/kernel.h"
#include "psyq/libspu.h"
#include "psyq/libspu_regs.h"
#include "psyq/libapi.h"

s32 SoundCalculateEnvelopeDelta(s32 value, s16 divisor, s16 mode);
s32 SoundEnvelopeStepTriangle(AudioEnvelope* pEnvelope);
s32 SoundEnvelopeStepTriangleHalfRate(AudioEnvelope* pEnvelope);
//----------------------------------------------------------------------------------------------------------------------
// SOUND SYSTEM LIMITS, IDS AND FLAGS
//----------------------------------------------------------------------------------------------------------------------
#define SOUND_EFFECT_CHANNEL_COUNT_MIN      4
#define SOUND_EFFECT_CHANNEL_COUNT_MAX      16
#define SOUND_SPU_MEMORY_SIZE               0x80000 // end of SPU RAM, the address space the block list tiles
#define SOUND_HEAP_SIZE                     0x6300  // the sound heap SoundInitialize carves out of g_SoundHeapStorage
#define SOUND_VOLUME_MAX                    0x7FFF  // 16-bit signed volume ceiling
#define SOUND_PAN_CENTER                    0x4000
#define SOUND_PAN_MAX                       0x7F00
#define SOUND_PAN_CENTER_GAIN               0x5A00  // each side's share at the center of the pan law
#define SOUND_MASTER_VOLUME_DEFAULT         0x3FFF  // master volume SoundInitialize starts the game at
#define SOUND_CD_MIX_VOLUME_DEFAULT         0x80    // CD mix level SoundInitialize applies, full scale on a CdlATV
#define SOUND_FILE_VERSION                  0x101   // .sed file format version SoundValidateFile expects
#define SOUND_ERR_HEAP_ALLOC_FAILED         0x1E    // SoundHandleError id for a failed sound-heap allocation
// SoundHandleError ids, each one naming the failure its call site has just detected
#define SOUND_ERR_INVALID_MANAGER            0x5     // no usable AudioManager: NULL argument or not in g_SoundAudioManagerListHead
#define SOUND_ERR_INVALID_SEQ_HEADER         0xA     // SoundUnkDebug0 rejected pManager->pSeqHeader
#define SOUND_ERR_INVALID_SEDS               0xB     // SoundValidateFile rejected the file SoundRemoveSedsEntry is removing
#define SOUND_ERR_SEDS_NOT_FOUND             0x10    // the SoundFile is not in g_SoundSedsLinkedList
#define SOUND_ERR_WDS_NOT_FOUND              0x11    // the SoundWDSEntry is not in g_SoundWdsLinkedList
#define SOUND_ERR_WDS_ALREADY_LOADED         0x16    // SoundFindWdsEntry already finds this WDS id
#define SOUND_ERR_SPU_MEMORY_ALLOC_FAILED    0x1F    // SoundSpuMemoryAllocateWDS returned 0
#define SOUND_ERR_REVERB_ALLOC_FAILED        0x20    // the reverb work area block could not be allocated
#define SOUND_ERR_SPU_MEMORY_FREE_FAILED     0x24    // SoundSpuMemoryFreeBlock did not return the address it was handed
#define SOUND_ERR_ALREADY_INITIALIZED        0x28    // bit 15 is already set, as the 0xB801 SoundInitialize writes leaves it
#define SOUND_ERR_NOT_INITIALIZED            0x29    // g_SoundControlFlags is 0, so there is nothing to shut down
#define SOUND_REVERB_MEMORY_NONE            (-1)    // g_SoundReverbMemoryHandle before the work area is allocated
#define SOUND_REVERB_TYPE_NONE              0xFF    // g_SoundReverbType before any reverb type is set
#define SOUND_REVERB_TYPE_NO_CHANGE         (-2)    // SoundSetReverbModeWithAllocation leaves the SPU alone
// SoundSetAudioManagerBackupState modes
#define SOUND_MANAGER_BACKUP_DISCARD        0
#define SOUND_MANAGER_BACKUP_SAVE           1
#define SOUND_MANAGER_BACKUP_RESTORE        2
// g_SoundControlFlags bits (the handler bit 2 is SOUND_CTL_FLAG_IRQ_HANDLER in sound.h)
#define SOUND_CTL_FLAG_EVENT_ENABLED        (1 << 0)  // g_SoundTimerEvent is enabled
#define SOUND_CTL_FLAG_ERROR_REPORTED       (1 << 3)  // SoundHandleError has already loaded and played the error sounds
#define SOUND_CTL_FLAG_SKIP_DUPLICATE_CHECK (1 << 7)  // SoundAddSedsEntry adds files whose sedId is already in the list
#define SOUND_CTL_FLAG_REVERB_TRANSFER      (1 << 5)  // the reverb work area upload is in progress
#define SOUND_CTL_FLAG_MUTED                (1 << 6)  // every voice silenced, the timer handler does nothing
#define SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED (1 << 11) // gate the SoundPlaySoundEffect* family tests
#define SOUND_CTL_FLAG_REVERB_ENABLED       (1 << 12) // managers apply their reverb settings to the SPU
#define SOUND_CTL_FLAG_CD_MIX               (1 << 14) // the CD input mix is pushed to the SPU on init and on every volume mode change
#define SOUND_CTL_MASK_VOLUME_MODE          ((1 << 8) | (1 << 9) | (1 << 10)) // SoundGetVolumeMode decodes it and reports 0 while it is clear
#define SOUND_CTL_FLAG_STEREO               (1 << 8)  // voices are panned and the CD mix keeps left and right apart
#define SOUND_CTL_FLAG_INVERT_PHASE         (1 << 9)  // SoundSetVolumeWithPhase negates one side of the volume
#define SOUND_CTL_FLAG_INVERT_PHASE_SWAPPED (1 << 10) // the same with the sides swapped
#define SOUND_CTL_FLAG_EFFECT_REVERB        (1 << 13) // sound effect scripts may route their voices to the reverb
#define SOUND_CTL_FLAG_INITIALIZED          (1 << 15)
// AudioManager.flags bits (bit 15 is what SoundAudioManagerIsActive reports)
#define SOUND_MANAGER_FLAG_IN_PLACE         (1 << 14) // manager lives in caller-provided memory, do not free it
#define SOUND_MANAGER_FLAG_PLAYING          (1 << 15)
#define SOUND_MANAGER_FLAG_SEQUENCE_LOADED  (1 << 0)  // pSeqHeader has been read into the manager's fields
#define SOUND_MANAGER_FLAG_SOUND_EFFECT     (1 << 1)  // the sound-effect manager, set by SoundResetAudioManager
#define SOUND_MANAGER_FLAG_BACKUP_SAVED     (1 << 4)  // pBackup holds a snapshot of the manager
#define SOUND_MANAGER_FLAG_SEEKING     (1 << 5)  // fast-forwarding to seekBar, the elements are not mixed meanwhile
#define SOUND_MANAGER_FLAG_NEEDS_ACTIVATION (1 << 8)  // playback resumes once a non-zero volume arrives
// SoundTransferCommand.commandType, the rest of the family is SOUND_SPU_COMMAND_WRITE/READ in sound.h
#define SOUND_SPU_COMMAND_READ_DECODED_ALL      0x3
#define SOUND_SPU_COMMAND_READ_DECODED_CDONLY   0x4
// AudioElement.active_flag bits (the percussion, hold, rest and instrument bits are SOUND_CHANNEL_* in sound.h)
#define SOUND_CHANNEL_ACTIVE                0x1     // element is playing and gets stepped
#define SOUND_CHANNEL_MUTED                 0x20    // silenced by SoundMuteElementsByFlags
#define SOUND_CHANNEL_NTOE                  0x200   // the 0x81 script command sets it, 0x80 and the 0xB0/0xB1 pair clear it
#define SOUND_CHANNEL_NO_REVERB             0x2     // the sound file asks for no reverb on its effects
#define SOUND_CHANNEL_FIXED_VOLUME          0x8     // sound effect: note bytes do not set the volume
#define SOUND_CHANNEL_TIE_ALL               0x800   // every note sets SOUND_CHANNEL_NTOE
#define SOUND_CHANNEL_NOTE_FOLLOWS          0x1000  // another note comes next, this one is released early
// Script bytes below SOUND_SCRIPT_COMMAND_FIRST are notes; the rest index g_SoundScriptHandlers
#define SOUND_SCRIPT_COMMAND_FIRST          0x80
#define SOUND_SCRIPT_CMD_REST               0x80    // SoundScriptRestNote
#define SOUND_SCRIPT_CMD_FERMATA            0x81    // SoundScriptFermata
#define SOUND_SCRIPT_CMD_REPEAT_OR_END      0x90    // SoundScriptRepeatOrEnd
#define SOUND_SCRIPT_CMD_LOOP_END           0x99    // SoundScriptLoopEnd
#define SOUND_SCRIPT_CMD_LOOP_EXIT          0x9A    // SoundScriptLoopExitIfDone
#define SOUND_SCRIPT_CMD_TIE_ALL_ON         0xB0    // SoundScriptSetActiveFlag800
#define SOUND_SCRIPT_CMD_TIE_ALL_OFF        0xB1    // SoundScriptClearActiveFlag800
// AudioElement.gateRatio, the sixteenths of a note it sounds for, and the gate of a tied note
#define SOUND_GATE_RATIO_FULL               16
#define SOUND_GATE_TICKS_NONE               0x7FFF
#define SOUND_QUICK_RELEASE_RATE            6       // release rate that cuts a voice off quickly
// AudioElement.status_flags bit 0 (the rest of the field is SOUND_STATUS_* in sound.h)
#define SOUND_STATUS_KEY_ON                 0x1     // SoundSetElementsStatusFlag1 queues it, the element mixer assigns and keys the voice on
// AudioElement.rampFlags: one bit per interpolator the element runs
#define SOUND_RAMP_FLAG_NOTE                0x1     // noteFrames/noteStep slide the pitch
#define SOUND_RAMP_FLAG_NOTE_ENDLESS        0x2     // the pitch slide does not count noteFrames down
#define SOUND_RAMP_FLAG_SLIDE               0x4     // slideFrames is set, the note glides from currentNote to nextNote
#define SOUND_RAMP_FLAG_ELEMENT_VOLUME      0x8     // elementVolumeFrames/elementVolumeStep
#define SOUND_RAMP_FLAG_PAN                 0x10    // panFrames/panStep
#define SOUND_RAMP_FLAG_VOLUME              0x20    // volumeFrames/volumeStep
#define SOUND_RAMP_FLAG_QUEUED              0x100   // a ramp waits in `ramp`, installed into the element-volume ramp
// AudioElement.voice_data.modeFlags: one bit per SPU voice flag register the voice is routed into
#define SOUND_VOICE_MODE_PITCH_MODULATION   0x10
#define SOUND_VOICE_MODE_NOISE              0x20
#define SOUND_VOICE_MODE_REVERB             0x40
// SoundVoiceData.flags: one bit per SPU voice register group the element scripts rewrite
#define SOUND_VOICE_FLAG_VOLUME             0x1
#define SOUND_VOICE_FLAG_PITCH              0x4
#define SOUND_VOICE_FLAG_ADDRESS            0x8     // sample start and loop address
#define SOUND_VOICE_FLAG_ATTACK             0x10
#define SOUND_VOICE_FLAG_DECAY              0x20
#define SOUND_VOICE_FLAG_SUSTAIN            0x40
#define SOUND_VOICE_FLAG_RELEASE            0x80
#define SOUND_VOICE_FLAG_SUSTAIN_LEVEL      0x100
#define SOUND_VOICE_FLAG_NOISE              0x2000  // the noise scripts set it with SpuSetNoiseClock, the voice update rewrites noise_mode
#define SOUND_VOICE_FLAG_PITCH_MOD          0x1000  // rewrite the pitch modulation mask
#define SOUND_VOICE_FLAG_REVERB             0x4000  // rewrite the reverb mask
#define SOUND_VOICE_FLAG_EVERYTHING         0xFFFF  // rewrite every register, on a new voice or sample
#define SOUND_VOICE_FLAG_ALL                (SOUND_VOICE_FLAG_VOLUME | SOUND_VOICE_FLAG_PITCH | SOUND_VOICE_FLAG_ATTACK | SOUND_VOICE_FLAG_DECAY | SOUND_VOICE_FLAG_SUSTAIN | SOUND_VOICE_FLAG_RELEASE | SOUND_VOICE_FLAG_SUSTAIN_LEVEL)
// AudioEnvelope.flags bits
#define SOUND_ENVELOPE_FLAG_ENABLED         0x1
#define SOUND_ENVELOPE_FLAG_RESTART_ON_NOTE 0x2     // an enabled envelope starts over with each note
#define SOUND_ENVELOPE_FLAG_HALF_RATE       0x4     // the reloaded count doubles, the envelope steps every other tick
#define SOUND_ENVELOPE_FLAG_DESCENDING      0x8     // the step handlers negate delta while this is set
#define SOUND_ENVELOPE_RAMP_SCALE           0x400   // rampStep at full speed, and the rampLevel the step is scaled below
// The mode byte of the envelope commands
#define SOUND_ENVELOPE_MODE_WAVE_MASK       0xF
#define SOUND_ENVELOPE_MODE_NO_RESTART      0x10
#define SOUND_EFFECT_ELEMENT_COUNT          16      // elements of the sound-effect manager SoundInitialize creates
#define SOUND_EFFECT_ELEMENT_PAIR_COUNT     2       // elements one sound-effect pair spans, what g_SoundEffectElementPairCount reports
#define SOUND_EFFECT_ELEMENT_PAIR_STRIDE    8       // the two elements of a pair sit this far apart in the table, so bit 3 picks the half
// AudioElement.requestFlags, the high byte of SoundStartEffectElements' element argument
#define SOUND_REQUEST_SEQUENCE              0x10    // a sequence's track
#define SOUND_REQUEST_FREE_PAIR             0x2000
#define SOUND_REQUEST_RESERVED_PAIR         0x6000
#define SOUND_REQUEST_LAST_PAIR             0x8000
#define SOUND_REQUEST_STEAL_LIMIT           0x21    // the pair allocator only takes an element whose byte is below this
#define SOUND_RESERVED_PAIR_ELEMENT         12      // first element of SoundPlaySoundEffectOnReservedPair's pair
#define SOUND_EFFECT_PAIR_VOLUME            0x6000  // level the pair play helpers start a sound effect at
#define SOUND_ELEMENT_VOLUME_DEFAULT        0x6000  // a sequence track's volume before its first note
#define SOUND_ELEMENT_VOLUME_FULL           0x7F000000 // AudioElement.elementVolume, 16.16
// SoundVoiceData.priority: a voice is not taken from a higher one
#define SOUND_VOICE_PRIORITY_SEQUENCE       0x100
#define SOUND_VOICE_PRIORITY_EFFECT         0x200
// Tempo and the 8.8 scale applied to it
#define SOUND_TEMPO_DEFAULT                 102
#define SOUND_TEMPO_SCALE_UNITY             0x100
#define SOUND_SPU_RESERVED_SIZE             0x1010  // bytes at the start of SPU RAM no block is placed in
#define SOUND_EFFECT_CHANNEL_COUNT_DEFAULT  8       // g_SoundSoundEffectChannelCount until the game changes it
#define SOUND_PERCUSSION_TABLE_SIZE         0x180   // tail added to a manager's allocation when it carries a percussion map
#define SOUND_UPLOAD_BUFFER_SIZE            0x840   // SoundInitiateReverbWorkAreaTransfer's SPU write buffer, sized so a whole tail fits
#define SOUND_UPLOAD_CHUNK_SIZE             0x800   // largest SPU write SoundExecuteReverbWorkAreaTransfer queues at a time
#define SOUND_TRANSFER_QUEUE_PENDING_LIMIT  6       // SoundTransferQueueSync reports busy at this many queued commands, short of SOUND_TRANSFER_QUEUE_SIZE
#define SOUND_TICKS_PER_WHOLE_NOTE          192     // a beat divisor of 4 splits this into 48 ticks per beat
#define SOUND_DEFAULT_BEATS_PER_BAR         4       // beatsPerBar (and its mirror at 0x3E) before a time signature command
#define SOUND_DEFAULT_BEAT_DIVISOR          4       // beatDivisor that makes ticksPerBeat SOUND_TICKS_PER_WHOLE_NOTE / 4
#define SOUND_TIMER_RELOAD                  0x44E8  // RCnt2 reload count: one SoundTimerInterruptHandler per 1/240 s
#define SOUND_TIMER_TICKS_PER_SECOND        240     // what SoundGetAudioManagerPlayTime divides playTime by to reach seconds
#define SOUND_SECONDS_PER_MINUTE            60      // ... and the seconds in the minute it reports next
#define SOUND_MANAGER_SEEK_TEMPO_SCALE      0x7F00  // SoundSeekAudioManagerToBar scales the tempo by this
#define SOUND_LOOP_COUNT_NONE               0xFFFF  // "no active element seen": any real loopCount compares lower

//----------------------------------------------------------------------------------------------------------------------
// SPU DECLARATIONS
//----------------------------------------------------------------------------------------------------------------------
typedef struct {
    /* 0x0 */ SpuVolume volume;
    /* 0x4 */ u16 pitch;
    /* 0x6 */ u16 addr;
    /* 0x8 */ u16 adsr[2];
    /* 0xC */ u16 volumex;
    /* 0xE */ u16 loop_addr;
} SPU_VOICE_REG;

typedef struct {
    // APF Displacement registers (1F801DC0h - 1F801DC2h)
    u16 m_dAPF1;
    u16 m_dAPF2;

    // Volume registers (1F801DC4h - 1F801DD2h)
    s16 m_vIIR;
    s16 m_vCOMB1;
    s16 m_vCOMB2;
    s16 m_vCOMB3;
    s16 m_vCOMB4;
    s16 m_vWALL;
    s16 m_vAPF1;
    s16 m_vAPF2;

    // Same Side Reflection Address registers (1F801DD4h - 1F801DD6h)
    u16 m_mLSAME;
    u16 m_mRSAME;

    // Comb Address registers (1F801DD8h - 1F801DDEh)
    u16 m_mLCOMB1;
    u16 m_mRCOMB1;
    u16 m_mLCOMB2;
    u16 m_mRCOMB2;

    // Same Side Reflection Address 2 registers (1F801DE0h - 1F801DE2h)
    u16 m_dLSAME;
    u16 m_dRSAME;

    // Different Side Reflection Address registers (1F801DE4h - 1F801DE6h)
    u16 m_mLDIFF;
    u16 m_mRDIFF;

    // Comb Address registers 3-4 (1F801DE8h - 1F801DEEh)
    u16 m_mLCOMB3;
    u16 m_mRCOMB3;
    u16 m_mLCOMB4;
    u16 m_mRCOMB4;

    // Different Side Reflection Address 2 registers (1F801DF0h - 1F801DF2h)
    u16 m_dLDIFF;
    u16 m_dRDIFF;

    // APF Address registers (1F801DF4h - 1F801DFAh)
    u16 m_mLAPF1;
    u16 m_mRAPF1;
    u16 m_mLAPF2;
    u16 m_mRAPF2;

    // Input Volume registers (1F801DFCh - 1F801DFEh)
    s16 m_vLIN;
    s16 m_vRIN;
} ReverbRegisters;

typedef struct {
    SPU_VOICE_REG voice[NUM_VOICES];
    // Volumes
    SpuVolume main_vol; // 1-bit for Volume Mode, 15-bits for Volume
    SpuVolume rev_vol; // Full 16 bits for volume

    // Voice Flags
    u16 key_on[2];
    u16 key_off[2];
    u16 chan_fm[2];
    u16 noise_mode[2];
    u16 rev_mode[2];
    u32 m_EndxFlags;

    u16 unk;

    // Memory
    u16 rev_work_addr;
    u16 irq_addr;
    u16 trans_addr;
    u16 trans_fifo;

    // Control
    u16 spucnt;
    u16 data_trans;
    u16 spustat;

    // Aux volumes
    SpuVolume cd_vol;
    SpuVolume ex_vol;

    SpuVolume main_volx;

    u32 unk2;

    ReverbRegisters m_Reverb;
} SPU_RXX;

typedef union {
    SPU_RXX _rxx;
    volatile SPU_RXX rxx;
    u16 _raw[0x100];
    volatile u16 raw[0x100];
} SpuUnion;

extern SpuUnion* g_pSoundSpuRegisters;
//----------------------------------------------------------------------------------------------------------------------

// SPU / sequencer setup entry point. Callees live further down this unit.
extern char g_SoundSpuMemoryTableStart[];
extern u8 g_SoundHeapStorage[];
extern s32 g_SoundTimerTickCounter;
extern s16 g_SoundCdVolumeFadeActive;
extern u16 g_SoundPendingSpuIrqEnable;
extern s32 g_SoundTimerTicksTotal;
extern s32 g_SoundTimerCyclesElapsed;
// State block reached through g_SoundCdSequencerState (only reader in the binary).
typedef struct {
    u16 active;      // 0x00, bit 0 = sequencer active
    u8 unk2[0x10];   // 0x02
    u16 volume;       // 0x12
    u8 unk14[0x22];  // 0x14
    s16 stream0VolumeChanged;       // 0x36
    s16 stream0LeftVolume;       // 0x38
    s16 stream0RightVolume;       // 0x3A
    u8 unk3C[0x26];  // 0x3C
    s16 stream1VolumeChanged;       // 0x62
    s16 stream1LeftVolume;       // 0x64
    s16 stream1RightVolume;       // 0x66
} SoundCdSeqState; // Size: 0x68
extern SoundCdSeqState* g_SoundCdSequencerState;
// Script interpreter tables, one entry per command byte from 0x80 up.
typedef u8* (*SoundScriptHandler)(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);

u8* SoundScriptAddDetune(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptAddDetuneFine(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptAddDetuneWord(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptAddDurationBias(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptAddElementPan(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptAddElementVolume(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptAddManagerUnk1a(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptAddNoiseClock(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptAddTempo(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptCallE5BC(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptClearActiveFlag800(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptConditionalSaveIP(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptDefaultHandler(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptDefaultSkip3(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptDisableEnvelope(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptDisableEnvelope0(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptDisableEnvelope1(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptDisableEnvelope2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptEnableEnvelope0(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptEnableEnvelope1(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptEnableEnvelope2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptFermata(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptJumpToInstrumentScript(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptLoopEnd(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptLoopExitIfDone(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptLoopStart(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptLowerOctave(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptNop(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptNop2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptNop3(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptNop4(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptNop5(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptPercussionOff(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptPercussionOn(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptRaiseOctave(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptRampTempo(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptRampVolume(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptReleaseVoiceIfEnvelopeEnded(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptRepeatOrEnd(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptRestNote(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptRestartEnvelope(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSaveOctaveAndIP(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSelectEnvelope(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSendCommandByIdWithLevels(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetActiveFlag800(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetAdsrDRAndSR(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetAdsrModes(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetAttackMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetAttackTime(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetBarAndBeat(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetCurrentEnvelopeDelta(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetCurrentEnvelopeRate(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetDecayTime(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetDetune(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetElementRamp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetElementVolume(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetElementVolumeRamp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetEnvelope0(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetEnvelope0Rate(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetEnvelope1(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetEnvelope1Rate(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetEnvelope2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetEnvelope2Rate(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetExpression(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetGateRatio(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetInstrument(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetInstrumentAndTone(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetManagerUnk1a(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetNoiseClock(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetOctave(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetPan(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetRelease(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetReleaseMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetReverb(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetSlideFrames(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetSustain(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetSustainLevel(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetSustainMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetTempo(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetTimeSignature(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetTone(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetTriangleEnvelope0(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetTriangleEnvelope1(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetTriangleEnvelope2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetVoice(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetVoiceFlags1000AndMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetVoiceFlags1000ClearMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetVoiceFlags2000AndMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetVoiceFlags2000ClearMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetVoiceFlags4000AndMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetVoiceFlags4000ClearMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSetVolume(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptSkip3(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptStartNoteRamp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptStartPanRamp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptStopElementsById(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptStopNoteRamp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
u8* SoundScriptToggleUnk04Bit2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
void SoundClearEnvelopeFlags(AudioEnvelope* pEnvelope);
s32 SoundEnvelopeStepPulse(AudioEnvelope* pEnvelope);
s32 SoundEnvelopeStepRandom(AudioEnvelope* pEnvelope);
s32 SoundEnvelopeStepRandomBipolar(AudioEnvelope* pEnvelope);
s32 SoundEnvelopeStepSawtooth(AudioEnvelope* pEnvelope);
s32 SoundEnvelopeStepSquare(AudioEnvelope* pEnvelope);

SoundScriptHandler g_SoundScriptHandlers[0x80] = {
    /* 0x80 */ SoundScriptRestNote,
    /* 0x81 */ SoundScriptFermata,
    /* 0x82 */ SoundScriptDefaultHandler,
    /* 0x83 */ SoundScriptDefaultHandler,
    /* 0x84 */ SoundScriptDefaultHandler,
    /* 0x85 */ SoundScriptDefaultHandler,
    /* 0x86 */ SoundScriptDefaultHandler,
    /* 0x87 */ SoundScriptDefaultHandler,
    /* 0x88 */ SoundScriptDefaultHandler,
    /* 0x89 */ SoundScriptDefaultHandler,
    /* 0x8A */ SoundScriptNop3,
    /* 0x8B */ SoundScriptDefaultHandler,
    /* 0x8C */ SoundScriptDefaultHandler,
    /* 0x8D */ SoundScriptConditionalSaveIP,
    /* 0x8E */ SoundScriptDefaultSkip3,
    /* 0x8F */ SoundScriptNop4,
    /* 0x90 */ SoundScriptRepeatOrEnd,
    /* 0x91 */ SoundScriptSaveOctaveAndIP,
    /* 0x92 */ SoundScriptDefaultHandler,
    /* 0x93 */ SoundScriptDefaultHandler,
    /* 0x94 */ SoundScriptSetOctave,
    /* 0x95 */ SoundScriptRaiseOctave,
    /* 0x96 */ SoundScriptLowerOctave,
    /* 0x97 */ SoundScriptSetTimeSignature,
    /* 0x98 */ SoundScriptLoopStart,
    /* 0x99 */ SoundScriptLoopEnd,
    /* 0x9A */ SoundScriptLoopExitIfDone,
    /* 0x9B */ SoundScriptDefaultHandler,
    /* 0x9C */ SoundScriptSendCommandByIdWithLevels,
    /* 0x9D */ SoundScriptStopElementsById,
    /* 0x9E */ SoundScriptJumpToInstrumentScript,
    /* 0x9F */ SoundScriptDefaultHandler,
    /* 0xA0 */ SoundScriptSetTempo,
    /* 0xA1 */ SoundScriptAddTempo,
    /* 0xA2 */ SoundScriptRampTempo,
    /* 0xA3 */ SoundScriptDefaultHandler,
    /* 0xA4 */ SoundScriptSetManagerUnk1a,
    /* 0xA5 */ SoundScriptAddManagerUnk1a,
    /* 0xA6 */ SoundScriptSetVolume,
    /* 0xA7 */ SoundScriptRampVolume,
    /* 0xA8 */ SoundScriptDefaultHandler,
    /* 0xA9 */ SoundScriptSetGateRatio,
    /* 0xAA */ SoundScriptSetVoice,
    /* 0xAB */ SoundScriptDefaultHandler,
    /* 0xAC */ SoundScriptSetTone,
    /* 0xAD */ SoundScriptAddDurationBias,
    /* 0xAE */ SoundScriptPercussionOn,
    /* 0xAF */ SoundScriptPercussionOff,
    /* 0xB0 */ SoundScriptSetActiveFlag800,
    /* 0xB1 */ SoundScriptClearActiveFlag800,
    /* 0xB2 */ SoundScriptSetVoiceFlags1000AndMode,
    /* 0xB3 */ SoundScriptSetVoiceFlags1000ClearMode,
    /* 0xB4 */ SoundScriptSetNoiseClock,
    /* 0xB5 */ SoundScriptAddNoiseClock,
    /* 0xB6 */ SoundScriptSetVoiceFlags2000AndMode,
    /* 0xB7 */ SoundScriptSetVoiceFlags2000ClearMode,
    /* 0xB8 */ SoundScriptSetReverb,
    /* 0xB9 */ SoundScriptDefaultHandler,
    /* 0xBA */ SoundScriptSetVoiceFlags4000AndMode,
    /* 0xBB */ SoundScriptSetVoiceFlags4000ClearMode,
    /* 0xBC */ SoundScriptSkip3,
    /* 0xBD */ SoundScriptNop,
    /* 0xBE */ SoundScriptNop2,
    /* 0xBF */ SoundScriptDefaultHandler,
    /* 0xC0 */ SoundScriptCallE5BC,
    /* 0xC1 */ SoundScriptSetAdsrModes,
    /* 0xC2 */ SoundScriptSetAttackTime,
    /* 0xC3 */ SoundScriptSetDecayTime,
    /* 0xC4 */ SoundScriptSetSustain,
    /* 0xC5 */ SoundScriptSetRelease,
    /* 0xC6 */ SoundScriptSetSustainLevel,
    /* 0xC7 */ SoundScriptSetAdsrDRAndSR,
    /* 0xC8 */ SoundScriptSetAttackMode,
    /* 0xC9 */ SoundScriptSetSustainMode,
    /* 0xCA */ SoundScriptSetReleaseMode,
    /* 0xCB */ SoundScriptDefaultHandler,
    /* 0xCC */ SoundScriptDefaultHandler,
    /* 0xCD */ SoundScriptDefaultHandler,
    /* 0xCE */ SoundScriptDefaultHandler,
    /* 0xCF */ SoundScriptDefaultHandler,
    /* 0xD0 */ SoundScriptSetDetune,
    /* 0xD1 */ SoundScriptAddDetune,
    /* 0xD2 */ SoundScriptAddDetuneFine,
    /* 0xD3 */ SoundScriptAddDetuneWord,
    /* 0xD4 */ SoundScriptStartNoteRamp,
    /* 0xD5 */ SoundScriptToggleUnk04Bit2,
    /* 0xD6 */ SoundScriptSetSlideFrames,
    /* 0xD7 */ SoundScriptSetEnvelope0Rate,
    /* 0xD8 */ SoundScriptSetTriangleEnvelope0,
    /* 0xD9 */ SoundScriptSetEnvelope0,
    /* 0xDA */ SoundScriptEnableEnvelope0,
    /* 0xDB */ SoundScriptDisableEnvelope0,
    /* 0xDC */ SoundScriptStopNoteRamp,
    /* 0xDD */ SoundScriptDefaultHandler,
    /* 0xDE */ SoundScriptDefaultHandler,
    /* 0xDF */ SoundScriptDefaultHandler,
    /* 0xE0 */ SoundScriptSetElementVolume,
    /* 0xE1 */ SoundScriptAddElementVolume,
    /* 0xE2 */ SoundScriptSetElementVolumeRamp,
    /* 0xE3 */ SoundScriptSetEnvelope1Rate,
    /* 0xE4 */ SoundScriptSetTriangleEnvelope1,
    /* 0xE5 */ SoundScriptSetEnvelope1,
    /* 0xE6 */ SoundScriptEnableEnvelope1,
    /* 0xE7 */ SoundScriptDisableEnvelope1,
    /* 0xE8 */ SoundScriptSetPan,
    /* 0xE9 */ SoundScriptAddElementPan,
    /* 0xEA */ SoundScriptStartPanRamp,
    /* 0xEB */ SoundScriptSetEnvelope2Rate,
    /* 0xEC */ SoundScriptSetTriangleEnvelope2,
    /* 0xED */ SoundScriptSetEnvelope2,
    /* 0xEE */ SoundScriptEnableEnvelope2,
    /* 0xEF */ SoundScriptDisableEnvelope2,
    /* 0xF0 */ SoundScriptSelectEnvelope,
    /* 0xF1 */ SoundScriptSetCurrentEnvelopeDelta,
    /* 0xF2 */ SoundScriptSetCurrentEnvelopeRate,
    /* 0xF3 */ SoundScriptDefaultHandler,
    /* 0xF4 */ SoundScriptDefaultHandler,
    /* 0xF5 */ SoundScriptNop5,
    /* 0xF6 */ SoundScriptRestartEnvelope,
    /* 0xF7 */ SoundScriptDisableEnvelope,
    /* 0xF8 */ SoundScriptSetElementRamp,
    /* 0xF9 */ SoundScriptSetBarAndBeat,
    /* 0xFA */ SoundScriptDefaultHandler,
    /* 0xFB */ SoundScriptDefaultHandler,
    /* 0xFC */ SoundScriptSetInstrumentAndTone,
    /* 0xFD */ SoundScriptSetExpression,
    /* 0xFE */ SoundScriptSetInstrument,
    /* 0xFF */ SoundScriptReleaseVoiceIfEnvelopeEnded,
};

// bytes of arguments the command carries, indexed by command - 0x80
u8 g_SoundScriptCommandLengths[0x80] = {
    2, 2, 0, 0, 0, 0, 0, 0, // 0x80
    0, 0, 1, 0, 0, 2, 4, 1, // 0x88
    1, 1, 0, 0, 2, 1, 1, 3, // 0x90
    2, 1, 1, 0, 4, 4, 4, 0, // 0x98
    2, 2, 3, 0, 2, 2, 2, 3, // 0xA0
    0, 2, 2, 0, 2, 2, 1, 1, // 0xA8
    1, 1, 1, 1, 2, 2, 1, 1, // 0xB0
    4, 0, 1, 1, 4, 1, 1, 0, // 0xB8
    1, 4, 2, 2, 2, 2, 2, 3, // 0xC0
    2, 2, 2, 0, 0, 0, 0, 0, // 0xC8
    2, 2, 2, 3, 3, 1, 2, 2, // 0xD0
    4, 4, 1, 1, 1, 0, 0, 0, // 0xD8
    2, 2, 3, 2, 4, 4, 1, 1, // 0xE0
    2, 2, 3, 2, 4, 4, 1, 1, // 0xE8
    4, 4, 3, 0, 0, 2, 2, 2, // 0xF0
    4, 3, 0, 0, 3, 2, 2, 1, // 0xF8
};

// AudioEnvelope step routines, indexed by AudioEnvelope::handlerIndex
SoundEnvelopeStepHandler g_SoundEnvelopeStepHandlers[0x10] = {
    /* 0x00 */ SoundEnvelopeStepPulse,
    /* 0x01 */ SoundEnvelopeStepSquare,
    /* 0x02 */ SoundEnvelopeStepTriangle,
    /* 0x03 */ SoundEnvelopeStepTriangleHalfRate,
    /* 0x04 */ SoundEnvelopeStepSawtooth,
    /* 0x05 */ SoundEnvelopeStepSawtooth,
    /* 0x06 */ SoundEnvelopeStepRandom,
    /* 0x07 */ SoundEnvelopeStepRandomBipolar,
    /* 0x08 */ (SoundEnvelopeStepHandler)SoundClearEnvelopeFlags,
    /* 0x09 */ (SoundEnvelopeStepHandler)SoundClearEnvelopeFlags,
    /* 0x0A */ (SoundEnvelopeStepHandler)SoundClearEnvelopeFlags,
    /* 0x0B */ (SoundEnvelopeStepHandler)SoundClearEnvelopeFlags,
    /* 0x0C */ (SoundEnvelopeStepHandler)SoundClearEnvelopeFlags,
    /* 0x0D */ (SoundEnvelopeStepHandler)SoundClearEnvelopeFlags,
    /* 0x0E */ (SoundEnvelopeStepHandler)SoundClearEnvelopeFlags,
    /* 0x0F */ (SoundEnvelopeStepHandler)SoundClearEnvelopeFlags,
};

extern u8 g_SoundNoteDefaultDurations[]; // default duration of a note command in ticks, 0 = the script carries it
extern u8 g_SoundNoteTypePitchOffsets[]; // offset of the note command's pitch from the element's octave

s32 SoundTimerInterruptHandler(void);
void SoundSpuIRQHandler(void);
void SoundOnTransferCallback(void);
void SoundHeapInitialize(void* startAddress, unsigned int size);
void SoundSpuMemoryInitialize(void);
void* SoundHeapAllocate(unsigned int allocSize);
void SoundClearVoiceDataPointers(void);
void SoundSetCdAttr(long reverb, long mix);
void SoundSetMasterVolumeWithFade(s32 volume, s32 frames);
void SoundSetupCdMix(s32 vol);
int SoundSpuMemoryAllocateBlockAtAddress(int size, int address, int unkArg);
AudioManager* SoundCreateAudioManagerForElementCount(s32 elementCount);
void SoundSetReverbModeWithAllocation(s32 reverbType, s32 reverbDepth, s32 reverbDelay, s32 reverbFeedback);

void SoundInitialize(s32 flags) {
    if (g_SoundControlFlags < 0) {
        SoundHandleError(SOUND_ERR_ALREADY_INITIALIZED);
        return;
    }

    g_SoundControlFlags = flags | SOUND_CTL_FLAG_INITIALIZED | SOUND_CTL_FLAG_EFFECT_REVERB | SOUND_CTL_FLAG_REVERB_ENABLED |
        SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED | SOUND_CTL_FLAG_EVENT_ENABLED;
    SpuInitMalloc(4, g_SoundSpuMemoryTableStart);
    SoundHeapInitialize(g_SoundHeapStorage, SOUND_HEAP_SIZE);
    SoundSpuMemoryInitialize();
    g_SoundTransferQueue = SoundHeapAllocate(SOUND_TRANSFER_QUEUE_SIZE * sizeof(SoundTransferCommand));
    SoundClearVoiceDataPointers();
    g_SoundRandomSeed = 0x12345678;
    g_SoundAudioManagerListHead = NULL;
    g_SoundEffectAudioManager = NULL;
    g_SoundSedsLinkedList = NULL;
    g_SoundWdsLinkedList = NULL;
    g_SoundCdSequencerState = NULL;
    g_SoundKeyOnFlags = 0;
    g_SoundKeyOffFlags = 0;
    g_SoundForcedKeyOffFlags = 0;
    g_SoundVolumeController.commonAttr.mvolmode.left = 0;
    g_SoundVolumeController.commonAttr.mvolmode.right = 0;
    g_SoundVolumeController.commonAttr.mask = SPU_COMMON_MVOLMODEL | SPU_COMMON_MVOLMODER;

    EnterCriticalSection();
    g_SoundTimerEvent = OpenEvent(RCntCNT2, EvSpINT, RCntMdINTR, (long (*)())SoundTimerInterruptHandler);
    SetRCnt(RCntCNT2, SOUND_TIMER_RELOAD, RCntMdINTR);
    StartRCnt(RCntCNT2);
    SpuSetTransferCallback(&SoundOnTransferCallback);
    SpuSetIRQCallback(&SoundSpuIRQHandler);
    SpuSetIRQ(SPU_OFF);
    g_SoundTimerTickCounter = 0;
    g_SoundSpuIRQCount = 0;
    ExitCriticalSection();

    SoundSpuMemoryAllocateBlockAtAddress(0x2000, 0x10000, 4);
    SoundSetVolumeMode(SOUND_VOLUME_MODE_STEREO);
    SoundSetCdAttr(0, 1);
    SoundSetMasterVolumeWithFade(SOUND_MASTER_VOLUME_DEFAULT, 0);
    SoundSetCdVolumeWithFade(SOUND_VOLUME_MAX, 0);
    if (g_SoundControlFlags & SOUND_CTL_FLAG_CD_MIX) {
        SoundSetupCdMix(SOUND_CD_MIX_VOLUME_DEFAULT);
    }

    g_SoundEffectAudioManager = SoundCreateAudioManagerForElementCount(SOUND_EFFECT_ELEMENT_COUNT);
    g_SoundSoundEffectChannelCount = SOUND_EFFECT_CHANNEL_COUNT_DEFAULT;
    g_SoundReverbMemoryHandle = SOUND_REVERB_MEMORY_NONE;
    g_SoundUploadDestBuffer = 0;
    g_SoundReverbType = SOUND_REVERB_TYPE_NONE;
    SoundSetReverbModeWithAllocation(SPU_REV_MODE_STUDIO_C, 0, 0, 0);
    SpuSetReverb(SPU_ON);
    g_SoundSpuErrorId = 0;
}

void SoundReset(void) {
    int i;

    if (g_SoundControlFlags == 0x0) {
        SoundHandleError(SOUND_ERR_NOT_INITIALIZED);
        return;
    }
    
    EnterCriticalSection();
    g_SoundControlFlags = 0;
    SpuSetIRQ(SPU_OFF);
    SpuSetTransferCallback(NULL);
    SpuSetIRQCallback(NULL);
    StopRCnt(RCntCNT2);
    CloseEvent(g_SoundTimerEvent);
    ExitCriticalSection();
    for (i = 0; i < NUM_VOICES; i++) {
        SoundSetVoiceAdsrReleaseShiftAndMode(i, SOUND_QUICK_RELEASE_RATE, 3);
    }
    SoundSetVoiceKeyOff(SPU_ALLCH); // Release all voices
    SpuSetReverbModeDepth(0, 0);
    SpuSetReverbModeType(SPU_REV_MODE_OFF);
    g_SoundSpuErrorId = 0;
}

void SoundEnableAllSpuChannels(void) {
    SoundVoiceData** pChannel = g_SoundChannels;
    s32 i = 0;

    do {
        if (*pChannel) {
            (*pChannel)->flags |= SOUND_VOICE_FLAG_ALL;
        }
        i++;
        pChannel++;
    } while (i < NUM_VOICES);

    g_SoundControlFlags &= ~SOUND_CTL_FLAG_MUTED;
}

void SoundMuteAllSpuChannels(void) {
    SPU_VOICE_REG* pVoice = g_pSoundSpuRegisters->_rxx.voice;
    s32 i;

    g_SoundControlFlags |= SOUND_CTL_FLAG_MUTED;
    for (i = 0; i < NUM_VOICES; pVoice++, i++) {
        pVoice->volume.left = 0;
        pVoice->volume.right = 0;
        pVoice->pitch = 0;
        pVoice->adsr[0] = (pVoice->adsr[0] & 0xFF) + 0x7F00;
        pVoice->adsr[1] = 0x1FDF;
    }
}

void SoundEnableEvent(void) {
    if (!(g_SoundControlFlags & SOUND_CTL_FLAG_EVENT_ENABLED)) {
        g_SoundControlFlags |= SOUND_CTL_FLAG_EVENT_ENABLED;
        EnableEvent(g_SoundTimerEvent);
    }
}

void SoundDisableEvent(void) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_EVENT_ENABLED) {
        DisableEvent(g_SoundTimerEvent);
        g_SoundControlFlags &= ~SOUND_CTL_FLAG_EVENT_ENABLED;
    }
}



SoundWDSEntry* SoundLoadWdsFile(SoundWDSEntry* pWdsFile, void* pUnk) {
    SoundWDSEntry* pEntry;
    SoundWDSEntry** ppLink;
    int spuAddress;

    // no mode is passed: the callee reads whatever the second argument register holds
    spuAddress = ((int (*)(SoundWDSEntry*))SoundSpuMemoryAllocateWDS)(pWdsFile);
    if (spuAddress == 0) {
        SoundHandleError(SOUND_ERR_SPU_MEMORY_ALLOC_FAILED);
        return NULL;
    }

    // the adpcm payload sits at a runtime byte offset in the file image, so it cannot be a named field
    SoundQueueSpuWriteCommand(spuAddress, (u8*)pWdsFile + pWdsFile->adpcmDataOffset, pWdsFile->adpcmDataSize, NULL);

    pEntry = (SoundWDSEntry*)SoundHeapAllocateFromEnd(pWdsFile->headerSizeMby);
    if (pEntry == NULL) {
        SoundSpuMemoryFreeBlock(spuAddress);
        SoundHandleError(SOUND_ERR_HEAP_ALLOC_FAILED);
        return NULL;
    }

    SoundHeapSetBlockMemory(pEntry, pWdsFile, pWdsFile->headerSizeMby);
    pEntry->spuMemoryAddress = spuAddress;

    DisableEvent(g_SoundTimerEvent);
    ppLink = &g_SoundWdsLinkedList;
    while (*ppLink != NULL) {
        ppLink = &(*ppLink)->pNext;
    }
    *ppLink = pEntry;
    pEntry->pNext = NULL;
    EnableEvent(g_SoundTimerEvent);

    return pEntry;
}

// Loads part of a WDS file, basically a sized SoundLoadWdsFile?
SoundWDSEntry* SoundLoadPartialWdsFile(SoundWDSEntry* pWdsFile, int size, int mode) {
    SoundWDSEntry* pEntry;
    SoundWDSEntry** ppLink;
    int spuAddress;

    if (SoundFindWdsEntry(pWdsFile->id) != 0) {
        SoundHandleError(SOUND_ERR_WDS_ALREADY_LOADED);
        return NULL;
    }

    spuAddress = SoundSpuMemoryAllocateWDS(pWdsFile, mode);
    if (spuAddress == 0) {
        SoundHandleError(SOUND_ERR_SPU_MEMORY_ALLOC_FAILED);
        return NULL;
    }

    SoundWdsSetTransferParamters(spuAddress, pWdsFile->adpcmDataSize);
    // same runtime payload offset as SoundLoadWdsFile
    SoundTransferWdsPart((u8*)pWdsFile + pWdsFile->adpcmDataOffset, size - pWdsFile->headerSizeMby);

    pEntry = (SoundWDSEntry*)SoundHeapAllocateFromEnd(pWdsFile->headerSizeMby);
    if (pEntry == NULL) {
        SoundSpuMemoryFreeBlock(spuAddress);
        SoundHandleError(SOUND_ERR_HEAP_ALLOC_FAILED);
        return NULL;
    }

    SoundHeapSetBlockMemory(pEntry, pWdsFile, pWdsFile->headerSizeMby);
    pEntry->spuMemoryAddress = spuAddress;

    DisableEvent(g_SoundTimerEvent);
    ppLink = &g_SoundWdsLinkedList;
    while (*ppLink != NULL) {
        ppLink = &(*ppLink)->pNext;
    }
    *ppLink = pEntry;
    pEntry->pNext = NULL;
    EnableEvent(g_SoundTimerEvent);

    return pEntry;
}

int SoundSpuMemoryAllocateWDS(SoundWDSEntry* pWdsFile, int mode) {
    if (mode == SOUND_WDS_ALLOCATE_AT_ADDRESS) {
        mode = pWdsFile->spuMemoryAddress;
    } else if (mode == SOUND_WDS_ALLOCATE_AUTOMATIC) {
        mode = 0;
    }
    
    if (mode != 0) {
        return SoundSpuMemoryAllocateBlockAtAddress(pWdsFile->adpcmDataSize, pWdsFile->spuMemoryAddress, pWdsFile->unk1E);
    }
    return SoundSpuMemoryAllocateBlock(pWdsFile->adpcmDataSize, pWdsFile->unk1E);
}

void SoundWdsSetTransferParamters(int transferAddress, int numBytesToTransfer) {
    g_SoundWdsCurSpuAddress = transferAddress;
    g_SoundWdsRemainingBytes = numBytesToTransfer;
}

int SoundTransferWdsPart(void* pBuffer, int size) {
    int nRemaining;
    int nBytes;
    u32 spuAddress;

    nRemaining = g_SoundWdsRemainingBytes;
    if (nRemaining == 0) {
        return 0;
    }

    nBytes = nRemaining;
    if (size < nRemaining) {
        nBytes = size;
    }
    size = nBytes;
    spuAddress = g_SoundWdsCurSpuAddress;
    SoundQueueSpuWriteCommand(spuAddress, pBuffer, size, NULL);
    g_SoundWdsCurSpuAddress = spuAddress + size;
    g_SoundWdsRemainingBytes = nRemaining - size;

    return nRemaining - size;
}

void SoundFreeWdsEntry(SoundWDSEntry* pTargetEntry) {
    SoundWDSEntry* pPrev;
    SoundWDSEntry* pCurrent;

    pPrev = NULL;
    for (pCurrent = g_SoundWdsLinkedList; pCurrent != NULL; pCurrent = pCurrent->pNext) {
        if (pCurrent == pTargetEntry) 
            break;
        
        pPrev = pCurrent;
    }

    if (pCurrent == NULL) {
        SoundHandleError(SOUND_ERR_WDS_NOT_FOUND);
        return;
    }

    DisableEvent(g_SoundTimerEvent);
    if (pPrev != NULL)
        pPrev->pNext = pTargetEntry->pNext;
    else 
        g_SoundWdsLinkedList = pTargetEntry->pNext;
    EnableEvent(g_SoundTimerEvent);
    
    if (pTargetEntry->spuMemoryAddress != SoundSpuMemoryFreeBlock(pTargetEntry->spuMemoryAddress)) {
        SoundHandleError(SOUND_ERR_SPU_MEMORY_FREE_FAILED);
    }
    
    SoundHeapFree(pTargetEntry);
}

SoundWDSEntry* SoundFindWdsEntry(int targetID) {
    SoundWDSEntry* pCurrent;

    for (pCurrent = g_SoundWdsLinkedList; pCurrent != NULL; pCurrent = pCurrent->pNext) {
        if (pCurrent->id == targetID) {
            return pCurrent;
        }
    }
    return pCurrent;
}


void SoundAddSedsEntry(SoundFile* pSoundFile) {
    SoundFile* pEntry;
    short nSedsStatus;
    SoundFile** pList;
    SoundFile* pSoundFileToVerify = pSoundFile;

    // Ensure that an entry with the same SED ID does not exists in the linked list already
    if (!(g_SoundControlFlags & SOUND_CTL_FLAG_SKIP_DUPLICATE_CHECK)) {
        for (pEntry = g_SoundSedsLinkedList; pEntry != NULL; pEntry = pEntry->pNext) {
            if (pSoundFile->sedId == pEntry->sedId) {
                SoundHandleError(SOUND_ERR_ENTRY_ALREADY_EXISTS);
                return;
            }
        }
    }

    // Validate SEDS File
    nSedsStatus = SoundValidateFile(pSoundFileToVerify, FILE_SIGNATURE('s','e','d','s'), SOUND_FILE_VERSION);
    if (nSedsStatus != SOUND_STATUS_OK) {
        SoundHandleError(nSedsStatus);
        return;
    }

    // Add the SED Entry to the linked list
    DisableEvent(g_SoundTimerEvent);
    pList = &g_SoundSedsLinkedList;
    while (*pList != NULL)
        pList = &((*pList)->pNext);
    *pList = pSoundFile;
    pSoundFile->pNext = NULL;
    EnableEvent(g_SoundTimerEvent);
}


void SoundRemoveSedsEntry(SoundFile* pSoundFile) {
    SoundFile* pCurrent = g_SoundSedsLinkedList;
    SoundFile* pPrev = NULL;
    SoundFile* pTarget = pSoundFile;
    short nSedsStatus;

    for (; pCurrent != NULL; pCurrent = pCurrent->pNext) {
        if (pCurrent == pTarget) break;
        pPrev = pCurrent;
    }

    if (pCurrent == NULL) {
        SoundHandleError(SOUND_ERR_SEDS_NOT_FOUND);
        return;
    }

    SoundStopElementsForSoundFile(pSoundFile);
    DisableEvent(g_SoundTimerEvent);

    if (pPrev != NULL) {
        pPrev->pNext = pTarget->pNext;
    } else {
        g_SoundSedsLinkedList = pTarget->pNext;
    }
    pTarget->pNext = NULL;

    nSedsStatus = SoundValidateFile(pSoundFile, FILE_SIGNATURE('s', 'e', 'd', 's'), SOUND_FILE_VERSION);
    if (nSedsStatus != SOUND_STATUS_OK) {
        SoundHandleError(SOUND_ERR_INVALID_SEDS);
        return;
    }

    EnableEvent(g_SoundTimerEvent);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundClearSedsList(void) {
    SoundStopAllElements();
    g_SoundSedsLinkedList = 0;
}

//----------------------------------------------------------------------------------------------------------------------
SoundFile* SoundFindSedsEntry(SoundFile* pSoundFile, s16 sedId) {
    SoundFile* pEntry;

    if (pSoundFile != NULL) {
        sedId = pSoundFile->sedId;
    }

    pEntry = g_SoundSedsLinkedList;
    while (pEntry != NULL && sedId != pEntry->sedId) {
        pEntry = pEntry->pNext;
    }

    return pEntry;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundStopAllPlayback(void) {
    SoundStopAllAudioManagers();
    SoundStopAllElements();
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVolumeMode(s32 mode) {
    AudioManager* pManager;
    SoundCdSeqState* pState;
    u16 volume;

    g_SoundControlFlags &= ~SOUND_CTL_MASK_VOLUME_MODE;

    switch (mode) {
        case SOUND_VOLUME_MODE_MONO:
            break;
        case SOUND_VOLUME_MODE_STEREO:
            g_SoundControlFlags |= SOUND_CTL_FLAG_STEREO;
            break;
        case SOUND_VOLUME_MODE_INVERT_PHASE:
            g_SoundControlFlags |= SOUND_CTL_FLAG_STEREO | SOUND_CTL_FLAG_INVERT_PHASE;
            break;
        case SOUND_VOLUME_MODE_INVERT_SWAPPED:
            g_SoundControlFlags |= SOUND_CTL_FLAG_STEREO | SOUND_CTL_FLAG_INVERT_PHASE_SWAPPED;
            break;
    }

    SoundApplyVolumeSettings();
    SpuSetReverbModeDepth(g_SoundReverbDepth.left, g_SoundReverbDepth.right);

    pManager = g_SoundAudioManagerListHead;
    while (pManager != NULL) {
        SoundSetStatusFlagsOnActiveElements(SOUND_STATUS_VOLUME_CHANGE, pManager);
        pManager = pManager->next;
    }

    if (g_SoundControlFlags & SOUND_CTL_FLAG_CD_MIX) {
        SoundSetupCdMix(g_SoundVolumeController.cdMixVolume);
    }

    pState = g_SoundCdSequencerState;
    if (pState != NULL) {
        if (pState->active & 0x1) {
            volume = pState->volume;
            if (SoundGetVolumeMode() != 0) {
                volume <<= 7;
                pState->stream0LeftVolume = volume;
                pState->stream0RightVolume = 0;
                pState->stream1LeftVolume = 0;
                pState->stream1RightVolume = volume;
            } else {
                volume <<= 6;
                pState->stream0LeftVolume = volume;
                pState->stream0RightVolume = volume;
                pState->stream1LeftVolume = volume;
                pState->stream1RightVolume = volume;
            }
            pState->stream0VolumeChanged = 1;
            pState->stream1VolumeChanged = 1;
        }
    }
}

//----------------------------------------------------------------------------------------------------------------------
s32 SoundGetVolumeMode(void) {
    s32 out;

    if (g_SoundControlFlags & SOUND_CTL_MASK_VOLUME_MODE) {
        out = 1;
        if (g_SoundControlFlags & (SOUND_CTL_FLAG_INVERT_PHASE | SOUND_CTL_FLAG_INVERT_PHASE_SWAPPED)) {
            out = 2;
        }
    } else {
        out = 0;
    }

    return out;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetupCdMix(s32 vol) {
    s32 pan;

    g_SoundVolumeController.cdMixVolume = vol;

    if (g_SoundControlFlags & SOUND_CTL_MASK_VOLUME_MODE) {
        pan = vol;
        vol = 0;
    } else {
        vol >>= 1;
        pan = vol;
    }
    g_SoundCdRomAttenuation.val2 = pan;
    g_SoundCdRomAttenuation.val0 = pan;
    // chained: reproduces the original's store order
    g_SoundCdRomAttenuation.val1 = g_SoundCdRomAttenuation.val3 = vol;

    CdMix(&g_SoundCdRomAttenuation);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetReverbEnabled(s32 enable) {

    if (enable != 0) {
        g_SoundControlFlags |= SOUND_CTL_FLAG_REVERB_ENABLED;
    } else {
        g_SoundControlFlags &= ~SOUND_CTL_FLAG_REVERB_ENABLED;
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetAudioManagerFlag1(AudioManager* manager, s32 bIn) {
    if (bIn != 0) {
        manager->flags &= ~SOUND_MANAGER_FLAG_SEQUENCE_LOADED;
    } else {
        manager->flags |= SOUND_MANAGER_FLAG_SEQUENCE_LOADED;
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetReverbModeWithAllocation(s32 reverbType, s32 reverbDepth, s32 reverbDelay, s32 reverbFeedback) {
    SpuReverbAttr reverbAttr;
    s32 currentReverbType;
    s32 workAreaSize;
    s32 workAreaStartAddr;
    s32 allocationSize;
    s32 memoryHandle;
    b32 bAllocated;

    bAllocated = false;

    if (reverbType == SOUND_REVERB_TYPE_NO_CHANGE) {
        return;
    }

    if (reverbType == SPU_REV_MODE_OFF) {
        reverbFeedback = 0;
        reverbDelay = 0;
        reverbDepth = 0;
    } else if (reverbType == SPU_REV_MODE_CHECK) {
        reverbType = g_SoundReverbType;
    }

    SpuGetReverbModeType(&currentReverbType);
    if (currentReverbType != reverbType || reverbType == SPU_REV_MODE_OFF) {

        if (g_SoundReverbMemoryHandle != SOUND_REVERB_MEMORY_NONE) {
            SoundSpuMemoryFreeBlock(g_SoundReverbMemoryHandle);
        }

        workAreaSize = g_ReverbWorkAreaSizes[reverbType];
        workAreaStartAddr = workAreaSize;
        allocationSize = SOUND_SPU_MEMORY_SIZE - workAreaSize;

        memoryHandle = SoundSpuMemoryAllocateBlockAtAddress(workAreaStartAddr, allocationSize, 5);
        g_SoundReverbMemoryHandle = memoryHandle;

        if (memoryHandle == 0) {
            SoundHandleError(SOUND_ERR_REVERB_ALLOC_FAILED);
            reverbType = 0;
            reverbFeedback = 0;
            reverbDelay = 0;
            reverbDepth = 0;
        }
        bAllocated = true;

    }

    g_SoundReverbType = reverbType;
    g_SoundVolumeController.currentReverbDepth = reverbDepth;
    g_SoundReverbDelay = reverbDelay;
    g_SoundReverbFeedback = reverbFeedback;

    SoundApplyVolumeSettings();

    if (bAllocated) {
        // New reverb type - initialize with zero depth, set type, clear work area (probably)
        SpuSetReverbModeDepth(0, 0);
        SpuSetReverbModeType(reverbType);
        SoundInitiateReverbWorkAreaTransfer(allocationSize, workAreaStartAddr);
    } else {
        // Existing reverb type - apply current settings
        SpuSetReverbModeDepth(g_SoundReverbDepth.left, g_SoundReverbDepth.right);
        SpuSetReverbModeDelayTime(reverbDelay);
        SpuSetReverbModeFeedback(reverbFeedback);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundInitiateReverbWorkAreaTransfer(s32 addr, s32 size) {
    s32 pUploadBuffer;

    g_SoundUploadSourceAddr = addr;
    g_SoundUploadBytesRemaining = size;
    if (g_SoundUploadDestBuffer == 0) {
        pUploadBuffer = (s32)SoundHeapAllocate(SOUND_UPLOAD_BUFFER_SIZE);
        g_SoundUploadDestBuffer = pUploadBuffer;
        if (pUploadBuffer == 0) {
            SoundHandleError(SOUND_ERR_HEAP_ALLOC_FAILED);
        }
    }
    g_SoundControlFlags |= SOUND_CTL_FLAG_REVERB_TRANSFER;
    SoundExecuteReverbWorkAreaTransfer();
}

//----------------------------------------------------------------------------------------------------------------------
void SoundExecuteReverbWorkAreaTransfer(void) {
    s32 bytesRemaining;
    s32 chunkSize;
    s32 currentSourceAddr;

    bytesRemaining = g_SoundUploadBytesRemaining;

    if (bytesRemaining == 0) {
        SoundHeapFree((void *)g_SoundUploadDestBuffer);
        g_SoundUploadDestBuffer = 0;

        SpuSetReverbModeDepth(g_SoundReverbDepth.left, g_SoundReverbDepth.right);
        SpuSetReverbModeDelayTime(g_SoundReverbDelay);
        SpuSetReverbModeFeedback(g_SoundReverbFeedback);

        g_SoundControlFlags &= ~SOUND_CTL_FLAG_REVERB_TRANSFER;

    } else {
        chunkSize = (bytesRemaining <= SOUND_UPLOAD_BUFFER_SIZE) ? bytesRemaining : SOUND_UPLOAD_CHUNK_SIZE;

        currentSourceAddr = g_SoundUploadSourceAddr;

        g_SoundUploadBytesRemaining = bytesRemaining - chunkSize;
        g_SoundUploadSourceAddr = currentSourceAddr + chunkSize;

        SoundQueueSpuWriteCommand(currentSourceAddr, (void *)g_SoundUploadDestBuffer, chunkSize, SoundExecuteReverbWorkAreaTransfer);

        if ((g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY) == 0) {
            SoundQueueSpuWriteCommand(currentSourceAddr, (void *)g_SoundUploadDestBuffer, chunkSize, NULL);
        }
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetMasterVolumeWithFade(s32 volume, s32 frames)
{
    g_SoundVolumeController.masterInterpolator.targetValue = (s16)volume;
    if (frames == 0) {
        g_SoundVolumeController.masterInterpolator.currentValue = volume << 0x10;
        g_SoundVolumeController.masterInterpolator.counter = 0;
        g_SoundVolumeController.currentMasterVolume = g_SoundVolumeController.masterInterpolator.targetValue;
        SoundSetVolumeWithPhase(g_SoundVolumeController.masterInterpolator.targetValue, &g_SoundVolumeController.commonAttr.mvol, 0);
        g_SoundVolumeController.commonAttr.mask |= SPU_COMMON_MVOLL | SPU_COMMON_MVOLR;
    } else {
        s32 volumeDifference = (volume << 8) - (g_SoundVolumeController.masterInterpolator.currentValue >> 8);
        if (volumeDifference != 0) {
            g_SoundVolumeController.masterInterpolator.stepIncrement = volumeDifference / frames << 8;
            g_SoundVolumeController.masterInterpolator.counter = (s16)frames;
        }
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetCdVolumeWithFade(s32 targetVolume, s32 fadeFrames) {
    s16 volumeValue;

    g_SoundVolumeController.cdInterpolator.targetValue = targetVolume;

    if (fadeFrames == 0) {
        g_SoundVolumeController.cdInterpolator.currentValue = targetVolume << 16;
        volumeValue = targetVolume;
        g_SoundVolumeController.cdInterpolator.counter = 0;
        g_SoundVolumeController.currentCdVolume = volumeValue;
        g_SoundVolumeController.commonAttr.cd.volume.right = volumeValue;
        g_SoundVolumeController.commonAttr.cd.volume.left = volumeValue;
        g_SoundVolumeController.commonAttr.mask |= SPU_COMMON_CDVOLL | SPU_COMMON_CDVOLR;

    } else {
        s32 currentVolume = g_SoundVolumeController.cdInterpolator.currentValue >> 8;
        s32 volumeDifference = (targetVolume << 8) - currentVolume;

        if (volumeDifference != 0) {
            s32 stepPerFrame = volumeDifference / fadeFrames;
            g_SoundVolumeController.cdInterpolator.counter = fadeFrames;
            g_SoundVolumeController.cdInterpolator.stepIncrement = stepPerFrame << 8;
        }
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetCdAttr(long reverb, long mix) {
    g_SoundVolumeController.commonAttr.cd.reverb = reverb;
    g_SoundVolumeController.commonAttr.cd.mix = mix;
    g_SoundVolumeController.commonAttr.mask = g_SoundVolumeController.commonAttr.mask | SPU_COMMON_CDREV | SPU_COMMON_CDMIX;
    SpuSetCommonAttr(&g_SoundVolumeController.commonAttr);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundApplyVolumeSettings(void) {
    SoundSetVolumeWithPhase(g_SoundVolumeController.currentMasterVolume, &g_SoundVolumeController.commonAttr.mvol, 0);
    g_SoundVolumeController.commonAttr.cd.volume.right = g_SoundVolumeController.currentCdVolume;
    g_SoundVolumeController.commonAttr.cd.volume.left = g_SoundVolumeController.currentCdVolume;;
    SoundSetVolumeWithPhase(g_SoundVolumeController.currentReverbDepth, &g_SoundReverbDepth, 1);
    g_SoundVolumeController.commonAttr.mask |= SPU_COMMON_MVOLL | SPU_COMMON_MVOLR | SPU_COMMON_CDVOLL | SPU_COMMON_CDVOLR;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVolumeWithPhase(s32 volume, SpuVolume* pVolume, s32 channelSelect)
{
    pVolume->right = volume;
    pVolume->left = volume;

    if ((g_SoundControlFlags & (SOUND_CTL_FLAG_INVERT_PHASE | SOUND_CTL_FLAG_INVERT_PHASE_SWAPPED)) != 0) {
        channelSelect &= 0xFF;
        if (!(g_SoundControlFlags & SOUND_CTL_FLAG_INVERT_PHASE)) {
            if ((channelSelect ^ 1) != 0) {
                pVolume->left = -volume;
            } else {
                pVolume->right = -volume;
            }
        } else {
            if (channelSelect != CHANNEL_RIGHT) {
                pVolume->left = -volume;
            } else {
                pVolume->right = -volume;
            }
        }
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundHeapInitialize(void* startAddress, unsigned int size) {
    SoundHeapBlockHeader* pHeapBlock;
    unsigned int nAlignedSize;

    // Align start address and size
    pHeapBlock = (SoundHeapBlockHeader*) startAddress;
    nAlignedSize = size & ~0xF;
    if ((u32)pHeapBlock & 0xF) {
        nAlignedSize -= 0x10;
        pHeapBlock = (SoundHeapBlockHeader *)(((u32)pHeapBlock + 0xF) & ~0xF);
    }
    
    g_SoundHeapEnd = (u32)pHeapBlock + nAlignedSize;
    pHeapBlock->unk0 = 0x8000;
    g_SoundHeapHead = pHeapBlock;
    g_SoundHeapSize = nAlignedSize;
    pHeapBlock->unk2 = 0;
    pHeapBlock->unk4 = 0;
    pHeapBlock->pPrev = pHeapBlock + 1;
    pHeapBlock->pNext = NULL;
}

void* SoundHeapAllocate(unsigned int allocSize) {
    void* pMemory;
    SoundHeapBlockHeader* pNewBlock;
    unsigned int nTotalSize;
    unsigned int nSize;
    SoundHeapBlockHeader* pNext;
    SoundHeapBlockHeader* pHeapBlock;

    DisableEvent(g_SoundTimerEvent);
    nTotalSize = ((allocSize + 0xF) & ~0xF) + sizeof(SoundHeapBlockHeader);
    
    for (pHeapBlock = g_SoundHeapHead; pHeapBlock->pNext != NULL; pHeapBlock = pHeapBlock->pNext) {
        pNext = pHeapBlock->pNext;
        nSize = (u32)pHeapBlock->pNext - (u32)pHeapBlock->pPrev;
        if (nSize >= nTotalSize) {
            goto alloc_new_block;
        }
    }
    
    pNext = (SoundHeapBlockHeader*)g_SoundHeapEnd;
    if ((u32)pNext - (u32)pHeapBlock->pPrev >= nTotalSize) {
    alloc_new_block:
        pNewBlock = (SoundHeapBlockHeader*)(((u32)pHeapBlock->pPrev + 0xF) & ~0xF);
        pMemory = pNewBlock + 1;
        pNewBlock->pPrev = (SoundHeapBlockHeader*)((u32)pMemory + allocSize);
        pNewBlock->pNext = NULL;
        pNewBlock->unk4 = 0;
        pNewBlock->unk0 = 2;
        pNewBlock->unk2 = 0;
        pNewBlock->pNext = pHeapBlock->pNext;
        pHeapBlock->pNext = pNewBlock;
        EnableEvent(g_SoundTimerEvent);
        SoundHeapClearBlockMemory(pMemory, allocSize);
        return pMemory;
    }
    
    return NULL;
}

// SoundHeapAllocate, but slightly different
// SoundHeapAllocate, but slightly different
void* SoundHeapAllocateFromEnd(int size) {
    SoundHeapBlockHeader* pHeapBlock;
    SoundHeapBlockHeader* pTargetBlock;
    SoundHeapBlockHeader* pNewBlock;
    SoundHeapBlockHeader* pNext;
    void* pMemory;
    int nAvailable;
    int nTotalSize;
    int nSize;

    DisableEvent(g_SoundTimerEvent);
    nTotalSize = ((size + 0xF) & ~0xF) + sizeof(SoundHeapBlockHeader);
    pTargetBlock = NULL;
    nAvailable = 0;
    pHeapBlock = g_SoundHeapHead;

    while (1) {
        if (pHeapBlock->pNext == NULL) {
            nSize = g_SoundHeapEnd - (u32)pHeapBlock->pPrev;
            if (nSize < nTotalSize) {
                break;
            }
            pTargetBlock = pHeapBlock;
            nAvailable = g_SoundHeapEnd;
            break;
        }

        pNext = pHeapBlock->pNext;
        nSize = (u32)pHeapBlock->pNext - (u32)pHeapBlock->pPrev;
        if (nSize >= nTotalSize) {
            pTargetBlock = pHeapBlock;
            nAvailable = (u32)pNext;
        }

        pHeapBlock = pHeapBlock->pNext;
    }

    if (pTargetBlock == NULL) {
        return NULL;
    }

    nAvailable -= nTotalSize;
    pNewBlock = (SoundHeapBlockHeader*)((nAvailable + 0xF) & ~0xF);
    pMemory = pNewBlock + 1;
    pNewBlock->pPrev = (SoundHeapBlockHeader*)((u32)pMemory + size);
    pNewBlock->pNext = NULL;
    pNewBlock->unk4 = 0;
    pNewBlock->unk0 = 2;
    pNewBlock->unk2 = 0;
    pNewBlock->pNext = pTargetBlock->pNext;
    pTargetBlock->pNext = pNewBlock;
    EnableEvent(g_SoundTimerEvent);
    SoundHeapClearBlockMemory(pMemory, size);

    return pMemory;
}

void SoundHeapFree(void* pMemory) {
    SoundHeapBlockHeader* pBlock;
    SoundHeapBlockHeader* pCurrent = g_SoundHeapHead;
    SoundHeapBlockHeader* pPrev;
    SoundHeapBlockHeader* pEntry;

    DisableEvent(g_SoundTimerEvent);
    pBlock = (SoundHeapBlockHeader*)pMemory - 1;
    pEntry = pCurrent;
    pPrev = NULL;
    for (; pEntry != pBlock; pEntry = pEntry->pNext) {
        pPrev = pEntry;
    }
    pCurrent = pPrev;
    if (pCurrent != NULL) {
        pPrev->pNext = pBlock->pNext;
    }
    EnableEvent(g_SoundTimerEvent);
}

u32 SoundHeapGetLargestFreeBlockSize(void) {
    SoundHeapBlockHeader* pHeapBlock;
    s32 nMaxSize;
    s32 nSize;

    pHeapBlock = g_SoundHeapHead;
    nMaxSize = 0;
    if (pHeapBlock->pNext != NULL) {
        do {
            nSize = (u32)pHeapBlock->pNext - (u32)pHeapBlock->pPrev;
            if (nMaxSize < nSize) {
                nMaxSize = nSize;
            }
            pHeapBlock = pHeapBlock->pNext;
        } while (pHeapBlock->pNext != NULL);
    }

    nSize = g_SoundHeapEnd - (u32)pHeapBlock->pPrev;
    if (nMaxSize < nSize) {
        nMaxSize = nSize;
    }

    return nMaxSize & ~0xF;
}

void SoundHeapSetBlockMemory(void* pBlockMemory, void* pSrc, int size) {
    u32* pCurSrc;
    u32* pCurDst;
    u32* pNextSrc;
    u32* pNextDst;
    u32 word0,word1,word2,word3;

    unsigned int nCount;
    pCurDst = pBlockMemory;
    pCurSrc = pSrc;
    
    for (nCount = size >> 4; nCount != 0; nCount--) {
        word0 = pCurSrc[0];
        word1 = pCurSrc[1];
        word2 = pCurSrc[2];
        word3 = pCurSrc[3];
        
        pCurDst[0] = word0;
        pCurDst[1] = word1;
        pCurDst[2] = word2;
        pCurDst[3] = word3;

        pCurSrc += 4;
        pCurDst += 4;
    }

    for (nCount = (size >> 2) & 3; nCount != 0; nCount--) {
        *pCurDst++ = *pCurSrc++;
    }

    for (nCount = size & 3; nCount != 0; nCount--) {
        *(u8*)pCurDst = *(u8*)pCurSrc;
        pCurSrc = (u32*)((u8*)pCurSrc + 1);
        pCurDst = (u32*)((u8*)pCurDst + 1);
    }
}

void SoundHeapClearBlockMemory(void* pMemory, int size) {
    unsigned int nCount;
    u32* pDword;
    u8* pByte;

    pDword = pMemory;

    for (nCount = size >> 4; nCount != 0; nCount--) {
        pDword[3] = 0;
        pDword[2] = 0;
        pDword[1] = 0;
        pDword[0] = 0;
        pDword += 4;
    }
    
    for (nCount = (size >> 2) & 3; nCount != 0; nCount--) {
        *pDword++ = 0;
    }
    
    pByte = (u8*) pDword;
    for (nCount = size & 3; nCount != 0; nCount--) {
        *pByte++ = 0;
    }
}

void SoundSpuMemoryInitialize(void) {
    int i;
    
    for (i = MAX_SPU_MEMORY_BLOCKS - 1; i >= 0; i--) {
        g_SoundSpuMemoryBlocks[i].flags = SPU_MEMORY_FREE;
    }
    
    g_SoundSpuMemoryBlocks[0].flags = SPU_MEMORY_RESERVED | SPU_MEMORY_IN_USE;
    g_SoundSpuMemoryBlocks[0].type = 5;
    g_SoundSpuMemoryBlocks[0].spuAddress = 0;
    g_SoundSpuMemoryBlocks[0].size = SOUND_SPU_RESERVED_SIZE;
    g_SoundSpuMemoryBlocks[0].nextBlockIndex = 0;
}


// The loop is a goto back edge rather than a `while`: with a NOTE_INSN_LOOP_BEG loop.c (gcc
// 2.6.0) hoists &g_SoundSpuMemoryBlocks into the preheader and mirrors $s0/$s1; with a goto
// it re-forms the base per iteration out of a lui/addiu pair, as retail does.
int SoundSpuMemoryAllocateBlock(int size, int unkArg) {
    SoundSpuMemoryBlock* pPrevBlock;
    int address;
    SoundSpuMemoryBlock* pBlock;
    int index;

    pPrevBlock = &g_SoundSpuMemoryBlocks[0];
    address = pPrevBlock->spuAddress + pPrevBlock->size;

    if (pPrevBlock->nextBlockIndex != 0) {
scan:
        pBlock = (SoundSpuMemoryBlock *)((u8 *)g_SoundSpuMemoryBlocks + (pPrevBlock->nextBlockIndex << 4));
        if (pBlock->spuAddress - address >= size) {
            goto allocate;
        }
        pPrevBlock = pBlock;
        address = pBlock->spuAddress + pBlock->size;
        if (pPrevBlock->nextBlockIndex != 0) {
            goto scan;
        }
    }

    if (SOUND_SPU_MEMORY_SIZE - address < size) {
        return 0;
    }

allocate:
    index = SoundSpuMemoryGetFreeBlock();
    if (index < 0) {
        return 0;
    }

    pBlock = &g_SoundSpuMemoryBlocks[index];
    pBlock->flags = SPU_MEMORY_IN_USE;
    pBlock->type = 0;
    pBlock->spuAddress = address;
    pBlock->size = size;
    pBlock->nextBlockIndex = pPrevBlock->nextBlockIndex;
    pPrevBlock->nextBlockIndex = index;

    return address;
}






int SoundSpuMemoryAllocateBlockFit(int size) {
    SoundSpuMemoryBlock* pBlock;
    SoundSpuMemoryBlock* pNextBlock;
    SoundSpuMemoryBlock* pFitBlock;
    int address;
    int allocAddress;
    int index;

    pBlock = &g_SoundSpuMemoryBlocks[0];
    pFitBlock = NULL;
    while (1) {
        address = pBlock->spuAddress + pBlock->size;
        if (pBlock->nextBlockIndex == 0) {
            if (SOUND_SPU_MEMORY_SIZE - address >= size) {
                pFitBlock = pBlock;
                allocAddress = SOUND_SPU_MEMORY_SIZE - size;
            }
            break;
        }
        pNextBlock = &g_SoundSpuMemoryBlocks[pBlock->nextBlockIndex];
        if (pNextBlock->spuAddress - address >= size) {
            pFitBlock = pBlock;
            allocAddress = pNextBlock->spuAddress - size;
        }
        pBlock = pNextBlock;
    }

    if (pFitBlock == NULL) {
        return 0;
    }

    index = SoundSpuMemoryGetFreeBlock();
    if (index < 0) {
        return 0;
    }

    // Reuses pNextBlock: a second pointer local there puts the stores through lui/addiu.
    pNextBlock = &g_SoundSpuMemoryBlocks[index];
    pNextBlock->flags = SPU_MEMORY_IN_USE;
    pNextBlock->type = 0;
    pNextBlock->spuAddress = allocAddress;
    pNextBlock->size = size;
    pNextBlock->nextBlockIndex = pBlock->nextBlockIndex;
    pBlock->nextBlockIndex = index;

    return allocAddress;
}

int SoundSpuMemoryAllocateBlockAtAddress(int size, int address, int unkArg) {
    SoundSpuMemoryBlock* pPrevBlock = g_SoundSpuMemoryBlocks;
    int nSpace = 0;
    SoundSpuMemoryBlock* pBlock;
    int freeAddress = pPrevBlock->spuAddress + pPrevBlock->size;
    int endAddress = address + size;
    int index;

    while (pPrevBlock->spuAddress < address) {
        if (pPrevBlock->nextBlockIndex == 0) {
            nSpace = SOUND_SPU_MEMORY_SIZE - freeAddress;
            break;
        }
        pBlock = &g_SoundSpuMemoryBlocks[pPrevBlock->nextBlockIndex];
        if (pBlock->spuAddress >= endAddress) {
            nSpace = pBlock->spuAddress - freeAddress;
            break;
        }
        pPrevBlock = pBlock;
        freeAddress = pBlock->spuAddress + pBlock->size;
    }

    if (nSpace < size || address < freeAddress) {
        return 0;
    }

    index = SoundSpuMemoryGetFreeBlock();
    if (index < 0) {
        return 0;
    }

    pBlock = &g_SoundSpuMemoryBlocks[index];
    pBlock->flags = SPU_MEMORY_IN_USE;
    pBlock->type = 0;
    pBlock->spuAddress = address;
    pBlock->size = size;
    pBlock->nextBlockIndex = pPrevBlock->nextBlockIndex;
    pPrevBlock->nextBlockIndex = index;

    return address;
}

int SoundSpuMemoryFreeBlock(int targetAddress) {
    SoundSpuMemoryBlock* pCurBlock;
    SoundSpuMemoryBlock* pPrevBlock;
    short nNextIndex;

    pCurBlock = g_SoundSpuMemoryBlocks;
    pPrevBlock = NULL;

    while (1) {
        if (pCurBlock->spuAddress == targetAddress) {
            pPrevBlock->nextBlockIndex = pCurBlock->nextBlockIndex;
            pCurBlock->flags = SPU_MEMORY_FREE;
            pCurBlock->type = 0;
            pCurBlock->spuAddress = 0x0;
            pCurBlock->nextBlockIndex = 0;
            return targetAddress;
        }
        
        nNextIndex = pCurBlock->nextBlockIndex;
        pPrevBlock = pCurBlock;
        
        if (nNextIndex != 0) {
            pCurBlock = &g_SoundSpuMemoryBlocks[nNextIndex];
            continue;
        }
        
        return NULL;
    }
}

void SoundSpuMemorySetBlockType(int targetAddress, u_char value) {
    SoundSpuMemoryBlock *pBlock;

    pBlock = SoundSpuMemoryFindBlock(targetAddress);
    if (pBlock != NULL) {
        pBlock->type = value;
    }
}

s32 SoundUnkDebug1(void) { return 0; }

int SoundSpuMemoryGetFreeBlock() {
    int i = 0;

    while (i < MAX_SPU_MEMORY_BLOCKS) {
        if (g_SoundSpuMemoryBlocks[i].flags == SPU_MEMORY_FREE)
            return i;
        i++;
    }

    return 0;
}

// Possibly misleading name
SoundSpuMemoryBlock* SoundSpuMemoryFindBlock(int targetAddress) {
    SoundSpuMemoryBlock* pCurrent;
    SoundSpuMemoryBlock* pRes;
    
    pCurrent = g_SoundSpuMemoryBlocks;
    pRes = g_SoundSpuMemoryBlocks;
    
    while (1) {
        if (pCurrent->spuAddress != targetAddress) {
            if (pCurrent->nextBlockIndex != 0) {
                return NULL;
            }
            pCurrent = pRes;
            continue;
        }
        return pCurrent;
    }
}

AudioManager* SoundCreateAndPlayAudioManager(void* pFile, s32 volume, s32 frames) {
    AudioManager* pManager = SoundCreateAudioManagerOnHeap(pFile);

    SoundPlayAudioManager(pManager, volume, frames);
    return pManager;
}

AudioManager* SoundCreateAudioManagerOnHeap(void* pFile) {
    SoundSeqHeader* pSeq = pFile;
    AudioManager* pNew;
    s16 status;
    s32 size;

    status = (s16)SoundUnkDebug0(pFile);
    if (status != 0) {
        SoundHandleError(status);
        return NULL;
    }

    size = SoundCalculateAudioManagerSize(pSeq->elementCount);
    if (pSeq->percussionCount != 0) {
        size += SOUND_PERCUSSION_TABLE_SIZE;
    }

    pNew = SoundHeapAllocate(size);
    if (pNew == NULL) {
        SoundHandleError(SOUND_ERR_HEAP_ALLOC_FAILED);
        return NULL;
    }

    pNew->pSeqHeader = pSeq;
    if (pSeq->percussionCount != 0) {
        SoundCopyPercussionTable(pNew, pSeq);
    }
    SoundLoadAudioManagerSequenceHeader(pNew);
    SoundInitSequenceElements(pNew);
    pNew->muteFlags = 0;
    SoundAddAudioManagerToList(pNew);

    return pNew;
}

AudioManager* SoundCreateAudioManagerInPlace(SoundSeqHeader* pSeq, AudioManager* pNew) {
    s16 status;
    s32 size;

    status = (s16)SoundUnkDebug0(pSeq);
    if (status != 0) {
        SoundHandleError(status);
        return NULL;
    }

    size = SoundCalculateAudioManagerSize(pSeq->elementCount);
    if (pSeq->percussionCount != 0) {
        size += SOUND_PERCUSSION_TABLE_SIZE;
    }
    SoundHeapClearBlockMemory(pNew, size);

    pNew->pSeqHeader = pSeq;
    if (pSeq->percussionCount != 0) {
        SoundCopyPercussionTable(pNew, pSeq);
    }
    SoundLoadAudioManagerSequenceHeader(pNew);
    SoundInitSequenceElements(pNew);
    pNew->muteFlags = 0;
    SoundAddAudioManagerToList(pNew);
    pNew->flags |= SOUND_MANAGER_FLAG_IN_PLACE;

    return pNew;
}

void SoundDestroyAudioManager(AudioManager* pManager) {
    if (pManager->flags & SOUND_MANAGER_FLAG_PLAYING) {
        SoundStopAudioManager(pManager);
    }

    if ((s16)SoundUnkDebug0(pManager->pSeqHeader) != 0) {
        SoundHandleError(SOUND_ERR_INVALID_SEQ_HEADER);
        return;
    }

    if (SoundRemoveAudioManagerFromList(pManager) != 0) {
        SoundHandleError(SOUND_ERR_INVALID_MANAGER);
        return;
    }

    SoundFreeAudioManagerBackups(pManager);

    if (!(pManager->flags & SOUND_MANAGER_FLAG_IN_PLACE)) {
        SoundHeapFree(pManager);
    }
}

void SoundPlayAudioManager(AudioManager* pManager, s32 volume, s32 frames) {
    s16 status;

    if (pManager == NULL) {
        SoundHandleError(SOUND_ERR_INVALID_MANAGER);
        return;
    }

    pManager->flags &= ~SOUND_MANAGER_FLAG_PLAYING;
    status = (s16)SoundUnkDebug0(pManager->pSeqHeader);
    if (status != 0) {
        SoundHandleError(SOUND_ERR_INVALID_SEQ_HEADER);
        return;
    }

    if (pManager->flags & SOUND_MANAGER_FLAG_PLAYING) {
        SoundStopAudioManager(pManager);
    }

    DisableEvent(g_SoundTimerEvent);
    SoundLoadAudioManagerSequenceHeader(pManager);
    SoundInitSequenceElements(pManager);
    pManager->volumeInterpolator.currentValue = 0;
    SoundSetAudioManagerVolumeWithFade(pManager, volume, frames);

    pManager->flags |= SOUND_MANAGER_FLAG_PLAYING;
    EnableEvent(g_SoundTimerEvent);
}

void SoundReloadAudioManagerSamples(AudioManager* pManager, s32 volume, s32 frames) {
    AudioElement* pElement;
    SoundWDSEntry* pWds;
    SoundWdsTone* pTone;
    u32 sampleStart;
    s32 cnt;

    if (pManager == NULL) {
        SoundHandleError(SOUND_ERR_INVALID_MANAGER);
        return;
    }

    pElement = &pManager->elements[0];
    cnt = pManager->elementCount;
    do {
        cnt--;
        pWds = SoundFindWdsEntry(pElement->sndId);
        pElement->pWds = (u32)pWds;
        pTone = &pWds->tones[pElement->toneIndex];
        sampleStart = pTone->sampleOffset << 3;
        pElement->voice_data.startAddress = sampleStart + pWds->spuMemoryAddress;
        pElement->voice_data.loopAddress = sampleStart + (pTone->loopOffset << 3);
        pElement->voice_data.flags = SOUND_VOICE_FLAG_EVERYTHING;
        pElement++;
    } while (cnt);

    pManager->volumeInterpolator.currentValue = 0;
    pManager->flags |= SOUND_MANAGER_FLAG_NEEDS_ACTIVATION;
    SoundSetAudioManagerVolumeWithFade(pManager, volume, frames);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundStopAudioManager(AudioManager* manager) {
    if (manager == NULL) {
        SoundHandleError(SOUND_ERR_INVALID_MANAGER);
        return;
    }
    manager->flags &= ~SOUND_MANAGER_FLAG_PLAYING;
    // no manager is passed
    ((void (*)(void))SoundReleaseAllVoices)();
}

//----------------------------------------------------------------------------------------------------------------------
void SoundFadeOutAudioManager(AudioManager* manager, s32 frames) {
    if (manager == NULL) {
        SoundHandleError(SOUND_ERR_INVALID_MANAGER);
        return;
    }
    SoundSetAudioManagerVolumeWithFade(manager, 0, frames);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundStopAllAudioManagers(void) {
    AudioManager* pManager;

    pManager = g_SoundAudioManagerListHead;
    if (pManager != NULL) {
        do {
            if (pManager->flags & SOUND_MANAGER_FLAG_SEQUENCE_LOADED) {
                pManager->flags &= ~SOUND_MANAGER_FLAG_PLAYING;
                SoundReleaseAllVoices(pManager);
            }
            pManager = pManager->next;
        } while (pManager != NULL);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundNop(void) {}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetSoundEffectsEnabled(s32 bIn) {
    if (bIn != 0) {
        g_SoundControlFlags |= SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED;
    } else {
        SoundStopAllElements();
        g_SoundControlFlags &= ~SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED;
    }
}

s32 SoundSetSoundEffectChannelCount(s32 count) {
    if (count) {
        if (count > SOUND_EFFECT_CHANNEL_COUNT_MAX) {
            count = SOUND_EFFECT_CHANNEL_COUNT_MAX;
        }
        if (count < SOUND_EFFECT_CHANNEL_COUNT_MIN) {
            count = SOUND_EFFECT_CHANNEL_COUNT_MIN;
        }
        g_SoundSoundEffectChannelCount = count & 0xFE;
    }

    return g_SoundSoundEffectChannelCount;
}

void SoundPlaySoundEffectOnLastPair(s32 soundId) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        s32 element = g_SoundEffectElementCount;

        element -= SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        SoundStartEffectElements((s16)(element | (s16)SOUND_REQUEST_LAST_PAIR), soundId, SOUND_EFFECT_PAIR_VOLUME, SOUND_PAN_CENTER);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundPlaySoundEffectOnReservedPair(s32 soundId) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        SoundStartEffectElements(SOUND_RESERVED_PAIR_ELEMENT | SOUND_REQUEST_RESERVED_PAIR, soundId, SOUND_EFFECT_PAIR_VOLUME, SOUND_PAN_CENTER);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundPlaySoundEffectOnFreePair(s32 soundId) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        s32 element = SoundAllocateSoundEffectElements(soundId, SOUND_EFFECT_ELEMENT_PAIR_COUNT);

        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        SoundStartEffectElements((s16)(element | SOUND_REQUEST_FREE_PAIR), soundId, SOUND_EFFECT_PAIR_VOLUME, SOUND_PAN_CENTER);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundPlaySoundEffectOnPair(s32 soundId, s32 element) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        SoundStartEffectElements(
            ((element & 0xFE) ^ SOUND_EFFECT_ELEMENT_PAIR_STRIDE) | SOUND_REQUEST_FREE_PAIR,
            soundId,
            SOUND_EFFECT_PAIR_VOLUME,
            SOUND_PAN_CENTER
        );
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundPlaySoundEffectOnFreePairWithLevels(s32 soundId, s32 volume, s32 pan) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        s32 element = SoundAllocateSoundEffectElements(soundId, SOUND_EFFECT_ELEMENT_PAIR_COUNT);

        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        ((void (*)(s16, s32, s32, s32))SoundStartEffectElements)((s16)(element | SOUND_REQUEST_FREE_PAIR), soundId, (s16)(volume << 8), (s16)(pan << 8));
    }
}

void SoundPlaySoundEffectOnPairWithLevels(s32 soundId, s32 element, s32 volume, s32 pan) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        ((void (*)(s16, s32, s32, s32))SoundStartEffectElements)(((element & 0xFE) ^ SOUND_EFFECT_ELEMENT_PAIR_STRIDE) | SOUND_REQUEST_FREE_PAIR, soundId, (s16)(volume << 8), (s16)(pan << 8));
    }
}

void SoundStopAllElements(void) {
    AudioManager* pManager = g_SoundEffectAudioManager;
    AudioElement* pElement = &pManager->elements[0];
    u32 cnt = g_SoundEffectElementCount;

    DisableEvent(g_SoundTimerEvent);
    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            pElement->active_flag = 0;
            SoundReleaseVoiceFromChannel(&pElement->voice_data, pElement->voice_number);
        }
        pElement++;
        cnt--;
    } while (cnt);
    pManager->activeElementMask = 0;
    EnableEvent(g_SoundTimerEvent);
}

void SoundStopElementsForSoundFile(SoundFile* pSoundFile) {
    AudioManager* pManager = g_SoundEffectAudioManager;
    AudioElement* pElement = &pManager->elements[0];
    u32 cnt = g_SoundEffectElementCount;
    s16 sedId = pSoundFile->sedId;

    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            // soundId holds two 16-bit ids; the second one is the owning file's sedId
            if ((pElement->soundId >> 16) == sedId) {
                pElement->active_flag = 0;
                pManager->activeElementMask &= ~(1 << (u8)pElement->elementIndex);
                SoundReleaseVoiceFromChannel(&pElement->voice_data, pElement->voice_number);
            }
        }
        pElement++;
        cnt--;
    } while (cnt);
}

void SoundStopElementsById(s32 sedId) {
    AudioManager* pManager = g_SoundEffectAudioManager;
    AudioElement* pElement = &pManager->elements[0];
    u32 cnt = g_SoundEffectElementCount;

    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            if (pElement->soundId == sedId) {
                pElement->active_flag = 0;
                pManager->activeElementMask &= ~(1 << (u8)pElement->elementIndex);
                SoundReleaseVoiceFromChannel(&pElement->voice_data, pElement->voice_number);
            }
        }
        pElement++;
        cnt--;
    } while (cnt);
}

void SoundStopElementsByIndex(s32 elementIndex) {
    AudioManager* pManager;
    AudioElement* pElement;
    u32 cnt;

    elementIndex &= 0xFE;
    elementIndex ^= SOUND_EFFECT_ELEMENT_PAIR_STRIDE;
    cnt = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
    pManager = g_SoundEffectAudioManager;
    pElement = &pManager->elements[elementIndex];

    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            pElement->active_flag = 0;
            pManager->activeElementMask &= ~(1 << (u8)pElement->elementIndex);
            SoundReleaseVoiceFromChannel(&pElement->voice_data, pElement->voice_number);
        }
        pElement++;
        cnt--;
    } while (cnt);
}

void SoundNop2(void) {}

void SoundNop3(void) {}

void SoundSetElementVolumeById(s32 id, s32 value) {
    AudioManager* pManager = g_SoundEffectAudioManager;
    AudioElement* pElement = &pManager->elements[0];
    u32 cnt = g_SoundEffectElementCount;

    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            if (pElement->soundId == id) {
                pElement->volume = value << 8;
                pElement->status_flags = SOUND_STATUS_VOLUME_CHANGE;
            }
        }
        pElement++;
        cnt--;
    } while (cnt);
}

void SoundSetElementVolumeByIndex(s32 elementIndex, s32 value) {
    AudioElement* pElement;
    u32 cnt;

    elementIndex &= 0xFE;
    elementIndex ^= SOUND_EFFECT_ELEMENT_PAIR_STRIDE;
    cnt = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
    pElement = &g_SoundEffectAudioManager->elements[elementIndex];

    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            pElement->volume = value << 8;
            pElement->status_flags = SOUND_STATUS_VOLUME_CHANGE;
        }
        pElement++;
        cnt--;
    } while (cnt);
}

void SoundFadeElementVolumeById(s32 id, s32 value, s32 frames) {
    AudioManager* pManager = g_SoundEffectAudioManager;
    AudioElement* pElement = &pManager->elements[0];
    u32 cnt = g_SoundEffectElementCount;
    s32 volume = value << 8;
    s32 delta;

    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            if (pElement->soundId == id) {
                delta = volume - pElement->volume;
                if (delta) {
                    if (frames == 0) {
                        frames = 1;
                    }
                    pElement->volumeStep = delta / frames;
                    pElement->volumeTarget = volume;
                    pElement->volumeFrames = frames;
                    pElement->rampFlags |= SOUND_RAMP_FLAG_VOLUME;
                }
            }
        }
        pElement++;
        cnt--;
    } while (cnt);
}

void SoundFadeElementVolumeByIndex(s32 elementIndex, s32 value, s32 frames) {
    AudioElement* pElement;
    u32 cnt;
    s32 volume;
    s32 delta;

    elementIndex &= 0xFE;
    elementIndex ^= SOUND_EFFECT_ELEMENT_PAIR_STRIDE;
    cnt = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
    volume = value << 8;
    pElement = &g_SoundEffectAudioManager->elements[elementIndex];

    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            delta = volume - pElement->volume;
            if (delta) {
                if (frames == 0) {
                    frames = 1;
                }
                pElement->volumeStep = delta / frames;
                pElement->volumeTarget = volume;
                pElement->volumeFrames = frames;
                pElement->rampFlags |= SOUND_RAMP_FLAG_VOLUME;
            }
        }
        pElement++;
        cnt--;
    } while (cnt);
}

void SoundSetElementPanById(s32 id, s32 value) {
    AudioManager* pManager = g_SoundEffectAudioManager;
    AudioElement* pElement = &pManager->elements[0];
    u32 cnt = g_SoundEffectElementCount;

    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            if (pElement->soundId == id) {
                pElement->pan = value << 8;
                pElement->status_flags = SOUND_STATUS_VOLUME_CHANGE;
            }
        }
        pElement++;
        cnt--;
    } while (cnt);
}

void SoundSetElementPanByIndex(s32 elementIndex, s32 value) {
    AudioElement* pElement;
    u32 cnt;
    s32 volume;

    elementIndex &= 0xFE;
    elementIndex ^= SOUND_EFFECT_ELEMENT_PAIR_STRIDE;
    cnt = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
    volume = value << 8;
    pElement = &g_SoundEffectAudioManager->elements[elementIndex];

    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            pElement->pan = volume;
            pElement->status_flags = SOUND_STATUS_VOLUME_CHANGE;
        }
        pElement++;
        cnt--;
    } while (cnt);
}

s32 SoundGetActiveElementMask(s32 id) {
    AudioElement* pElement = &g_SoundEffectAudioManager->elements[0];
    u32 bit = 1;
    s32 count = g_SoundEffectElementCount;
    s32 result = 0;

    if (id == -1) {
        do {
            if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
                result |= bit;
            }
            pElement++;
            bit <<= 1;
        } while (--count);
    } else {
        do {
            if ((pElement->active_flag & SOUND_CHANNEL_ACTIVE) && pElement->soundId == id) {
                result |= bit;
            }
            pElement++;
            bit <<= 1;
        } while (--count);
    }

    return result;
}

s32 SoundAllocateSoundEffectElements(s32 soundId, s32 count) {
    AudioManager* pManager = g_SoundEffectAudioManager;
    AudioElement* pElement = &pManager->elements[0];
    u32 cnt = g_SoundEffectElementCount;
    s32 index;
    s32 bestIndex;
    u32 bestTick;
    u32 lowMask;
    u32 blockMask;
    s32 limit;
    u32 exclude = 0; // must stay a variable: retail's mask test builds ~0 in a register, not a literal
    u32 activeMask;
    s32 span;

    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            if (pElement->soundId == soundId) {
                pElement->active_flag = 0;
                pManager->activeElementMask &= ~(1 << (u8)pElement->elementIndex);
                SoundReleaseVoiceFromChannel(&pElement->voice_data, pElement->voice_number);
            }
        }
        pElement++;
        cnt--;
    } while (cnt);

    limit = pManager->elementCount - g_SoundSoundEffectChannelCount;
    pManager = g_SoundEffectAudioManager;
    span = count + 2;
    index = g_SoundEffectElementCount - span;
    lowMask = ~0u >> (32 - count);
    bestTick = -1;
    blockMask = lowMask << index;
    activeMask = ~exclude & pManager->activeElementMask;
    pElement = &pManager->elements[index];
    if (activeMask & blockMask) {
        do {
            if (pElement->startTick < bestTick && (u8)pElement->requestFlags < SOUND_REQUEST_STEAL_LIMIT) {
                bestTick = pElement->startTick;
                bestIndex = index;
            }
            blockMask >>= count;
            if (blockMask < lowMask || (u32)index <= (u32)limit) {
                index = bestIndex;
                break;
            }
            pElement -= count;
            index -= count;
        } while (activeMask & blockMask);
    }

    return index;
}

s32 SoundAudioManagerIsActive(AudioManager* pManager) {
    return (u16)pManager->flags >> 15;
}

void SoundSetAudioManagerTempoScaleWithFade(AudioManager* pManager, s32 scale, s32 frames) {
    s32 delta;

    if (scale == 0) {
        scale = SOUND_TEMPO_SCALE_UNITY;
    }

    pManager->tempoScaleInterpolator.targetValue = scale;

    if (frames == 0) {
        s32 product = (s16)(pManager->tempo >> 16) * scale;

        pManager->tempoScaleInterpolator.counter = 0;
        pManager->tempoScaleInterpolator.currentValue = scale << 16;
        pManager->tickRate = product;
    } else {
        delta = (scale << 16) - pManager->tempoScaleInterpolator.currentValue;
        if (delta != 0) {
            pManager->tempoScaleInterpolator.counter = frames;
            pManager->tempoScaleInterpolator.stepIncrement = delta / frames;
        }
    }
}

void SoundSetAudioManagerVolumeWithFade(AudioManager* pManager, s32 volume, s32 frames) {
    s32 delta;

    pManager->volumeInterpolator.targetValue = volume << 8;

    if (frames == 0) {
        pManager->volumeInterpolator.currentValue = volume << 24;
        pManager->volumeInterpolator.counter = 0;
        SoundSetStatusFlagsOnActiveElements(SOUND_STATUS_VOLUME_CHANGE, pManager);
    } else {
        delta = (volume << 16) - (pManager->volumeInterpolator.currentValue >> 8);
        if (delta == 0) {
            return;
        }
        pManager->volumeInterpolator.counter = frames;
        pManager->volumeInterpolator.stepIncrement = (delta / frames) << 8;
    }

    if ((pManager->flags & SOUND_MANAGER_FLAG_NEEDS_ACTIVATION) && volume != 0) {
        SoundActivateAudioManager(pManager);
    }
}

void SoundSetAudioManagerNoteOffsetWithFade(AudioManager* pManager, s32 noteOffset, s32 frames) {
    s32 delta;

    pManager->noteInterpolator.targetValue = noteOffset << 8;

    if (frames == 0) {
        pManager->noteInterpolator.currentValue = noteOffset << 24;
        pManager->noteInterpolator.counter = 0;
        SoundSetStatusFlagsOnActiveElements(SOUND_STATUS_PLAYING_NTOE, pManager);
    } else {
        delta = (noteOffset << 16) - (pManager->noteInterpolator.currentValue >> 8);
        if (delta != 0) {
            pManager->noteInterpolator.counter = frames;
            pManager->noteInterpolator.stepIncrement = (delta / frames) << 8;
        }
    }
}

void SoundSetAudioManagerPanWithFade(AudioManager* pManager, s32 pan, s32 frames) {
    s32 delta;

    pManager->panInterpolator.targetValue = pan << 8;

    if (frames == 0) {
        pManager->panInterpolator.currentValue = pan << 24;
        pManager->panInterpolator.counter = 0;
        SoundSetStatusFlagsOnActiveElements(SOUND_STATUS_VOLUME_CHANGE, pManager);
    } else {
        delta = (pan << 16) - (pManager->panInterpolator.currentValue >> 8);
        if (delta != 0) {
            pManager->panInterpolator.counter = frames;
            pManager->panInterpolator.stepIncrement = (delta / frames) << 8;
        }
    }
}

void SoundActivateAudioManager(AudioManager* pManager) {
    DisableEvent(g_SoundTimerEvent);

    if (g_SoundControlFlags & SOUND_CTL_FLAG_REVERB_ENABLED) {
        SoundSetReverbModeWithAllocation(pManager->reverbType, pManager->reverbDepth, pManager->reverbDelay, pManager->reverbFeedback);
    }

    SoundSetFlagsOnActiveVoices(pManager, SOUND_VOICE_FLAG_EVERYTHING);
    SoundSetElementsStatusFlag1(pManager);
    pManager->flags = (pManager->flags & ~SOUND_MANAGER_FLAG_NEEDS_ACTIVATION) | SOUND_MANAGER_FLAG_PLAYING;
    EnableEvent(g_SoundTimerEvent);
}

// Mutes or unmutes the voices selected by `flags`, one bit per element.
void SoundMuteElementsByFlags(AudioManager* pManager, u32 flags) {
    AudioElement* pElement;
    s32 count;

    if (pManager == NULL) {
        return;
    }

    pManager->muteFlags = flags;
    pElement = pManager->elements;
    count = pManager->elementCount;
    do {
        if (pElement->active_flag != 0) {
            if (flags & 1) {
                if (!(pElement->active_flag & SOUND_CHANNEL_MUTED)) {
                    pElement->active_flag |= SOUND_CHANNEL_MUTED;
                    if (pManager->flags & SOUND_MANAGER_FLAG_PLAYING) {
                        SoundStopVoiceOnChannel(&pElement->voice_data, pElement->voice_number);
                    }
                }
            } else {
                if (pElement->active_flag & SOUND_CHANNEL_MUTED) {
                    pElement->active_flag &= ~SOUND_CHANNEL_MUTED;
                    if ((*(u32*)&pElement->active_flag & (SOUND_CHANNEL_PERCUSSION_ACTIVE | SOUND_CHANNEL_HOLD_NOTE)) == SOUND_CHANNEL_HOLD_NOTE) {
                        if (pManager->flags & SOUND_MANAGER_FLAG_PLAYING) {
                            SoundAssignVoiceToChannelAndPlay(&pElement->voice_data, pElement->voice_number);
                        }
                    }
                }
            }
        }
        pElement++;
        flags >>= 1;
    } while (--count != 0);
}

void SoundSetAudioManagerScriptCondition(AudioManager* pManager, u8 value) {
    pManager->scriptCondition = value;
}

// The play-time record SoundGetAudioManagerPlayTime fills.
typedef struct {
    /* 0x0 */ u32 playTicks;
    /* 0x4 */ u16 ticks; // ticks past the last whole second
    /* 0x6 */ u16 seconds; // seconds past the last whole minute
    /* 0x8 */ u16 minutes;
} SoundPlayTime; // Size: 0xA

void SoundGetAudioManagerPlayTime(AudioManager* pManager, SoundPlayTime* pOut) {
    u32 total = (u32)pManager->playTime >> 8;
    u32 field = total / SOUND_TIMER_TICKS_PER_SECOND;
    u32 index = field / SOUND_SECONDS_PER_MINUTE;

    pOut->playTicks = pManager->playTicks;
    pOut->ticks = total - field * SOUND_TIMER_TICKS_PER_SECOND;
    pOut->seconds = field - index * SOUND_SECONDS_PER_MINUTE;
    pOut->minutes = index;
}

u16* SoundGetLowestActiveElementCounter(AudioManager* pManager) {
    AudioElement* pElement = pManager->elements;
    u16 count = pManager->elementCount;
    u16* pResult = &pManager->lowestLoopCount;
    u16 best = SOUND_LOOP_COUNT_NONE;

    do {
        if (pElement->active_flag != 0 && pElement->loopCount < best) {
            best = pElement->loopCount;
        }
        pElement++;
    } while (--count);

    if (best == SOUND_LOOP_COUNT_NONE) {
        best = 0;
    }
    *pResult = best;
    return pResult;
}

// The name of the sequence a manager plays ("battle2", "lahan"), or 0; nothing calls it.
s32 SoundGetAudioManagerSequenceName(AudioManager* pManager) {
    AudioManager* pCurrent = g_SoundAudioManagerListHead;
    s32 result;

    if (pManager != NULL) {
        while (pCurrent != NULL && pCurrent != pManager) {
            pCurrent = pCurrent->next;
        }
    }

    if (pCurrent != NULL) {
        SoundSeqHeader* pSeq = pCurrent->pSeqHeader;

        result = pSeq->nameOffset + (s32)pSeq;
    } else {
        result = 0;
    }

    return result;
}

void SoundSetAudioManagerBackupState(AudioManager* pManager, s32 mode) {
    switch (mode) {
    case SOUND_MANAGER_BACKUP_DISCARD:
        SoundDiscardAudioManagerBackup(pManager);
        break;
    case SOUND_MANAGER_BACKUP_SAVE:
        SoundSaveAudioManagerBackup(pManager);
        break;
    case SOUND_MANAGER_BACKUP_RESTORE:
        SoundRestoreAudioManagerBackup(pManager);
        break;
    }
}

void SoundDiscardAudioManagerBackup(AudioManager* pManager) {
    if (pManager->flags & SOUND_MANAGER_FLAG_BACKUP_SAVED) {
        pManager->flags &= ~SOUND_MANAGER_FLAG_BACKUP_SAVED;
        SoundFreeAudioManagerBackups(pManager);
    }
}

void SoundSaveAudioManagerBackup(AudioManager* pManager) {
    AudioManager* pCopy;
    s32 size;

    DisableEvent(g_SoundTimerEvent);
    size = SoundCalculateAudioManagerSize(pManager->elementCount);
    if (pManager->pBackup == NULL) {
        pCopy = SoundHeapAllocate(size);
    }
    if (pCopy == NULL) {
        EnableEvent(g_SoundTimerEvent);
        return;
    }

    pManager->flags |= SOUND_MANAGER_FLAG_BACKUP_SAVED;
    pManager->pBackup = pCopy;
    SoundHeapSetBlockMemory(pCopy, pManager, size);
    pCopy->next = NULL;
    pCopy->pBackup = NULL;
    pManager->restoreTicks = 0;
    EnableEvent(g_SoundTimerEvent);
}

void SoundRestoreAudioManagerBackup(AudioManager* pManager) {
    s32 savedValue;

    if (pManager->pBackup != NULL && (pManager->flags & SOUND_MANAGER_FLAG_BACKUP_SAVED)) {
        DisableEvent(g_SoundTimerEvent);
        SoundReleaseAllVoices(pManager);
        savedValue = pManager->playTicks;
        SoundCopyAudioManagerData(pManager, pManager->pBackup);
        pManager->restoreTicks = savedValue;
        SoundSetFlagsOnActiveVoices(pManager, SOUND_VOICE_FLAG_EVERYTHING);
        SoundSetElementsStatusFlag1(pManager);
        EnableEvent(g_SoundTimerEvent);
    }
}

void SoundSeekAudioManagerToBar(AudioManager* pManager, u16 bar) {
    s32 tempoScale = SOUND_MANAGER_SEEK_TEMPO_SCALE;
    u_long event = g_SoundTimerEvent;

    pManager->flags |= SOUND_MANAGER_FLAG_SEEKING;
    pManager->seekBar = bar;
    DisableEvent(event);
    SoundReleaseAllVoices(pManager);
    EnableEvent(g_SoundTimerEvent);
    pManager->tempoScaleInterpolator.targetValue = tempoScale;
    pManager->tempoScaleInterpolator.counter = 0;
    pManager->tempoScaleInterpolator.currentValue = tempoScale << 16;
    pManager->tickRate = (pManager->tempo >> 16) * tempoScale;
}
/*
Attempt (87.10%, same size): every instruction is right; only the first eight are
ordered differently. The original schedules `lui/lw a0` (DisableEvent's argument)
before `sw ra`/`lhu`/`sh a1,30(pManager)`, gcc puts them after. Statement order of the
two field updates does not change it.
void SoundSeekAudioManagerToBar(AudioManager* pManager, u16 bar) {
    s32 tempoScale = 0x7F00;

    pManager->flags |= 0x20;
    pManager->seekBar = bar;
    DisableEvent(g_SoundTimerEvent);
    SoundReleaseAllVoices(pManager);
    EnableEvent(g_SoundTimerEvent);
    pManager->tempoScaleInterpolator.targetValue = tempoScale;
    pManager->tempoScaleInterpolator.counter = 0;
    pManager->tempoScaleInterpolator.currentValue = tempoScale << 16;
    pManager->tickRate = (pManager->tempo >> 16) * tempoScale;
}
*/

//----------------------------------------------------------------------------------------------------------------------
void SoundSetElementsStatusFlag1(AudioManager* manager) {
    AudioElement* pElement;
    u32 cnt;

    cnt = manager->elementCount;
    pElement = &manager->elements[0];

    do {
        // What's going on here? Are the first two fields just a u32?
        if ((*(u32*)pElement & (SOUND_CHANNEL_ACTIVE | SOUND_CHANNEL_HOLD_NOTE)) == (SOUND_CHANNEL_ACTIVE | SOUND_CHANNEL_HOLD_NOTE)) {
            // I'm beginning to think that this isn't just a flag for activity considering this mask
            if ((pElement->active_flag & (SOUND_CHANNEL_PERCUSSION_ACTIVE | SOUND_CHANNEL_MUTED)) == 0) {
                pElement->status_flags |= SOUND_STATUS_KEY_ON;
            }
        }
        pElement++;
        cnt--;
    } while (cnt);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundAbortAllVoices(AudioManager* manager) {
    AudioElement* pElement;
    u32 cnt;

    cnt = manager->elementCount;
    pElement = &manager->elements[0];

    do {

        if (pElement->active_flag) {
            SoundAbortVoiceOnChannel(&pElement->voice_data, pElement->voice_number);
        }
        pElement++;
        cnt--;
    } while (cnt);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundReleaseAllVoices(AudioManager* manager) {
    AudioElement* pElement;
    u32 cnt;

    cnt = manager->elementCount;
    pElement = &manager->elements[0];

    do {
        SoundReleaseVoiceFromChannel(&pElement->voice_data, pElement->voice_number);
        pElement++;
        cnt--;
    } while (cnt);
}

// One 5-byte record of the percussion map: the slot it fills and the word stored there.
typedef struct {
    /* 0x0 */ u8 index;
    /* 0x1 */ u8 value[4];
} SoundPercussionEntry; // Size: 0x5

// One 4-byte slot of the percussion table the manager's heap block ends with.
typedef struct {
    /* 0x0 */ u8 tone; // indexes the WDS tone table
    /* 0x1 */ u8 tune;
    /* 0x2 */ u8 unk2;
    /* 0x3 */ u8 pan;
} SoundPercussionTone; // Size: 0x4

void SoundCopyPercussionTable(AudioManager* pManager, SoundSeqHeader* pSeq) {
    u32* pTable;
    u32* pSlot;
    SoundPercussionEntry* pEntry;
    u32 cnt;

    // the percussion map is the tail of the manager's heap block
    pTable = (u32*)((u8*)pManager + SoundCalculateAudioManagerSize(pSeq->elementCount));
    pManager->pPercussionData = (s32)pTable;
    pEntry = (SoundPercussionEntry*)((u8*)pSeq + pSeq->percussionOffset);
    cnt = pSeq->percussionCount;

    do {
        u32 value = pEntry->value[0] | (pEntry->value[1] << 8) | (pEntry->value[2] << 16) | (pEntry->value[3] << 24);

        pSlot = pTable + pEntry->index;
        *pSlot = value;
        pEntry++;
        cnt--;
    } while (cnt);
}

AudioManager* SoundCreateAudioManagerForElementCount(s32 elementCount) {
    s32 count = elementCount & ~1;
    AudioManager* pManager;
    AudioElement* pElement;
    s32 i;
    s32 voiceNumber;
    s32 nRemaining;

    g_SoundEffectElementCount = count;
    pManager = SoundHeapAllocate(SoundCalculateAudioManagerSize(count));
    if (pManager == NULL) {
        SoundHandleError(SOUND_ERR_HEAP_ALLOC_FAILED);
        return NULL;
    }

    SoundResetAudioManager(pManager);

    pElement = &pManager->elements[0];
    voiceNumber = NUM_VOICES - count;
    nRemaining = count;
    i = 0;
    do {
        pElement->active_flag = 0;
        pElement->elementIndex = i++;
        pElement->voice_number = voiceNumber;
        pElement++;
        voiceNumber++;
        nRemaining--;
    } while (nRemaining);

    SoundAddAudioManagerToList(pManager);
    return pManager;
}

void SoundFreeAudioManager(AudioManager* pManager) {
    SoundRemoveAudioManagerFromList(pManager);
    SoundHeapFree(pManager);
}

void SoundLoadAudioManagerSequenceHeader(AudioManager* pManager) {
    SoundSeqHeader* pSeq = pManager->pSeqHeader;
    s16 status;

    status = (s16)SoundUnkDebug0(pManager->pSeqHeader);
    if (status != 0) {
        SoundHandleError(SOUND_ERR_INVALID_SEQ_HEADER);
        return;
    }

    pManager->flags |= SOUND_MANAGER_FLAG_SEQUENCE_LOADED;
    pManager->elementSoundId = pSeq->elementSoundId;
    pManager->elementCount = pSeq->elementCount;
    pManager->sndId = pSeq->sndId;
    pManager->unk_0x18 = pSeq->unk18;
    pManager->reverbType = pSeq->reverbType;
    pManager->reverbDepth = pSeq->reverbDepth << 8;
    pManager->reverbDelay = pSeq->reverbDelay;
    pManager->reverbFeedback = pSeq->reverbFeedback;

    if (g_SoundControlFlags & SOUND_CTL_FLAG_REVERB_ENABLED) {
        SoundSetReverbModeWithAllocation((s8)pManager->reverbType, pManager->reverbDepth, pManager->reverbDelay, pManager->reverbFeedback);
    }

    SoundInitializeAudioManager(pManager);
}

void SoundResetAudioManager(AudioManager* pManager) {
    pManager->flags = SOUND_MANAGER_FLAG_SOUND_EFFECT;
    pManager->elementSoundId = 0x7FFF;
    pManager->sndId = 0;
    pManager->unk_0x18 = 0x7F;
    pManager->elementCount = g_SoundEffectElementCount;
    SoundInitializeAudioManager(pManager);
}

//----------------------------------------------------------------------------------------------------------------------
// TODO(jperos): Boy, we really need some names of this stuff
void SoundInitializeAudioManager(AudioManager* manager) {
    SoundFreeAudioManagerBackups(manager);

    manager->barCount = 1;
    manager->unk_0x1a = 0;
    manager->scriptCondition = 0;
    manager->lowestLoopCount = 0;
    manager->beatCount = 0;
    manager->beatsPerBar = SOUND_DEFAULT_BEATS_PER_BAR;
    manager->tickCount = 1;
    manager->ticksPerBeat = SOUND_TICKS_PER_WHOLE_NOTE / SOUND_DEFAULT_BEAT_DIVISOR;
    manager->beatDivisor = SOUND_DEFAULT_BEAT_DIVISOR;
    manager->unk_0x3e = SOUND_DEFAULT_BEATS_PER_BAR;

    manager->tempoScaleInterpolator.currentValue = SOUND_TEMPO_SCALE_UNITY << 16;
    manager->volumeInterpolator.currentValue = SOUND_ELEMENT_VOLUME_FULL;

    manager->tempo = SOUND_TEMPO_DEFAULT << 16;
    manager->tickRate = SOUND_TEMPO_DEFAULT * SOUND_TEMPO_SCALE_UNITY;
    manager->playTime = 0;
    manager->playTicks = 0;
    manager->timerTicks = 0;
    manager->activeElementMask = 0;
    manager->noteInterpolator.currentValue = 0;
    manager->panInterpolator.currentValue = 0;
    manager->tempoScaleInterpolator.counter = 0;
    manager->volumeInterpolator.counter = 0;
    manager->noteInterpolator.counter = 0;
    manager->panInterpolator.counter = 0;
    manager->tempoStep = 0;
    manager->tempoFrames = 0;
    manager->tickAccumulator = 0x00010000;
}

void SoundInitSequenceElements(AudioManager* pManager) {
    s32 count = pManager->elementCount;
    SoundSeqHeader* pSeq;
    AudioElement* pElement;
    u16* pScriptOffset;
    SoundWDSEntry* pWds;
    u32 ip;
    u32 aliveBits;
    s32 bit;
    s32 i;
    s32 voice;
    s32 j;

    if (count == 0) {
        return;
    }

    pElement = pManager->elements;
    i = 0;
    voice = -1;
    aliveBits = 0;
    pSeq = pManager->pSeqHeader;
    pScriptOffset = pSeq->scriptOffsets;
    pWds = SoundFindWdsEntry(pManager->sndId);
    if (pWds == NULL) {
        pWds = g_SoundWdsLinkedList;
    }

    do {
        if (*pScriptOffset != 0) {
            bit = 1 << i;
            aliveBits |= bit;
            if (pManager->muteFlags & bit) {
                pElement->active_flag = SOUND_CHANNEL_ACTIVE | SOUND_CHANNEL_MUTED | SOUND_CHANNEL_REST_NOTE;
            } else {
                pElement->active_flag = SOUND_CHANNEL_ACTIVE | SOUND_CHANNEL_REST_NOTE;
            }
            if (pManager->flags & 4) {
                pElement->active_flag |= 4;
            }
            pElement->status_flags = 0x170;
            pElement->rampFlags = 0;
            pElement->soundId = pSeq->elementSoundId;
            pElement->requestFlags = SOUND_REQUEST_SEQUENCE;
            pElement->elementIndex = i;
            ip = (u32)pSeq + *pScriptOffset;
            pElement->savedScriptIP = NULL;
            pElement->unk_0x1C = 0;
            pElement->loopCount = 0;
            pElement->unk_0x22 = 0;
            pElement->fermataDuration = 0;
            pElement->durationBias = 0;
            pElement->detune = 0;
            pElement->currentNote = 0;
            pElement->octave = 5 * NUM_NOTES_PER_OCTAVE;
            pElement->gateRatio = SOUND_GATE_RATIO_FULL - 1;
            pElement->loopIndex = 0xFFFF;
            pElement->volume = SOUND_ELEMENT_VOLUME_DEFAULT;
            pElement->elementVolume = SOUND_ELEMENT_VOLUME_FULL;
            pElement->pan = SOUND_PAN_CENTER;
            pElement->slideFrames = 0;
            pElement->noteOffset = 0;
            pElement->volumeOffset = 0;
            pElement->panOffset = 0;
            pElement->voice_data.unkC = 0;
            pElement->voice_data.unkE = 0;
            pElement->activeEnvelopeMask = 0;
            pElement->scriptStartIP = ip;
            pElement->pScriptIP = ip;

            for (j = NUM_VOICE_ENVELOPES - 1; j >= 0; j--) {
                pElement->envelopes[j].flags = 0;
            }

            pElement->sndId = pManager->sndId;
            pElement->pWds = (u32)pWds;
            if (pWds != NULL) {
                SoundApplyToneToElement(0, pElement);
            }
            pElement->voice_number = voice;
            pElement->voice_data.modeFlags = 0;
            pElement->voice_data.priority = SOUND_VOICE_PRIORITY_SEQUENCE;
            SoundAssignVoiceToChannelAndStop(&pElement->voice_data, voice);
        } else {
            pElement->active_flag = 0;
        }

        pScriptOffset++;
        pElement++;
        i++;
        voice++;
    } while (--count != 0);

    pManager->activeElementMask = aliveBits;
}

void SoundStartEffectElements(s16 element, s32 soundId, u16 volume, s16 pan) {
    SoundFile* pSoundFile = g_SoundSedsLinkedList;
    AudioManager* pManager = g_SoundEffectAudioManager;
    AudioElement* pElement;
    SoundWDSEntry* pWds;
    u16* pScriptOffset;
    u8 elementFlags;
    s16 sedId = soundId >> 16;
    u32 value;
    s32 count;
    s32 i;
    u8* pVolumes;

    while (pSoundFile->sedId != sedId) {
        pSoundFile = pSoundFile->pNext;
        if (pSoundFile == NULL) {
            return;
        }
    }

    pWds = SoundFindWdsEntry(pSoundFile->sndId);
    if (pWds == NULL) {
        pWds = g_SoundWdsLinkedList;
    }

    pVolumes = (u8*)pSoundFile + pSoundFile->volumeTableOffset;
    volume = ((s16)volume * pVolumes[soundId & 0xFFFF]) >> 7;
    if (volume > SOUND_VOLUME_MAX) {
        volume = SOUND_VOLUME_MAX;
    }

    elementFlags = element >> 8;
    pScriptOffset = &pSoundFile->scriptOffsets[(soundId & 0xFFFF) * 2];
    pElement = &pManager->elements[element & 0xFF];
    count = g_SoundEffectElementPairCount;

    DisableEvent(g_SoundTimerEvent);

    do {
        pElement->soundId = soundId;
        pElement->startTick = g_SoundTimerTickCounter;
        pElement->requestFlags = elementFlags;

        if (*pScriptOffset != 0) {
            pManager->activeElementMask |= 1 << (u8)pElement->elementIndex;
            pElement->active_flag = SOUND_CHANNEL_ACTIVE | SOUND_CHANNEL_FIXED_VOLUME | SOUND_CHANNEL_REST_NOTE;
            if (pSoundFile->flags & 0x1) {
                pElement->active_flag = SOUND_CHANNEL_ACTIVE | SOUND_CHANNEL_NO_REVERB | SOUND_CHANNEL_FIXED_VOLUME |
                    SOUND_CHANNEL_REST_NOTE;
            }

            pElement->status_flags = 0x170;
            pElement->rampFlags = 0;
            value = (u32)pSoundFile + *pScriptOffset;
            pElement->octave = 5 * NUM_NOTES_PER_OCTAVE;
            pElement->gateRatio = SOUND_GATE_RATIO_FULL - 1;
            pElement->loopIndex = 0xFFFF;
            pElement->savedScriptIP = NULL;
            pElement->unk_0x1C = 0;
            pElement->loopCount = 0;
            pElement->unk_0x22 = 0;
            pElement->fermataDuration = 0;
            pElement->durationBias = 0;
            pElement->detune = 0;
            pElement->currentNote = 0;
            pElement->volume = volume;
            pElement->elementVolume = SOUND_ELEMENT_VOLUME_FULL;
            pElement->pan = pan;
            pElement->slideFrames = 0;
            pElement->noteOffset = 0;
            pElement->volumeOffset = 0;
            pElement->panOffset = 0;
            pElement->voice_data.unkC = 0;
            pElement->voice_data.unkE = 0;
            pElement->activeEnvelopeMask = 0;
            pElement->scriptStartIP = value;
            pElement->pScriptIP = value;

            for (i = NUM_VOICE_ENVELOPES - 1; i >= 0; i--) {
                pElement->envelopes[i].flags = 0;
            }

            pElement->sndId = pSoundFile->sndId;
            pElement->pWds = (u32)pWds;
            if (pWds != NULL) {
                SoundApplyToneToElement(0, pElement);
            }
            pElement->voice_data.modeFlags = 0;
            pElement->voice_data.priority = SOUND_VOICE_PRIORITY_EFFECT;
            SoundAssignVoiceToChannelAndStop(&pElement->voice_data, pElement->voice_number);
        } else {
            pManager->activeElementMask &= ~(1 << (u8)pElement->elementIndex);
            pElement->active_flag = 0;
            SoundReleaseVoiceFromChannel(&pElement->voice_data, pElement->voice_number);
        }

        pScriptOffset++;
        pElement++;
    } while (--count != 0);

    pManager->flags |= SOUND_MANAGER_FLAG_PLAYING;
    EnableEvent(g_SoundTimerEvent);
}
void SoundFreeAudioManagerBackups(AudioManager* pManager) {
    AudioManager* pEntry = pManager->pBackup;

    if (pEntry != NULL) {
        pManager->pBackup = NULL;
        do {
            pManager = pEntry->pBackup;
            SoundHeapFree(pEntry);
            pEntry = pManager;
        } while (pManager != NULL);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundCopyAudioManagerData(AudioManager* pDest, AudioManager* pSrc) {
    AudioManager* savedNext;
    AudioManager* savedUnk;

    savedNext = pDest->next;
    savedUnk = pDest->pBackup;
    SoundHeapSetBlockMemory(pDest, pSrc, SoundCalculateAudioManagerSize(pDest->elementCount));
    pDest->next = savedNext;
    pDest->pBackup = savedUnk;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundAddAudioManagerToList(AudioManager* manager)
{
    AudioManager* pHead;

    DisableEvent(g_SoundTimerEvent);
    pHead = manager;
    manager->next = g_SoundAudioManagerListHead;
    g_SoundAudioManagerListHead = pHead;
    EnableEvent(g_SoundTimerEvent);
}

//----------------------------------------------------------------------------------------------------------------------
s32 SoundRemoveAudioManagerFromList(AudioManager* manager) {
    AudioManager* current = g_SoundAudioManagerListHead;
    AudioManager* previous = NULL;

    // Search for target AudioManager in linked list
    while (current != NULL) {
        if (current == manager) {
            break;
        }
        previous = current;
        current = current->next;
    }

    // If not found, return error
    if (current == NULL) {
        SoundHandleError(SOUND_ERR_MANAGER_NOT_IN_LIST);
        return -1;
    }

    // Handle cleanup if needed (playing flag set)
    if (manager->flags & SOUND_MANAGER_FLAG_PLAYING) {
        if (manager == NULL) {
            SoundHandleError(SOUND_ERR_INVALID_MANAGER);  // Invalid cleanup state
        } else {
            // Clear cleanup flag and release resources
            manager->flags &= ~SOUND_MANAGER_FLAG_PLAYING;
            SoundReleaseAllVoices(manager);
        }
    }

    // Remove from linked list
    if (previous != NULL) {
        // Removing head node
        previous->next = manager->next;
    } else {
        // Removing middle/end node
        g_SoundAudioManagerListHead = manager->next;
    }

    return 0;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetElementActiveFlags(u16 flags, AudioManager* pManager) {
    AudioElement* pElement = &pManager->elements[0];
    u32 cnt = pManager->elementCount;

    do {
        if (pElement->active_flag) {
            pElement->active_flag |= flags;
        }
        pElement++;
        cnt--;
    } while (cnt);
}

//----------------------------------------------------------------------------------------------------------------------
s32 SoundCalculateAudioManagerSize(s32 elementCount) {
    return (elementCount * sizeof(AudioElement)) + offsetof(AudioManager, elements);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundOnTransferCallback(void) {
    SoundCommandCallback_t pCallback;

    pCallback = (&g_SoundTransferQueue[g_SoundTransferQueueReadIndex])->pCallbackFn;
    g_SoundControlFlags |= SOUND_CTL_FLAG_IRQ_HANDLER;
    if (pCallback) {
        pCallback();
    }
    
    g_SoundControlFlags &= ~SOUND_CTL_FLAG_TRANSFER_BUSY;
    if (g_SoundTransferQueueReadIndex != g_SoundTransferQueueWriteIndex) {
        SoundProcessTransferCommand();
    }
    g_SoundControlFlags &= ~SOUND_CTL_FLAG_IRQ_HANDLER;
}

void SoundQueueSpuWriteCommand(u32 transferAddress, void* pData, u_long dataSize, SoundCommandCallback_t pCallback) {
    SoundQueueTransferCommand(transferAddress, pData, dataSize, pCallback, SOUND_SPU_COMMAND_WRITE);
}

void SoundQueueSpuReadCommand(u32 transferAddress, void* pData, u_long dataSize, SoundCommandCallback_t pCallback) {
    SoundQueueTransferCommand(transferAddress, pData, dataSize, pCallback, SOUND_SPU_COMMAND_READ);
}

// Queue SPU ReadDecodedData SPU_ALL Command
void SoundQueueSpuReadDecodedDataAll(u32 transferAddress, void* pData, u_long dataSize, SoundCommandCallback_t pCallback) {
    SoundQueueTransferCommand(transferAddress, pData, dataSize, pCallback, SOUND_SPU_COMMAND_READ_DECODED_ALL);
}

// Queue SPU ReadDecodedData SPU_CDONLY Command
void SoundQueueSpuReadDecodedDataCdOnly(u32 transferAddress, void* pData, u_long dataSize, SoundCommandCallback_t pCallback) {
    SoundQueueTransferCommand(transferAddress, pData, dataSize, pCallback, SOUND_SPU_COMMAND_READ_DECODED_CDONLY);
}

void SoundQueueTransferCommand(u32 transferAddress, void* pData, u_long dataSize, SoundCommandCallback_t pCallback, unsigned short commandType) {
    SoundTransferCommand* pCmd;
    unsigned short nControlFlags;
    unsigned short nNextIndex;

    nControlFlags = g_SoundControlFlags;
    if (!(nControlFlags & SOUND_CTL_FLAG_IRQ_HANDLER)) {
        while (SoundTransferQueueSync());
        EnterCriticalSection();
    }

    nNextIndex = g_SoundTransferQueueWriteIndex + 1;
    if (nNextIndex >= SOUND_TRANSFER_QUEUE_SIZE) {
        nNextIndex = 0;
    }
    g_SoundTransferQueueWriteIndex = nNextIndex;
    
    // TODO: pCmd = &g_SoundTransferQueue[nNextIndex]; doesn't match, but there should be a cleaner line here
    pCmd = (SoundTransferCommand *)(nNextIndex * sizeof(SoundTransferCommand) + (u32)g_SoundTransferQueue);
    pCmd->commandType = commandType & 0xF;
    pCmd->unk2 = 0;
    pCmd->pSpuData = pData;
    pCmd->pTransferAddress = transferAddress & 0x7FFF8;
    pCmd->dataSize = dataSize;
    pCmd->pCallbackFn = pCallback;
    
    if (!(g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY)) {
        SoundProcessTransferCommand();
    }
    
    if (!(nControlFlags & SOUND_CTL_FLAG_IRQ_HANDLER)) {
        ExitCriticalSection();
    }
}

int SoundTransferQueueSync() {
    unsigned short nWriteIndex = g_SoundTransferQueueWriteIndex;
    if (nWriteIndex < g_SoundTransferQueueReadIndex) {
        nWriteIndex += SOUND_TRANSFER_QUEUE_SIZE;
    }
    return (nWriteIndex - g_SoundTransferQueueReadIndex < SOUND_TRANSFER_QUEUE_PENDING_LIMIT) ^ 1;
}

void SoundNop4(void) {}

// Waits for the transfer queue to finish (arg & 0x10) and returns the mode of the
// command at the read index, or 0 when the queue is idle.
s32 SoundGetPendingSpuCommandType(u32 flags) {
    if (flags & SOUND_CTL_FLAG_TRANSFER_BUSY) {
        // the transfer callback clears the flag
    wait:
        if (g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY) {
            goto wait;
        }
    }

    if (!(g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY)) {
        return 0;
    }

    return (s16)g_SoundTransferQueue[g_SoundTransferQueueReadIndex].commandType;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundProcessTransferCommand(void) {
    SpuTransferCallbackProc pPrevCallback;
    unsigned short nNextIndex;
    SoundTransferCommand* pCmd;

    nNextIndex = g_SoundTransferQueueReadIndex + 1;
    if (nNextIndex >= SOUND_TRANSFER_QUEUE_SIZE) {
        nNextIndex = 0;
    }
    g_SoundTransferQueueReadIndex = nNextIndex;
    
    g_SoundControlFlags |= SOUND_CTL_FLAG_TRANSFER_BUSY;

    // TODO: pCmd = &g_SoundTransferQueue[nNextIndex]; doesn't match, but there should be a cleaner line here
    pCmd = (SoundTransferCommand *)(nNextIndex * sizeof(SoundTransferCommand) + (u32)g_SoundTransferQueue);
    
    pPrevCallback = SpuSetTransferCallback(&SoundOnTransferCallback);
    SpuSetTransferMode(SPU_TRANSFER_BY_DMA);
    SpuSetTransferStartAddr(pCmd->pTransferAddress);
    switch (pCmd->commandType) {
        case 0:
            break;
        case SOUND_SPU_COMMAND_WRITE:
            SpuWrite(pCmd->pSpuData, pCmd->dataSize);
            break;
        case SOUND_SPU_COMMAND_READ:
            SpuRead(pCmd->pSpuData, pCmd->dataSize);
            break;
        case SOUND_SPU_COMMAND_READ_DECODED_ALL:
            g_SoundDecodedReadResult = SpuReadDecodedData(pCmd->pSpuData, SPU_ALL);
            break;
        case SOUND_SPU_COMMAND_READ_DECODED_CDONLY:
            g_SoundDecodedReadResult = SpuReadDecodedData(pCmd->pSpuData, SPU_CDONLY);
            break;
    }
    
    if (pPrevCallback != &SoundOnTransferCallback) {
        SoundHandleError(SOUND_ERR_UNEXPECTED_CALLBACK);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSpuIRQHandler(void) {
    g_SoundControlFlags |= SOUND_CTL_FLAG_IRQ_HANDLER;
    g_SoundSpuIRQCount++;
    if (g_SoundSpuIrqCallbackFn) {
        g_SoundSpuIrqCallbackFn();
    }
    g_SoundControlFlags &= ~SOUND_CTL_FLAG_IRQ_HANDLER;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetSpuIrqCallback(u32 func) {
    g_SoundSpuIrqCallbackFn = (SpuIRQCallbackProc)func;
}

//----------------------------------------------------------------------------------------------------------------------
s32 SoundTimerInterruptHandler(void) {
    AudioManager* pManager;
    s16 volume;
    u16 cdVolume;
    u32 start;
    u32 end;
    AudioElement* pElements;
    u8 count;

    if (g_SoundControlFlags & SOUND_CTL_FLAG_MUTED) {
        return 0;
    }

    start = GetRCnt(RCntCNT2);

    if (g_SoundTimerTickCounter++ & 1) {
        if (g_SoundVolumeController.masterInterpolator.counter != 0) {
            SoundTickInterpolator(&g_SoundVolumeController.masterInterpolator);
            volume = (s16)(g_SoundVolumeController.masterInterpolator.currentValue >> 16);
            g_SoundVolumeController.currentMasterVolume = volume;
            SoundSetVolumeWithPhase(volume, &g_SoundVolumeController.commonAttr.mvol, 0);
            g_SoundVolumeController.commonAttr.mask |= SPU_COMMON_MVOLL | SPU_COMMON_MVOLR;
        }

        if (g_SoundCdVolumeFadeActive != 0) {
            SoundTickInterpolator(&g_SoundVolumeController.cdInterpolator);
            cdVolume = (u16)(g_SoundVolumeController.cdInterpolator.currentValue >> 16);
            g_SoundVolumeController.currentCdVolume = cdVolume;
            g_SoundVolumeController.commonAttr.cd.volume.right = cdVolume;
            g_SoundVolumeController.commonAttr.cd.volume.left = cdVolume;
            g_SoundVolumeController.commonAttr.mask |= SPU_COMMON_CDVOLL | SPU_COMMON_CDVOLR;
        }

        if (g_SoundVolumeController.commonAttr.mask != 0) {
            SpuSetCommonAttr(&g_SoundVolumeController.commonAttr);
            g_SoundVolumeController.commonAttr.mask = 0;
        }
    }

    SoundFlushVoiceRegisters();

    for (pManager = g_SoundAudioManagerListHead; pManager != NULL; pManager = pManager->next) {
        if (pManager->flags >= 0) {
            continue;
        }

        if (pManager->restoreTicks != 0 && (u32)pManager->playTicks >= (u32)pManager->restoreTicks) {
            SoundRestoreAudioManagerBackup(pManager);
        }

        if (pManager->tempoScaleInterpolator.counter != 0) {
            SoundTickInterpolator(&pManager->tempoScaleInterpolator);
            pManager->tickRate = (s16)(pManager->tempo >> 16) * (s16)(pManager->tempoScaleInterpolator.currentValue >> 16);
        }

        if (pManager->volumeInterpolator.counter != 0) {
            SoundTickInterpolator(&pManager->volumeInterpolator);
            SoundSetStatusFlagsOnActiveElements(SOUND_STATUS_VOLUME_CHANGE, pManager);
        }

        if (pManager->noteInterpolator.counter != 0) {
            SoundTickInterpolator(&pManager->noteInterpolator);
            SoundSetStatusFlagsOnActiveElements(SOUND_STATUS_PLAYING_NTOE, pManager);
        }

        if (pManager->panInterpolator.counter != 0) {
            SoundTickInterpolator(&pManager->panInterpolator);
            SoundSetStatusFlagsOnActiveElements(SOUND_STATUS_VOLUME_CHANGE, pManager);
        }

        pManager->timerTicks++;
        pManager->playTime += (s16)(pManager->tempoScaleInterpolator.currentValue >> 16);

        pManager->tickAccumulator -= pManager->tickRate;
        if (pManager->tickAccumulator < 0) {
            do {
                pManager->tickAccumulator += 0x10000;
                if (--pManager->tickCount == 0) {
                    pManager->tickCount = pManager->ticksPerBeat;
                    if ((u16)++pManager->beatCount > (u16)pManager->beatsPerBar) {
                        pManager->beatCount = 1;
                        pManager->barCount++;
                    }
                }

                count = pManager->elementCount;
                if (count != 0) {
                    pElements = pManager->elements;
                    // the count is passed as it is: converting it to the parameter types adds an andi
                    ((void (*)(AudioManager*, AudioElement*, s32))SoundTickTempoAndElementRamps)(pManager, pElements, count);
                    ((void (*)(AudioManager*, void*, s32))SoundStepElementScripts)(pManager, pElements, count);
                }

                if (cdVolume = pManager->activeElementMask != 0) {
                    pManager->playTicks++;
                    if (pManager->volumeInterpolator.currentValue == 0) {
                        SoundStopAudioManager(pManager);
                        pManager->flags |= SOUND_MANAGER_FLAG_NEEDS_ACTIVATION;
                    }

                    if ((u16)pManager->barCount == pManager->seekBar) {
                        pManager->flags &= ~SOUND_MANAGER_FLAG_SEEKING;
                        SoundSetAudioManagerTempoScaleWithFade(pManager, 0, 0);
                        pManager->seekBar = 0;
                    }
                } else {
                    pManager->flags &= ~SOUND_MANAGER_FLAG_PLAYING;
                    break;
                }
            } while (pManager->tickAccumulator < 0);
        }
    }

    for (pManager = g_SoundAudioManagerListHead; pManager != NULL; pManager = pManager->next) {
        if (pManager->flags >= 0) {
            continue;
        }

        count = pManager->elementCount;
        if (count != 0) {
            pElements = pManager->elements;
            SoundStepElementEnvelopes(pManager, pElements, count);
            SoundApplyElementStatusFlags(pManager, pElements, count);
        }
    }

    SoundApplyPendingKeyOff();

    if (g_SoundPendingSpuIrqEnable & 1) {
        g_SoundPendingSpuIrqEnable &= ~1;
        SpuSetIRQ(1);
    }

    end = GetRCnt(RCntCNT2);
    if (end >= start) {
        g_SoundTimerCyclesElapsed = g_SoundTimerCyclesElapsed + (end - start);
        g_SoundTimerTicksTotal++;
    }

    return 0;
}


//----------------------------------------------------------------------------------------------------------------------
void SoundTickInterpolator(AudioInterpolator* interpolator) {
    interpolator->counter--;

    if (interpolator->counter != 0) {
        interpolator->currentValue += interpolator->stepIncrement;
    } else {
        interpolator->currentValue = (s32)(interpolator->targetValue << 16);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundTickTempoAndElementRamps(AudioManager* pManager, AudioElement* pElement, u32 elementCount) {
    u16 activeFlags;
    s16 count = elementCount;
    u16 tickCounter = pManager->tempoFrames;
    u32 fermataTimer;
    s32 fermataTicks;
    s32 restTicks;
    u16 statusFlags;
    u16 elementFlags;

    if (tickCounter != 0) {
        tickCounter--;
        if (tickCounter != 0) {
            pManager->tempo += pManager->tempoStep;
        } else {
            pManager->tempo = pManager->tempoTarget << 16;
        }
        pManager->tickRate = (s16)(pManager->tempo >> 16) * (s16)(pManager->tempoScaleInterpolator.currentValue >> 16);
        pManager->tempoFrames = tickCounter;
    }

    do {
        activeFlags = pElement->active_flag;
        if (activeFlags != 0) {
            fermataTimer = *(u32*)&pElement->fermataDuration;
            fermataTicks = fermataTimer & 0xFFFF;
            restTicks = fermataTimer >> 16;
            statusFlags = pElement->status_flags;

            if (fermataTicks != 0) {
                elementFlags = pElement->rampFlags;

                if (elementFlags & SOUND_RAMP_FLAG_ELEMENT_VOLUME) {
                    statusFlags |= SOUND_STATUS_VOLUME_CHANGE;
                    if (--pElement->elementVolumeFrames == 0) {
                        elementFlags &= ~SOUND_RAMP_FLAG_ELEMENT_VOLUME;
                    }
                    pElement->elementVolume += pElement->elementVolumeStep;
                }
                if (elementFlags & SOUND_RAMP_FLAG_NOTE) {
                    statusFlags |= SOUND_STATUS_PLAYING_NTOE;
                    if (!(elementFlags & SOUND_RAMP_FLAG_NOTE_ENDLESS)) {
                        if (--pElement->noteFrames == 0) {
                            elementFlags &= ~SOUND_RAMP_FLAG_NOTE;
                        }
                    }
                    pElement->note += pElement->noteStep;
                }
                if (elementFlags & SOUND_RAMP_FLAG_PAN) {
                    if (--pElement->panFrames == 0) {
                        pElement->pan = pElement->panTarget;
                        elementFlags &= ~SOUND_RAMP_FLAG_PAN;
                    } else {
                        pElement->pan += pElement->panStep;
                    }
                    statusFlags |= SOUND_STATUS_VOLUME_CHANGE;
                }
                if (elementFlags & SOUND_RAMP_FLAG_VOLUME) {
                    if (--pElement->volumeFrames == 0) {
                        pElement->volume = pElement->volumeTarget;
                        elementFlags &= ~SOUND_RAMP_FLAG_VOLUME;
                    } else {
                        pElement->volume += pElement->volumeStep;
                    }
                    statusFlags |= SOUND_STATUS_VOLUME_CHANGE;
                }
                pElement->rampFlags = elementFlags;
                fermataTicks--;
                restTicks--;
                if (fermataTicks == 1) {
                    if (activeFlags & SOUND_CHANNEL_NOTE_FOLLOWS) {
                        pElement->voice_data.releaseRate = SOUND_QUICK_RELEASE_RATE;
                        pElement->voice_data.flags |= SOUND_VOICE_FLAG_RELEASE;
                    }
                }
                if (restTicks == 0) {
                    pElement->active_flag |= SOUND_CHANNEL_REST_NOTE;
                    statusFlags |= SOUND_STATUS_REST_NOTE;
                }
                *(u32*)&pElement->fermataDuration = fermataTicks + (restTicks << 16);
            }
            pElement->status_flags = statusFlags;
        }
        pElement++;
    } while (--count != 0);
}

// Per-element note step, run from the timer interrupt: reads the script of each element whose note
// has ended, then sets up the next note's length, gate, slide and envelopes. Its call in
// SoundTimerInterruptHandler passes an int count: converting to s16 adds an andi there.
void SoundStepElementScripts(AudioManager* pManager, void* pElements, s16 count) {
    AudioElement* pElement;
    u8* pScript;
    AudioLoop* pLoop;
    AudioEnvelope* pEnvelope;
    u16 activeFlags;
    s32 noteStarted;
    s16 cmd;
    s32 note;
    u16 envelopeFlags;
    s32 delta;
    s16 length;
    u16 gateTicks;
    s32 i;

    pElement = pElements;
    do {
        if (pElement->active_flag != 0) {
            if (pElement->fermataDuration == 0) {
                noteStarted = 0;
                activeFlags = pElement->active_flag;
                pScript = (u8*)pElement->pScriptIP;
                pElement->active_flag = activeFlags & ~(SOUND_CHANNEL_HOLD_NOTE | SOUND_CHANNEL_NTOE | SOUND_CHANNEL_REST_NOTE);

                do {
                    cmd = *pScript++;
                    if (cmd < SOUND_SCRIPT_COMMAND_FIRST) {
                        if (!(pElement->active_flag & SOUND_CHANNEL_FIXED_VOLUME)) {
                            pElement->volume = cmd << 8;
                        }
                        pElement->status_flags |= SOUND_STATUS_VOLUME_CHANGE;

                        length = *pScript++;
                        note = pElement->nextNote = *(u8*)&pElement->octave + g_SoundNoteTypePitchOffsets[length];

                        length = g_SoundNoteDefaultDurations[length];
                        if (length == 0) {
                            length = *pScript++;
                        }

                        pElement->fermataDuration = length;
                        pElement->voice_data.releaseRate = pElement->releaseRate;
                        pElement->voice_data.flags |= SOUND_VOICE_FLAG_RELEASE;

                        if (pElement->active_flag & SOUND_CHANNEL_PERCUSSION_ACTIVE) {
                            SoundSetElementPercussionTone(pManager, pElement, note);
                        } else {
                            pElement->note = ((note << 8) + pElement->detune + pElement->toneTune) << 16;
                        }

                        pElement->status_flags |= SOUND_STATUS_PLAYING_NTOE;
                        pElement->active_flag |= SOUND_CHANNEL_NOTE_ACTIVE | SOUND_CHANNEL_HOLD_NOTE;
                        if (activeFlags & SOUND_CHANNEL_REST_NOTE) {
                            pElement->status_flags |= SOUND_STATUS_KEY_ON;
                        }
                        noteStarted = 1;

                        if (pElement->active_flag & SOUND_CHANNEL_CHANGE_INSTRUMENT) {
                            pElement->active_flag &= ~SOUND_CHANNEL_CHANGE_INSTRUMENT;
                            pElement->voice_data.flags = SOUND_VOICE_FLAG_EVERYTHING;
                            pElement->status_flags |= SOUND_STATUS_VOLUME_CHANGE | SOUND_STATUS_PLAYING_NTOE;
                        }
                    } else {
                        pScript = g_SoundScriptHandlers[(s16)(cmd - SOUND_SCRIPT_COMMAND_FIRST)](pScript, pManager, pElement);
                        if (pElement->active_flag == 0) {
                            pManager->activeElementMask &= ~(1 << *(u8*)&pElement->elementIndex);
                            break;
                        }
                    }
                } while (!(pElement->active_flag & (SOUND_CHANNEL_HOLD_NOTE | SOUND_CHANNEL_REST_NOTE)));

                pElement->pScriptIP = (u32)pScript;

                if (pElement->active_flag == 0) {
                    pElement++;
                    continue;
                }

                if (pElement->active_flag & SOUND_CHANNEL_TIE_ALL) {
                    pElement->active_flag |= SOUND_CHANNEL_NTOE;
                }

                pLoop = &pElement->loops[pElement->loopIndex];
                while ((cmd = *pScript) >= SOUND_SCRIPT_COMMAND_FIRST) {
                    if (cmd == SOUND_SCRIPT_CMD_REPEAT_OR_END) {
                        pScript = pElement->savedScriptIP;
                        if (pScript != NULL) {
                            continue;
                        }
                        break;
                    } else if (cmd == SOUND_SCRIPT_CMD_REST) {
                        pElement->active_flag &= ~SOUND_CHANNEL_NTOE;
                        break;
                    } else if (cmd == SOUND_SCRIPT_CMD_FERMATA) {
                        pElement->active_flag |= SOUND_CHANNEL_NTOE;
                        break;
                    } else if (cmd >= SOUND_SCRIPT_CMD_TIE_ALL_ON && cmd <= SOUND_SCRIPT_CMD_TIE_ALL_OFF) {
                        pElement->active_flag &= ~SOUND_CHANNEL_NTOE;
                        break;
                    } else if (cmd == SOUND_SCRIPT_CMD_LOOP_END && pLoop->count != 0) {
                        pScript = pLoop->start;
                    } else {
                        if (cmd == SOUND_SCRIPT_CMD_LOOP_END) {
                            pLoop--;
                        }
                        if (cmd == SOUND_SCRIPT_CMD_LOOP_EXIT && pLoop->count == 0) {
                            pScript = pLoop->end;
                            pLoop--;
                        } else {
                            pScript += g_SoundScriptCommandLengths[(s16)(cmd - SOUND_SCRIPT_COMMAND_FIRST)];
                        }
                    }
                }
                if (cmd < SOUND_SCRIPT_COMMAND_FIRST) {
                    pElement->active_flag |= SOUND_CHANNEL_NOTE_FOLLOWS;
                } else {
                    pElement->active_flag &= ~SOUND_CHANNEL_NOTE_FOLLOWS;
                }
                length = pElement->fermataDuration + pElement->durationBias;
                if (length <= 0) {
                    pElement->durationBias += pElement->fermataDuration;
                    length += pElement->fermataDuration;
                }

                if (pElement->active_flag & (SOUND_CHANNEL_NTOE | SOUND_CHANNEL_REST_NOTE)) {
                    gateTicks = SOUND_GATE_TICKS_NONE;
                } else {
                    switch (pElement->gateRatio) {
                        case SOUND_GATE_RATIO_FULL:
                            gateTicks = length;
                            break;
                        case SOUND_GATE_RATIO_FULL - 1:
                            gateTicks = length - 1;
                            goto check;
                        default:
                            gateTicks = (u32)((s16)length * pElement->gateRatio) >> 4;
                        check:
                            if ((u16)gateTicks == 0) {
                                gateTicks = 1;
                            }
                            break;
                    }
                }

                *(u32*)&pElement->fermataDuration = (s16)length + (gateTicks << 16);

                if (noteStarted != 0) {
                    if (pElement->rampFlags & SOUND_RAMP_FLAG_SLIDE) {
                        delta = (pElement->nextNote - pElement->currentNote) << 24;
                        if (delta != 0) {
                            pElement->noteFrames = pElement->slideFrames;
                            pElement->rampFlags |= SOUND_RAMP_FLAG_NOTE;
                            pElement->note = ((pElement->currentNote << 8) + pElement->detune + pElement->toneTune) << 16;
                            pElement->noteStep = delta / pElement->slideFrames;
                        }
                    }

                    pElement->currentNote = pElement->nextNote;

                    if (pElement->rampFlags & SOUND_RAMP_FLAG_QUEUED) {
                        pElement->elementVolumeFrames = pElement->ramp.counter;
                        pElement->elementVolumeStep = pElement->ramp.step;
                        pElement->elementVolume = pElement->ramp.target << 16;
                        pElement->rampFlags |= SOUND_RAMP_FLAG_ELEMENT_VOLUME;
                    }

                    pEnvelope = pElement->envelopes;
                    for (i = NUM_VOICE_ENVELOPES; i != 0; i--) {
                        envelopeFlags = pEnvelope->flags;
                        if ((envelopeFlags & (SOUND_ENVELOPE_FLAG_ENABLED | SOUND_ENVELOPE_FLAG_RESTART_ON_NOTE)) == (SOUND_ENVELOPE_FLAG_ENABLED | SOUND_ENVELOPE_FLAG_RESTART_ON_NOTE)) {
                            pEnvelope->value = 0;
                            pEnvelope->count = 1;
                            pEnvelope->delayCount = pEnvelope->delayReload;
                            pEnvelope->rampLevel = pEnvelope->rampStep;
                            pElement->status_flags |= SOUND_STATUS_VOLUME_CHANGE;
                            pEnvelope->flags = envelopeFlags & ~(SOUND_ENVELOPE_FLAG_HALF_RATE | SOUND_ENVELOPE_FLAG_DESCENDING);
                        }
                        pEnvelope++;
                    }
                }

            }
        }

        pElement++;
    } while (--count != 0);
}
void SoundSetElementPercussionTone(AudioManager* pAudioManager, AudioElement* pElement, u8 percussionIndex) {
    SoundPercussionTone* pTone;
    s32 note;
    u16 statusFlags;

    pTone = &((SoundPercussionTone*)pAudioManager->pPercussionData)[percussionIndex];

    SoundApplyToneToElement(pTone->tone, pElement);

    note = (pTone->tune << 8) + pElement->detune + pElement->toneTune;
    pElement->note = note << 16;
    statusFlags = pElement->status_flags;
    pElement->pan = pTone->pan << 8;
    pElement->status_flags = statusFlags | SOUND_STATUS_VOLUME_CHANGE;
}

u8* SoundScriptDefaultHandler(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    return pScript;
}

// Rest note handler?
u8* SoundScriptRestNote(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->fermataDuration = *pScript;
    pAudioElements->active_flag |= SOUND_CHANNEL_REST_NOTE;
    pAudioElements->status_flags |= SOUND_STATUS_REST_NOTE;
    return pScript + 1;
}

// Fermata / Hold note
u8* SoundScriptFermata(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 fermataDuration = *pScript;
    pAudioElements->active_flag |= SOUND_CHANNEL_HOLD_NOTE;
    pAudioElements->fermataDuration = fermataDuration;
    return pScript + 1;
}

u8* SoundScriptNop3(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    return pScript;
}

u8* SoundScriptConditionalSaveIP(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 value = *pScript++;

    if (value == pAudioManager->scriptCondition) {
        pAudioElements->savedScriptIP = pScript;
        pAudioElements->savedOctave = pAudioElements->octave;
    }

    return pScript;
}

u8* SoundScriptDefaultSkip3(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    return pScript + 3;
}

u8* SoundScriptNop4(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    return pScript;
}

u8* SoundScriptRepeatOrEnd(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8* pSavedScript = pAudioElements->savedScriptIP;

    if (pSavedScript) {
        pScript = pSavedScript;
        pAudioElements->loopCount++;
        pAudioElements->octave = pAudioElements->savedOctave;
    } else {
        pAudioElements->status_flags &= ~(SOUND_STATUS_KEY_ON | SOUND_STATUS_REST_NOTE);
        SoundReleaseVoiceFromChannel(&pAudioElements->voice_data, pAudioElements->voice_number);
        pAudioElements->active_flag = 0;
    }

    return pScript;
}

u8* SoundScriptSaveOctaveAndIP(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->savedScriptIP = pScript;
    pAudioElements->savedOctave = pAudioElements->octave;
    return pScript;
}

u8* SoundScriptSetOctave(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->octave = *pScript * NUM_NOTES_PER_OCTAVE;
    return pScript + 1;
}

u8* SoundScriptRaiseOctave(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->octave += NUM_NOTES_PER_OCTAVE;
    return pScript;
}

u8* SoundScriptLowerOctave(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->octave -= NUM_NOTES_PER_OCTAVE;
    return pScript;
}

// Time signature handler?
u8* SoundScriptSetTimeSignature(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 divisor = pScript[1];
    u16 step = SOUND_TICKS_PER_WHOLE_NOTE / divisor;
    u16 value = *pScript;

    pAudioManager->ticksPerBeat = step;
    pAudioManager->beatDivisor = divisor;
    pAudioManager->beatsPerBar = value;
    pAudioManager->unk_0x3e = value;
    pAudioManager->tickCount = pAudioManager->ticksPerBeat;
    return pScript + 2;
}

u8* SoundScriptSetBarAndBeat(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioManager->barCount = pScript[0];
    pAudioManager->beatCount = pScript[1];
    pAudioManager->tickCount = pAudioManager->ticksPerBeat;
    return pScript + 2;
}

u8* SoundScriptSetManagerUnk1a(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioManager->unk_0x1a = *pScript;
    return pScript + 1;
}

u8* SoundScriptAddManagerUnk1a(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioManager->unk_0x1a += *pScript;
    return pScript + 1;
}

// Loop start handler?
u8* SoundScriptLoopStart(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    AudioLoop* pLoop;

    pAudioElements->loopIndex++;
    pLoop = &pAudioElements->loops[pAudioElements->loopIndex];
    pLoop->count = *pScript++ - 1;
    pLoop->start = pScript;
    pLoop->savedOctave = pAudioElements->octave;
    return pScript;
}

// Loop end handler?
u8* SoundScriptLoopEnd(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    AudioLoop* pLoop = &pAudioElements->loops[pAudioElements->loopIndex];
    u8* pResult = pScript;

    if (--pLoop->count != 0xFF) {
        pLoop->end = pScript;
        pLoop->endOctave = pAudioElements->octave;
        pResult = pLoop->start;
        pAudioElements->octave = pLoop->savedOctave;
    } else {
        pAudioElements->loopIndex--;
    }

    return pResult;
}

u8* SoundScriptLoopExitIfDone(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    AudioLoop* pLoop = &pAudioElements->loops[pAudioElements->loopIndex];

    if (pLoop->count == 0) {
        pScript = pLoop->end;
        pAudioElements->octave = pLoop->endOctave;
        pAudioElements->loopIndex--;
    }

    return pScript;
}

u8* SoundScriptSendCommandByIdWithLevels(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    // the callee shifts both up by 8, i.e. SOUND_MANAGER_SEEK_TEMPO_SCALE and SOUND_PAN_CENTER
    SoundPlaySoundEffectOnFreePairWithLevels(pScript[0] | (pScript[1] << 8), SOUND_MANAGER_SEEK_TEMPO_SCALE >> 8, SOUND_PAN_CENTER >> 8);
    return pScript + 3;
}

u8* SoundScriptStopElementsById(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    SoundStopElementsById(pScript[0] | (pScript[1] << 8));
    return pScript + 2;
}

u8* SoundScriptJumpToInstrumentScript(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    SoundFile* pSoundFile = g_SoundSedsLinkedList;
    s16 sedId = pAudioElements->soundId >> 16;
    s16 instrument = pScript[0] | (pScript[1] << 8);
    u8 channel = pScript[2];

    if (sedId != 0) {
        while (pSoundFile->sedId != sedId) {
            pSoundFile = pSoundFile->pNext;
            if (pSoundFile == NULL) {
                return pScript;
            }
        }
    }

    // scriptOffsets holds byte offsets from the start of the file image, so the target is base + offset
    pScript = (u8*)pSoundFile + pSoundFile->scriptOffsets[instrument * 2 + channel];
    return pScript + 3;
}

// Set tempo handler?
u8* SoundScriptSetTempo(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 value = *pScript++;

    pAudioManager->tempo = value << 16;
    pAudioManager->tickRate = (value & 0xFF) * (s16)(pAudioManager->tempoScaleInterpolator.currentValue >> 16);
    return pScript;
}

u8* SoundScriptAddTempo(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 pad[2]; // unused: reproduces the original's 0x8-byte frame
    s8 value = *pScript;

    pAudioManager->tempo += value << 16;
    pAudioManager->tickRate = 0;
    return pScript + 1;
}
/*
Attempt (67.27%): the original has an unused 0x8-byte stack frame
(`addiu sp,sp,-0x8` ... `addiu sp,sp,0x8`) and computes the return value before the
epilogue, so its source had something that forces a frame this form does not.
u8* SoundScriptAddTempo(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s8 value = *pScript;

    pAudioManager->tempo += value << 16;
    pAudioManager->tickRate = 0;
    return pScript + 1;
}
*/

u8* SoundScriptRampTempo(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s16 unk0 = pScript[0];
    u8 unk1 = pScript[1];
    s32 delta;

    pAudioManager->tempoTarget = unk1;
    delta = (unk1 << 16) - pAudioManager->tempo;
    if (unk0 != 0 && delta != 0) {
        pAudioManager->tempoFrames = unk0;
        pAudioManager->tempoStep = delta / unk0;
    }
    return pScript + 2;
}

u8* SoundScriptSetVolume(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioManager->volumeInterpolator.currentValue = *pScript++ << 24;
    SoundSetStatusFlagsOnActiveElements(SOUND_STATUS_VOLUME_CHANGE, pAudioManager);
    return pScript;
}

u8* SoundScriptRampVolume(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 step = pScript[0];
    u8 target = pScript[1];
    u16 counter = step << 5;
    s32 delta = (target << 24) - pAudioManager->volumeInterpolator.currentValue;

    if ((step << 5) != 0 && delta != 0) {
        pAudioManager->volumeInterpolator.counter = counter;
        pAudioManager->volumeInterpolator.targetValue = target << 8;
        pAudioManager->volumeInterpolator.stepIncrement = delta / (step << 5);
    }
    return pScript + 2;
}

u8* SoundScriptSetGateRatio(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->gateRatio = *pScript;
    return pScript + 1;
}

u8* SoundScriptSetVoice(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 note;

    note = *pScript++;

    if (note < NUM_VOICES + 1) {
        SoundReleaseVoiceFromChannel(&pAudioElements->voice_data, pAudioElements->voice_number);
        SoundAssignVoiceToChannelAndStop(&pAudioElements->voice_data, pAudioElements->voice_number = note);
    }

    return pScript;
}

u8* SoundScriptSetTone(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    SoundApplyToneToElement(*pScript++, pAudioElements);
    return pScript;
}

u8* SoundScriptAddDurationBias(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 value = *pScript++;

    if (value) {
        pAudioElements->durationBias += value;
    } else {
        pAudioElements->durationBias = 0;
    }

    return pScript;
}

// Percussion On handler?
u8* SoundScriptPercussionOn(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    if (pAudioManager->pPercussionData) {
        pAudioElements->active_flag |= SOUND_CHANNEL_PERCUSSION_ACTIVE;
    }

    return pScript;
}

u8* SoundScriptPercussionOff(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->active_flag &= ~SOUND_CHANNEL_PERCUSSION_ACTIVE;
    return pScript;
}

u8* SoundScriptSetActiveFlag800(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->active_flag |= SOUND_CHANNEL_TIE_ALL;
    return pScript;
}

u8* SoundScriptClearActiveFlag800(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->active_flag &= ~SOUND_CHANNEL_TIE_ALL;
    return pScript;
}

u8* SoundScriptSetVoiceFlags1000AndMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    if (pAudioElements->voice_number & 0x1) {
        pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_PITCH_MOD;
        pAudioElements->voice_data.modeFlags |= SOUND_VOICE_MODE_PITCH_MODULATION;
    }

    return pScript;
}

u8* SoundScriptSetVoiceFlags1000ClearMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    if (pAudioElements->voice_number & 0x1) {
        pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_PITCH_MOD;
        pAudioElements->voice_data.modeFlags &= ~SOUND_VOICE_MODE_PITCH_MODULATION;
    }

    return pScript;
}

u8* SoundScriptSetNoiseClock(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioManager->noiseClock = *pScript++;
    SpuSetNoiseClock(pAudioManager->noiseClock);
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_NOISE;
    pAudioElements->voice_data.modeFlags |= SOUND_VOICE_MODE_NOISE;
    return pScript;
}

u8* SoundScriptAddNoiseClock(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioManager->noiseClock = (pAudioManager->noiseClock + *pScript++) & 0x3F;
    SpuSetNoiseClock(pAudioManager->noiseClock);
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_NOISE;
    pAudioElements->voice_data.modeFlags |= SOUND_VOICE_MODE_NOISE;
    return pScript;
}

u8* SoundScriptSetVoiceFlags2000AndMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_NOISE;
    pAudioElements->voice_data.modeFlags |= SOUND_VOICE_MODE_NOISE;
    return pScript;
}

u8* SoundScriptSetVoiceFlags2000ClearMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_NOISE;
    pAudioElements->voice_data.modeFlags &= ~SOUND_VOICE_MODE_NOISE;
    return pScript;
}

u8* SoundScriptSetReverb(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s16 depth;
    s32 delay;
    s32 feedback;

    depth = pScript[0] << 8;
    pAudioManager->reverbDepth = depth;
    delay = (s8)pScript[1];
    pAudioManager->reverbDelay = delay;
    feedback = (s8)pScript[2];
    pAudioManager->reverbFeedback = feedback;
    SoundSetReverbModeWithAllocation(SPU_REV_MODE_CHECK, depth, delay, feedback);
    return pScript + 3;
}

u8* SoundScriptSetVoiceFlags4000AndMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    if ((pAudioManager->flags & (SOUND_MANAGER_FLAG_SOUND_EFFECT | 0x4)) && (!(g_SoundControlFlags & SOUND_CTL_FLAG_EFFECT_REVERB) || (pAudioElements->active_flag & SOUND_CHANNEL_NO_REVERB))) {
        return pScript;
    }
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_REVERB;
    pAudioElements->voice_data.modeFlags |= SOUND_VOICE_MODE_REVERB;
    return pScript;
}

u8* SoundScriptSetVoiceFlags4000ClearMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_REVERB;
    pAudioElements->voice_data.modeFlags &= ~SOUND_VOICE_MODE_REVERB;
    return pScript;
}

u8* SoundScriptSkip3(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    return pScript + 3;
}

u8* SoundScriptNop(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    return pScript;
}

u8* SoundScriptNop2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    return pScript;
}

// ADSR / Envelope Reset Handler?
u8* SoundScriptCallE5BC(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    SoundApplyToneToElement(pAudioElements->toneIndex, pAudioElements);
    return pScript;
}

u8* SoundScriptSetAdsrModes(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->voice_data.attackMode = pScript[0];
    pAudioElements->voice_data.sustainMode = pScript[1];
    pAudioElements->voice_data.releaseMode = pScript[2];
    pAudioElements->voice_data.flags |=
        SOUND_VOICE_FLAG_ATTACK | SOUND_VOICE_FLAG_DECAY | SOUND_VOICE_FLAG_SUSTAIN |
        SOUND_VOICE_FLAG_RELEASE | SOUND_VOICE_FLAG_SUSTAIN_LEVEL;
    return pScript + 3;
}

u8* SoundScriptSetAttackTime(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 attackTime = *pScript;
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_ATTACK;
    pAudioElements->voice_data.attackRate = attackTime;
    return pScript + 1;
}

u8* SoundScriptSetDecayTime(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 decayTime = *pScript;
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_DECAY;
    pAudioElements->voice_data.adsrDR = decayTime;
    return pScript + 1;
}

u8* SoundScriptSetSustain(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 temp = *pScript;
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_SUSTAIN;
    pAudioElements->voice_data.sustainRate = temp;
    return pScript + 1;
}

u8* SoundScriptSetRelease(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 temp = *pScript;
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_RELEASE;
    pAudioElements->releaseRate = temp;
    pAudioElements->voice_data.releaseRate = temp;
    return pScript + 1;
}

u8* SoundScriptSetSustainLevel(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 temp = *pScript;
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_SUSTAIN_LEVEL;
    pAudioElements->voice_data.adsrSR = temp;
    return pScript + 1;
}

// Set decay and sustain?
u8* SoundScriptSetAdsrDRAndSR(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->voice_data.adsrDR = *pScript;
    pAudioElements->voice_data.adsrSR = *(pScript + 1);
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_DECAY | SOUND_VOICE_FLAG_SUSTAIN_LEVEL;
    return pScript + 2;
}

u8* SoundScriptSetAttackMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 attackMode = *pScript;
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_ATTACK;
    pAudioElements->voice_data.attackMode = attackMode;
    return pScript + 1;
}

u8* SoundScriptSetSustainMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 sustainMode = *pScript;
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_SUSTAIN;
    pAudioElements->voice_data.sustainMode = sustainMode;
    return pScript + 1;
}

u8* SoundScriptSetReleaseMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 releaseMode = *pScript;
    pAudioElements->voice_data.flags |= SOUND_VOICE_FLAG_RELEASE;
    pAudioElements->voice_data.releaseMode = releaseMode;
    return pScript + 1;
}

u8* SoundScriptSetDetune(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s16 temp = (s8)*pScript << 5;
    pAudioElements->detune = temp;
    pAudioElements->status_flags |= SOUND_STATUS_PLAYING_NTOE;
    return pScript + 1;
}

u8* SoundScriptAddDetune(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->detune += (s8)*pScript << 5;
    pAudioElements->status_flags |= SOUND_STATUS_PLAYING_NTOE;
    return pScript + 1;
}

u8* SoundScriptAddDetuneFine(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->detune += (s8)*pScript << 3;
    pAudioElements->status_flags |= SOUND_STATUS_PLAYING_NTOE;
    return pScript + 1;
}

u8* SoundScriptAddDetuneWord(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->detune += pScript[1] + ((s8)pScript[0] << 8);
    pAudioElements->status_flags |= SOUND_STATUS_PLAYING_NTOE;
    return pScript + 2;
}

u8* SoundScriptStartNoteRamp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u16 value = pScript[0];
    s32 delta = (s8)pScript[1] << 24;

    if (value != 0 && delta != 0) {
        pAudioElements->noteFrames = value;
        pAudioElements->rampFlags |= SOUND_RAMP_FLAG_NOTE;
        pAudioElements->noteStep = delta / value;
    } else {
        pAudioElements->rampFlags &= ~SOUND_RAMP_FLAG_NOTE;
    }
    return pScript + 2;
}

u8* SoundScriptToggleUnk04Bit2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->rampFlags ^= SOUND_RAMP_FLAG_NOTE_ENDLESS;
    return pScript;
}

u8* SoundScriptStopNoteRamp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->rampFlags &= ~SOUND_RAMP_FLAG_NOTE;
    return pScript;
}

u8* SoundScriptSetSlideFrames(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 value = *pScript++;

    pAudioElements->slideFrames = value;
    if (value) {
        pAudioElements->rampFlags |= SOUND_RAMP_FLAG_SLIDE;
    } else {
        pAudioElements->rampFlags &= ~SOUND_RAMP_FLAG_SLIDE;
    }

    return pScript;
}

u8* SoundScriptSetTriangleEnvelope0(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 depth = (s8)pScript[1];
    s16 rate = pScript[0];
    s32 delay;

    if (depth != 0) {
        if (rate != 0) {
            // the depth offset squared with its sign kept: the pitch curve
            if (depth < 0) {
                depth = depth * -depth;
            } else {
                depth = depth * depth;
            }
            rate = rate + ((s16)rate * (s16)rate) / 64;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].delta = SoundCalculateEnvelopeDelta(depth << 14, rate, SOUND_ENVELOPE_WAVE_TRIANGLE_HALF_RATE);
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].reload = rate;
            delay = pScript[2] << 2;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].pStepHandler = SoundEnvelopeStepTriangleHalfRate;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].handlerIndex = SOUND_ENVELOPE_WAVE_TRIANGLE_HALF_RATE;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].flags = SOUND_ENVELOPE_FLAG_ENABLED | SOUND_ENVELOPE_FLAG_RESTART_ON_NOTE;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].target = SOUND_ENVELOPE_TARGET_PITCH;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].delayReload = delay;
            pAudioElements->activeEnvelopeMask |= (1 << SOUND_ENVELOPE_TARGET_PITCH);
            SoundResetEnvelope(&pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH]);
        }
    }

    return pScript + 3;
}

u8* SoundScriptSetEnvelope0(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s16 rate = pScript[0];
    s32 depth = (s8)pScript[1];
    u8 mode = pScript[2];
    AudioEnvelope* pEnvelope;
    s32 flags;
    s32 rateMask;
    s32 index;

    if (depth != 0) {
        if (rate != 0) {
            if (depth < 0) {
                depth = depth * -depth;
            } else {
                depth = depth * depth;
            }
            depth <<= 14;
            rate += ((s16)rate * (s16)rate) / 64;
            rateMask = mode & SOUND_ENVELOPE_MODE_NO_RESTART;
            index = mode & SOUND_ENVELOPE_MODE_WAVE_MASK;
            mode = index;
            flags = (rateMask == 0) * SOUND_ENVELOPE_FLAG_RESTART_ON_NOTE;
            pEnvelope = &pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH];
            pEnvelope->delta = SoundCalculateEnvelopeDelta(depth, (s16)rate, index);
            pEnvelope->reload = rate;
            pEnvelope->rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pEnvelope->delayReload = 0;
            pEnvelope->pStepHandler = g_SoundEnvelopeStepHandlers[mode];
            pEnvelope->handlerIndex = mode;
            pEnvelope->target = SOUND_ENVELOPE_TARGET_PITCH;
            pEnvelope->flags = flags + 1;
            pAudioElements->activeEnvelopeMask |= (1 << SOUND_ENVELOPE_TARGET_PITCH);
            SoundResetEnvelope(pEnvelope);
        }
    }

    return pScript + 3;
}

u8* SoundScriptSetEnvelope0Rate(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 divisor = (u8)(*pScript + 1);
    s16 step;

    pScript++;
    if (divisor) {
        divisor *= 4;
        step = SOUND_ENVELOPE_RAMP_SCALE / divisor;
        pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].rampStep = step;
        pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].rampLevel = step;
    }

    return pScript;
}

u8* SoundScriptEnableEnvelope0(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask |= (1 << SOUND_ENVELOPE_TARGET_PITCH);
    pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].flags |= SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

u8* SoundScriptDisableEnvelope0(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask &= ~(1 << SOUND_ENVELOPE_TARGET_PITCH);
    pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PITCH].flags &= ~SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

// Set volume handler / Dynamic?
u8* SoundScriptSetElementVolume(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->elementVolume = *pScript << 24;
    pAudioElements->status_flags |= SOUND_STATUS_VOLUME_CHANGE;
    pAudioElements->rampFlags &= ~(SOUND_RAMP_FLAG_ELEMENT_VOLUME | SOUND_RAMP_FLAG_QUEUED);
    return pScript + 1;
}

// Crescendo?
u8* SoundScriptAddElementVolume(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->elementVolume = (pAudioElements->elementVolume + ((s8)*pScript << 24)) & 0x7FFFFFFF;
    pAudioElements->status_flags |= SOUND_STATUS_VOLUME_CHANGE;
    pAudioElements->rampFlags &= ~(SOUND_RAMP_FLAG_ELEMENT_VOLUME | SOUND_RAMP_FLAG_QUEUED);
    return pScript + 1;
}

u8* SoundScriptSetElementVolumeRamp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u16 frames = *pScript;
    s32 delta = ((s8)pScript[1] << 24) - pAudioElements->elementVolume;

    if (frames && delta) {
        pAudioElements->elementVolumeFrames = frames;
        pAudioElements->rampFlags = (pAudioElements->rampFlags | SOUND_RAMP_FLAG_ELEMENT_VOLUME) & ~SOUND_RAMP_FLAG_QUEUED;
        pAudioElements->elementVolumeStep = delta / frames;
    }

    return pScript + 2;
}

u8* SoundScriptSetElementRamp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 start = pScript[0] << 24;
    s32 target = pScript[2] << 24;
    s16 frames = pScript[1];
    s32 delta = target - start;

    if (delta != 0 && frames != 0) {
        pAudioElements->ramp.step = delta / frames;
        pAudioElements->ramp.target = start >> 16;
        pAudioElements->ramp.counter = frames;
        pAudioElements->rampFlags = (pAudioElements->rampFlags | SOUND_RAMP_FLAG_QUEUED) & ~SOUND_RAMP_FLAG_ELEMENT_VOLUME;
    } else {
        pAudioElements->rampFlags &= ~SOUND_RAMP_FLAG_QUEUED;
    }

    return pScript + 3;
}

u8* SoundScriptSetTriangleEnvelope1(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s8 note = pScript[1];
    s16 velocity = pScript[0];
    s32 delayReload;

    if (note != 0) {
        if (velocity != 0) {
            velocity = velocity + ((s16)velocity * (s16)velocity) / 64;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].delta = SoundCalculateEnvelopeDelta(note << 24, (s16)velocity, SOUND_ENVELOPE_WAVE_TRIANGLE);
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].reload = velocity;
            delayReload = pScript[2] << 2;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].pStepHandler = SoundEnvelopeStepTriangle;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].handlerIndex = SOUND_ENVELOPE_WAVE_TRIANGLE;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].target = SOUND_ENVELOPE_TARGET_VOLUME;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].flags = SOUND_ENVELOPE_FLAG_ENABLED | SOUND_ENVELOPE_FLAG_RESTART_ON_NOTE;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].delayReload = delayReload;
            pAudioElements->activeEnvelopeMask |= (1 << SOUND_ENVELOPE_TARGET_VOLUME);
            SoundResetEnvelope(&pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME]);
        }
    }

    return pScript + 3;
}


u8* SoundScriptSetEnvelope1(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    short rate = pScript[0];
    s32 depth = (s8)pScript[1];
    u8 mode = pScript[2];
    AudioEnvelope* pEnvelope;
    s32 flags;
    s32 rateMask;
    s32 index;

    if (depth != 0) {
        if (rate != 0) {
            depth <<= 24;
            rate += (rate * rate) / 64;
            rateMask = mode & SOUND_ENVELOPE_MODE_NO_RESTART;
            index = mode & SOUND_ENVELOPE_MODE_WAVE_MASK;
            mode = index;
            flags = (rateMask == 0) * SOUND_ENVELOPE_FLAG_RESTART_ON_NOTE;
            pEnvelope = &pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME];
            pEnvelope->delta = SoundCalculateEnvelopeDelta(depth, (s16)rate, index);
            pEnvelope->reload = rate;
            pEnvelope->rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pEnvelope->delayReload = 0;
            pEnvelope->pStepHandler = g_SoundEnvelopeStepHandlers[mode];
            pEnvelope->handlerIndex = mode;
            pEnvelope->target = SOUND_ENVELOPE_TARGET_VOLUME;
            pEnvelope->flags = flags + 1;
            pAudioElements->activeEnvelopeMask |= (1 << SOUND_ENVELOPE_TARGET_VOLUME);
            SoundResetEnvelope(pEnvelope);
        }
    }

    return pScript + 3;
}

u8* SoundScriptSetEnvelope1Rate(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 divisor = (u8)(*pScript + 1);
    s16 step;

    pScript++;
    if (divisor) {
        divisor *= 4;
        step = SOUND_ENVELOPE_RAMP_SCALE / divisor;
        pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].rampStep = step;
        pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].rampLevel = step;
    }

    return pScript;
}

u8* SoundScriptEnableEnvelope1(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask |= (1 << SOUND_ENVELOPE_TARGET_VOLUME);
    pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].flags |= SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

u8* SoundScriptDisableEnvelope1(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask &= ~(1 << SOUND_ENVELOPE_TARGET_VOLUME);
    pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_VOLUME].flags &= ~SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

// Pan / Balance handler?
u8* SoundScriptSetPan(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->pan = *pScript << 8;
    pAudioElements->status_flags |= SOUND_STATUS_VOLUME_CHANGE;
    return pScript + 1;
}

u8* SoundScriptAddElementPan(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->pan += (s8)*pScript << 8;
    pAudioElements->pan &= 0x7FFF;
    pAudioElements->status_flags |= SOUND_STATUS_VOLUME_CHANGE;
    return pScript + 1;
}

u8* SoundScriptStartPanRamp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 volume = pAudioElements->pan;
    s32 target = (s8)pScript[1];
    u16 frames = pScript[0];
    s32 current = (s8)(volume >> 8);
    s32 delta;
    s32 step;
    s32 panDistance;

    panDistance = target - current;
    if (frames) {
        delta = panDistance;
        if (delta != 0) {
            delta <<= 8;
            step = delta / frames;
            pAudioElements->panTarget = delta;
            pAudioElements->panFrames = frames;
            pAudioElements->rampFlags |= SOUND_RAMP_FLAG_PAN;
            pAudioElements->panStep = step;
        }
    }

    return pScript + 2;
}

u8* SoundScriptSetEnvelope2Rate(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 divisor = (u8)(*pScript + 1);
    s16 step;

    pScript++;
    if (divisor) {
        divisor *= 4;
        step = SOUND_ENVELOPE_RAMP_SCALE / divisor;
        pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].rampStep = step;
        pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].rampLevel = step;
    }

    return pScript;
}

u8* SoundScriptSetTriangleEnvelope2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s8 note = pScript[1];
    s16 velocity = pScript[0];
    s32 unk16;

    if (note != 0) {
        if (velocity != 0) {
            velocity = velocity + ((s16)velocity * (s16)velocity) / 64;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].delta = SoundCalculateEnvelopeDelta(note << 24, (s16)velocity, SOUND_ENVELOPE_WAVE_TRIANGLE_HALF_RATE);
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].reload = velocity;
            unk16 = pScript[2] << 2;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].pStepHandler = SoundEnvelopeStepTriangleHalfRate;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].handlerIndex = SOUND_ENVELOPE_WAVE_TRIANGLE_HALF_RATE;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].target = SOUND_ENVELOPE_TARGET_PAN;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].flags = SOUND_ENVELOPE_FLAG_ENABLED | SOUND_ENVELOPE_FLAG_RESTART_ON_NOTE;
            pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].delayReload = unk16;
            pAudioElements->activeEnvelopeMask |= (1 << SOUND_ENVELOPE_TARGET_PAN);
            SoundResetEnvelope(&pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN]);
        }
    }

    return pScript + 3;
}

u8* SoundScriptSetEnvelope2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    short rate = pScript[0];
    s32 depth = (s8)pScript[1];
    u8 mode = pScript[2];
    AudioEnvelope* pEnvelope;
    s32 flags;
    s32 rateMask;
    s32 index;

    if (depth != 0) {
        if (rate != 0) {
            depth <<= 24;
            rate += (rate * rate) / 64;
            rateMask = mode & SOUND_ENVELOPE_MODE_NO_RESTART;
            index = mode & SOUND_ENVELOPE_MODE_WAVE_MASK;
            mode = index;
            flags = (rateMask == 0) * SOUND_ENVELOPE_FLAG_RESTART_ON_NOTE;
            pEnvelope = &pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN];
            pEnvelope->delta = SoundCalculateEnvelopeDelta(depth, (s16)rate, index);
            pEnvelope->reload = rate;
            pEnvelope->rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pEnvelope->delayReload = 0;
            pEnvelope->pStepHandler = g_SoundEnvelopeStepHandlers[mode];
            pEnvelope->handlerIndex = mode;
            pEnvelope->target = SOUND_ENVELOPE_TARGET_PAN;
            pEnvelope->flags = flags + 1;
            pAudioElements->activeEnvelopeMask |= (1 << SOUND_ENVELOPE_TARGET_PAN);
            SoundResetEnvelope(pEnvelope);
        }
    }

    return pScript + 3;
}

u8* SoundScriptEnableEnvelope2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask |= (1 << SOUND_ENVELOPE_TARGET_PAN);
    pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].flags |= SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

u8* SoundScriptDisableEnvelope2(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask &= ~(1 << SOUND_ENVELOPE_TARGET_PAN);
    pAudioElements->envelopes[SOUND_ENVELOPE_TARGET_PAN].flags &= ~SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

u8* SoundScriptSelectEnvelope(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    AudioEnvelope* pEnvelope;
    u8 value;
    u8 last;

    pAudioElements->envelopeIndex = pScript[0];
    pEnvelope = &pAudioElements->envelopes[pAudioElements->envelopeIndex];
    value = pScript[1];
    pEnvelope->handlerIndex = value & SOUND_ENVELOPE_MODE_WAVE_MASK;
    pEnvelope->pStepHandler = g_SoundEnvelopeStepHandlers[pEnvelope->handlerIndex];

    if ((value & SOUND_ENVELOPE_MODE_NO_RESTART) == 0) {
        pEnvelope->flags = SOUND_ENVELOPE_FLAG_RESTART_ON_NOTE;
    } else {
        pEnvelope->flags = 0;
    }

    last = pScript[2];
    pEnvelope->rampStep = SOUND_ENVELOPE_RAMP_SCALE;
    pEnvelope->delayReload = 0;
    pEnvelope->target = last;
    return pScript + 3;
}

// `level` is a u8 copy of the script byte so gcc reloads pScript[0] for the sum (retail's second
// lbu); the divide is its own statement so the mflo lands before that reload.
u8* SoundScriptSetCurrentEnvelopeDelta(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 level = pScript[0];
    s32 square = level * level;
    AudioEnvelope* pEnvelope = &pAudioElements->envelopes[pAudioElements->envelopeIndex];
    s32 quotient = square / 64;
    s16 rate = pScript[0] + quotient;

    pEnvelope->delta = SoundCalculateEnvelopeDelta(((s8)pScript[1] << 24) | (pScript[2] << 16), rate, pEnvelope->handlerIndex);
    pEnvelope->reload = rate;
    return pScript + 3;
}


s32 SoundCalculateEnvelopeDelta(s32 value, s16 divisor, s16 mode) {
    if (value != 0 && divisor != 0) {
        switch (mode) {
            case SOUND_ENVELOPE_WAVE_TRIANGLE:
            case SOUND_ENVELOPE_WAVE_TRIANGLE_HALF_RATE:
                value /= divisor;
                break;
            case SOUND_ENVELOPE_WAVE_SAWTOOTH:
                if (divisor != 1) {
                    value /= divisor - 1;
                }
                break;
        }
    }

    return value;
}

u8* SoundScriptSetCurrentEnvelopeRate(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 divisor = pScript[1] + 1;
    AudioEnvelope* pEnvelope = &pAudioElements->envelopes[pAudioElements->envelopeIndex];
    s16 step;

    if (divisor) {
        s32 scaledDivisor = divisor * 4;

        step = SOUND_ENVELOPE_RAMP_SCALE / scaledDivisor;
        pEnvelope->delayReload = *pScript << 2;
        pEnvelope->rampStep = step;
        pEnvelope->rampLevel = step;
    }

    return pScript + 2;
}

u8* SoundScriptNop5(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    return pScript;
}

u8* SoundScriptRestartEnvelope(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 index = *pScript;
    AudioEnvelope* pEnvelope = &pAudioElements->envelopes[index];

    pScript++;
    SoundResetEnvelope(pEnvelope);
    pEnvelope->flags |= SOUND_ENVELOPE_FLAG_ENABLED;
    pAudioElements->activeEnvelopeMask |= 1 << index;
    return pScript;
}














void SoundResetEnvelope(AudioEnvelope* pEnvelope) {
    pEnvelope->count = 1;
    pEnvelope->value = 0;
    pEnvelope->flags &= ~(SOUND_ENVELOPE_FLAG_HALF_RATE | SOUND_ENVELOPE_FLAG_DESCENDING);
    pEnvelope->delayCount = pEnvelope->delayReload;
    pEnvelope->rampLevel = pEnvelope->rampStep;
}

u8* SoundScriptDisableEnvelope(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 index = *pScript;

    pAudioElements->envelopes[index].flags &= ~SOUND_ENVELOPE_FLAG_ENABLED;
    pAudioElements->activeEnvelopeMask &= ~(1 << index);
    return pScript + 1;
}

u8* SoundScriptSetInstrumentAndTone(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 instrument = *pScript;
    u8 value = pScript[1];
    SoundWDSEntry* pWds;

    pAudioElements->sndId = instrument;
    pWds = SoundFindWdsEntry(instrument);
    if (!pWds) {
        pWds = g_SoundWdsLinkedList;
    }
    pAudioElements->pWds = (u32)pWds;
    SoundApplyToneToElement(value, pAudioElements);
    return pScript + 2;
}

u8* SoundScriptSetExpression(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 value = *pScript++;

    if (value != 0) {
        pAudioManager->tempoScaleInterpolator.currentValue = value << 24;
        pAudioManager->tickRate = (pAudioManager->tempo >> 16) * (value << 8);
    }
    return pScript;
}

u8* SoundScriptSetInstrument(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 instrument = *pScript++;
    SoundWDSEntry* pWds;

    pAudioElements->sndId = instrument;
    pWds = SoundFindWdsEntry(instrument);
    if (!pWds) {
        pWds = g_SoundWdsLinkedList;
    }
    pAudioElements->pWds = (u32)pWds;
    return pScript;
}

u8* SoundScriptReleaseVoiceIfEnvelopeEnded(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    long keyStatus;
    short envx;

    SpuGetVoiceEnvelopeAttr(pAudioElements->voice_number, &keyStatus, &envx);

    if (envx == 0) {
        pAudioElements->status_flags &= ~(SOUND_STATUS_KEY_ON | SOUND_STATUS_REST_NOTE);
        SoundReleaseVoiceFromChannel(&pAudioElements->voice_data, pAudioElements->voice_number);
        pAudioElements->active_flag = 0;
    }

    return pScript;
}

void SoundApplyToneToElement(s16 value, AudioElement* pElement) {
    SoundWDSEntry* pWds;
    SoundWdsTone* pTone;
    u32 offset;
    u32 spuAddress;
    u32 adsr;
    u32 releaseShift;
    u16 flags;
    u16 toneTune;

    pElement->toneIndex = value;
    pWds = (SoundWDSEntry*)pElement->pWds;
    pTone = &pWds->tones[value];
    spuAddress = pWds->spuMemoryAddress;
    adsr = spuAddress; // the address goes through `adsr`: retail reaches it in $v0 and the two ADSR words in $a2
    offset = pTone->sampleOffset * 8;
    pElement->voice_data.startAddress = offset + adsr;
    pElement->voice_data.loopAddress = offset + pTone->loopOffset * 8;

    adsr = pTone->adsrModes;
    pElement->voice_data.attackMode = adsr & 0x7;
    pElement->voice_data.sustainMode = (adsr >> 4) & 0x7;
    pElement->voice_data.releaseMode = (adsr >> 8) & 0x7;

    adsr = pTone->adsr;
    releaseShift = adsr >> 24;
    pElement->voice_data.attackRate = adsr & 0x7F;
    pElement->voice_data.adsrDR = (adsr >> 8) & 0xF;
    pElement->voice_data.sustainRate = (adsr >> 16) & 0x7F;
    pElement->voice_data.adsrSR = (adsr >> 12) & 0xF;

    flags = pElement->active_flag;
    // inner store first: retail writes the element's own releaseRate field before the voice one
    pElement->voice_data.releaseRate = (pElement->releaseRate = releaseShift & 0x1F);
    toneTune = pTone->toneTune;
    pElement->active_flag = flags | SOUND_CHANNEL_CHANGE_INSTRUMENT;
    pElement->toneTune = toneTune;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetStatusFlagsOnActiveElements(u16 flags, AudioManager* manager) {
    AudioElement* pElement;
    u32 cnt;

    pElement = &manager->elements[0];
    cnt = manager->elementCount;

    do {
        if (pElement->active_flag) {
            pElement->status_flags = flags | pElement->status_flags;
        }
        pElement++;
        cnt--;
    } while (cnt);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetFlagsOnActiveVoices(AudioManager* manager, s32 flags) {
    AudioElement* pElement;
    u32 cnt;

    pElement = &manager->elements[0];
    cnt = manager->elementCount;

    do {

        if (pElement->active_flag) {
            // this doesn't feel right, considering SoundVoiceData::flags is a 16-bit flag
            // I know that SoundVoiceData::volume is 16-bits from SoundVoiceData::flags from SoundFlushVoiceRegisters
            // but I get a reg swap if flags is 16 bits
            pElement->voice_data.flags |= (u16)flags;
        }

        pElement++;
        cnt--;
    } while (cnt);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundClearVoiceDataPointers(void) {
    // a byte offset, not an index: an indexed loop makes gcc keep the table base in a register
    s32 offset = sizeof(SoundVoiceData*) * (NUM_VOICES - 1);
    while( offset >= 0 ) {
        *(SoundVoiceData**)((u8*)&g_SoundChannels + offset) = NULL;
        offset -= sizeof(SoundVoiceData*);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundAssignVoiceToChannelAndStop(SoundVoiceData* voiceData, u32 channelIndex) {

    SoundVoiceData* currentVoice;
    SoundVoiceData** pChannel;

    pChannel = &g_SoundChannels[channelIndex];
    if (channelIndex < NUM_VOICES) {
        currentVoice = *pChannel;

        // Mark current voice as needing update
        if (currentVoice == voiceData) {
            g_SoundForcedKeyOffFlags = (1 << channelIndex) | g_SoundForcedKeyOffFlags;
            return;
        }

        // Do not steal a higher priority voices
        if (currentVoice && currentVoice->priority > voiceData->priority) {
            return;
        }

        // Assign voice to channel
        voiceData->flags = SOUND_VOICE_FLAG_EVERYTHING;
        voiceData->assignedVoice = channelIndex;
        g_SoundChannels[channelIndex] = voiceData;

        // Mark for voice processing
        g_SoundForcedKeyOffFlags = (1 << channelIndex) | g_SoundForcedKeyOffFlags;

        // Stop any current key ons for this channel
        g_SoundKeyOnFlags = ~(1 << channelIndex) & g_SoundKeyOnFlags;
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundAssignVoiceToChannel(SoundVoiceData* voiceData, u32 channelIndex) {
    SoundVoiceData* currentVoice;
    SoundVoiceData** channelPtr;

    channelPtr = &g_SoundChannels[channelIndex];
    if (channelIndex < NUM_VOICES) {
        currentVoice = *channelPtr;

        if (currentVoice == voiceData || (currentVoice && currentVoice->priority > voiceData->priority)) {
            return;
        }

        voiceData->assignedVoice = channelIndex;
        *channelPtr = voiceData;
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundReleaseVoiceFromChannel(SoundVoiceData* voiceData, uint channelIndex)
{
    SoundVoiceData** channelPtr;
    uint channelBitMask;

    channelPtr = &g_SoundChannels[channelIndex];
    if (channelIndex < NUM_VOICES) {
        if (*channelPtr == voiceData) {
            *channelPtr = NULL;
            channelBitMask = 1 << channelIndex;
            g_SoundForcedKeyOffFlags = channelBitMask | g_SoundForcedKeyOffFlags;

            // Clear key-on flag to prevent playback
            g_SoundKeyOnFlags = ~channelBitMask & g_SoundKeyOnFlags;
        }
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundAbortVoiceOnChannel(SoundVoiceData* voiceData, u32 channelIndex) {

    if ((channelIndex < NUM_VOICES) && (g_SoundChannels[channelIndex] == voiceData)) {
        g_SoundForcedKeyOffFlags = (1 << channelIndex) | g_SoundForcedKeyOffFlags;
        g_SoundKeyOnFlags = ~(1 << channelIndex) & g_SoundKeyOnFlags;
    }
}

// Writes each channel's pending voice attributes to the SPU, then the FM, noise, reverb
// and key-on masks. pVoice also holds the register block: the match needs one variable.
void SoundFlushVoiceRegisters(void) {
    SPU_VOICE_REG* pVoice;
    SoundVoiceData* pChannel;
    SoundVoiceData** pChannels;
    u16 flags;
    u32 revModeMask;
    u32 noiseModeMask;
    u32 chanFmMask;
    u32 updateMask;
    u16 adsr;
    u32 keyOnFlags;
    s32 i;

    pChannels = g_SoundChannels;
    revModeMask = 0;
    noiseModeMask = 0;
    chanFmMask = 0;
    updateMask = 0;
    pVoice = g_pSoundSpuRegisters->_rxx.voice;
    i = 0;
    do {
        pChannel = *pChannels;

        if (pChannel != NULL) {
            flags = pChannel->flags;
            if (flags != 0) {
                if (flags & SOUND_VOICE_FLAG_VOLUME) {
                    pVoice->volume.left = pChannel->volume.left;
                    pVoice->volume.right = pChannel->volume.right;
                }
                if (flags & SOUND_VOICE_FLAG_PITCH) {
                    pVoice->pitch = pChannel->pitch;
                }
                if (flags & SOUND_VOICE_FLAG_ADDRESS) {
                    pVoice->addr = pChannel->startAddress >> 3;
                    pVoice->loop_addr = pChannel->loopAddress >> 3;
                }
                if (flags & SOUND_VOICE_FLAG_ATTACK) {
                    pVoice->adsr[0] = (pVoice->adsr[0] & 0xFF) + (pChannel->attackRate << 8) +
                        ((pChannel->attackMode >> 2) << 15);
                }
                if (flags & SOUND_VOICE_FLAG_DECAY) {
                    adsr = pVoice->adsr[0];
                    adsr = (adsr & 0xFF0F) + (pChannel->adsrDR << 4);
                    pVoice->adsr[0] = adsr;
                }
                if (flags & SOUND_VOICE_FLAG_SUSTAIN) {
                    adsr = pVoice->adsr[1];
                    adsr = (adsr & 0x3F) + (pChannel->sustainRate << 6) +
                        ((pChannel->sustainMode >> 1) << 14);
                    pVoice->adsr[1] = adsr;
                }
                if (flags & SOUND_VOICE_FLAG_RELEASE) {
                    pVoice->adsr[1] = (pVoice->adsr[1] & 0xFFC0) +
                        (pChannel->releaseRate + ((pChannel->releaseMode >> 2) << 5));
                }
                if (flags & SOUND_VOICE_FLAG_SUSTAIN_LEVEL) {
                    adsr = pVoice->adsr[0];
                    adsr = (adsr & 0xFFF0) + pChannel->adsrSR;
                    pVoice->adsr[0] = adsr;
                }
                updateMask |= flags & (SOUND_VOICE_FLAG_PITCH_MOD | SOUND_VOICE_FLAG_NOISE | SOUND_VOICE_FLAG_REVERB);
                pChannel->flags = 0;
            }

            // Voice 0..15 live in the low half of the SPU's 24-bit masks, 16..23 in the high half.
            chanFmMask |= ((pChannel->modeFlags >> 4) & 1) << i;
            noiseModeMask |= ((pChannel->modeFlags >> 5) & 1) << i;
            revModeMask |= ((pChannel->modeFlags >> 6) & 1) << i;
        }

        pVoice++;
        pChannels++;
        i++;
    } while (i < NUM_VOICES);

    pVoice = (SPU_VOICE_REG*)g_pSoundSpuRegisters;
    if (updateMask & 0xFFFF) {
        if (updateMask & SOUND_VOICE_FLAG_PITCH_MOD) {
            ((SpuUnion*)pVoice)->_rxx.chan_fm[0] = chanFmMask;
            ((SpuUnion*)pVoice)->_rxx.chan_fm[1] = chanFmMask >> 16;
        }
        if (updateMask & SOUND_VOICE_FLAG_NOISE) {
            ((SpuUnion*)pVoice)->_rxx.noise_mode[0] = noiseModeMask;
            ((SpuUnion*)pVoice)->_rxx.noise_mode[1] = noiseModeMask >> 16;
        }
        if (updateMask & SOUND_VOICE_FLAG_REVERB) {
            ((SpuUnion*)pVoice)->_rxx.rev_mode[0] = revModeMask;
            ((SpuUnion*)pVoice)->_rxx.rev_mode[1] = revModeMask >> 16;
        }
    }

    keyOnFlags = g_SoundKeyOnFlags;
    if (keyOnFlags != 0) {
        ((SpuUnion*)pVoice)->_rxx.key_on[0] = keyOnFlags;
        ((SpuUnion*)pVoice)->_rxx.key_on[1] = keyOnFlags >> 16;
        g_SoundKeyOnFlags = 0;
    }
}

// Forces the release of the voices being taken off a channel, then keys off those and
// the voices whose note ended.
void SoundApplyPendingKeyOff(void) {
    u32 flags = g_SoundForcedKeyOffFlags;
    SpuUnion* pSpu = g_pSoundSpuRegisters;
    SPU_VOICE_REG* pVoice = pSpu->_rxx.voice;
    u32 keyOffHi;
    s32 i;

    if (flags != 0) {
        i = 0;
        do {
            if (flags & (1 << i)) {
                pVoice->adsr[1] = (pVoice->adsr[1] & 0xFFC0) | SOUND_QUICK_RELEASE_RATE;
            }
            i++;
            pVoice++;
        } while (i < NUM_VOICES);
    }

    flags = g_SoundKeyOffFlags | g_SoundForcedKeyOffFlags;
    if (flags != 0) {
        keyOffHi = flags >> 0x10;
        pSpu->_rxx.key_off[0] = flags;
        pSpu->_rxx.key_off[1] = keyOffHi;
        g_SoundForcedKeyOffFlags = 0;
        g_SoundKeyOffFlags = 0;
    }
}

// Recomputes the SPU volume/pan/pitch of every element whose status flags ask for it. The
// manager's interpolators and an element's note are 16.16 fixed point; the mixer reads the
// integer part on its own, hence the (s16*) casts.
void SoundApplyElementStatusFlags(AudioManager* pManager, AudioElement* pElements, s32 count) {
    AudioElement* pElement;
    s16 numElements = count;
    u16 statusFlags;
    s32 currentVolume;
    s32 scale;
    s32 pan;
    s32 left;
    s32 right;

    if (pManager->flags & SOUND_MANAGER_FLAG_SEEKING) {
        return;
    }

    pElement = pElements;
    do {
        if (pElement->active_flag != 0) {
            statusFlags = pElement->status_flags;

            if (statusFlags & SOUND_STATUS_VOLUME_CHANGE) {
                currentVolume = (s16)(pElement->elementVolume >> 16);
                scale = currentVolume - ((currentVolume * pElement->volumeOffset) >> 15);
                if (scale > SOUND_VOLUME_MAX) {
                    scale = SOUND_VOLUME_MAX;
                }
                if (scale < 0) {
                    scale = 0;
                }
                scale = (pElement->volume * scale) >> 15;
                scale = ((pManager->volumeInterpolator.currentValue >> 16) * scale) >> 16;

                pan = (s16)pElement->pan + pElement->panOffset +
                    (pManager->panInterpolator.currentValue >> 16);
                if (pan > SOUND_PAN_MAX) {
                    pan = SOUND_PAN_MAX;
                }
                if (pan < 0) {
                    pan = 0;
                }

                if (g_SoundControlFlags & SOUND_CTL_FLAG_STEREO) {
                    if (pan < SOUND_PAN_CENTER) {
                        right = (pan * SOUND_PAN_CENTER_GAIN) >> 14;
                        left = SOUND_PAN_MAX - ((pan * (SOUND_PAN_MAX - SOUND_PAN_CENTER_GAIN)) >> 14);
                    } else {
                        pan = SOUND_PAN_CENTER * 2 - pan;
                        left = (pan * SOUND_PAN_CENTER_GAIN) >> 14;
                        right = SOUND_PAN_MAX - ((pan * (SOUND_PAN_MAX - SOUND_PAN_CENTER_GAIN)) >> 14);
                    }
                    left = (left * scale) >> 15;
                    right = (right * scale) >> 15;
                } else {
                    left = right = (scale * SOUND_PAN_CENTER_GAIN) >> 15;
                }

                pElement->voice_data.volume.left = left;
                pElement->voice_data.volume.right = right;
                pElement->voice_data.flags |= SOUND_VOICE_FLAG_VOLUME;
            }

            if (statusFlags & SOUND_STATUS_PLAYING_NTOE) {
                s32 note = (s16)(pElement->note >> 16) + pElement->noteOffset +
                    (pManager->noteInterpolator.currentValue >> 16);

                pElement->voice_data.pitch = SoundGetTonePitch((s16)note) & 0x3FFF;
                pElement->voice_data.flags |= SOUND_VOICE_FLAG_PITCH;
            }

            if (statusFlags & SOUND_STATUS_KEY_ON) {
                if ((pElement->active_flag & SOUND_CHANNEL_MUTED) == 0) {
                    SoundAssignVoiceToChannelAndPlay(&pElement->voice_data, pElement->voice_number);
                }
            }

            if (statusFlags & SOUND_STATUS_REST_NOTE) {
                SoundStopVoiceOnChannel(&pElement->voice_data, pElement->voice_number);
            }

            pElement->status_flags = 0;
        }
        pElement++;
    } while (--numElements != 0);
}

// .sdata tables used by the sample-rate helper below (splat data segment).
extern u8 g_SoundNoteOctaveTable[];
extern s16 g_SoundSemitonePitchTable[];

s16 SoundGetTonePitch(u32 tone) {
    s32 entry = g_SoundNoteOctaveTable[(tone & 0x7FFF) >> 8];
    s32 shift = 6 - (entry >> 4);
    s32 value = g_SoundSemitonePitchTable[(tone & 0xFF) + ((entry & 0xF) << 8)];

    if (shift < 0) {
        value <<= -shift;
    } else {
        value >>= shift;
    }
    return value;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundAssignVoiceToChannelAndPlay(SoundVoiceData* voiceData, u32 channelIndex)
{
    SoundVoiceData* currentVoice;
    SoundVoiceData** pChannel;

    pChannel = &g_SoundChannels[channelIndex];
    if (channelIndex < NUM_VOICES) {
        currentVoice = *pChannel;

        // Skip assignment if voice already assigned
        if (currentVoice != voiceData) {
            if (currentVoice && currentVoice->priority > voiceData->priority) {
                return;
            }

            // Assign voice to channel
            voiceData->flags = SOUND_VOICE_FLAG_EVERYTHING;
            voiceData->assignedVoice = channelIndex;
            g_SoundChannels[channelIndex] = voiceData;

            // Mark for voice processing
            g_SoundForcedKeyOffFlags = (1 << channelIndex) | g_SoundForcedKeyOffFlags;
        }

        // Always trigger playback on this channel
        g_SoundKeyOnFlags = (1 << channelIndex) | g_SoundKeyOnFlags;
    }
}

void SoundStopVoiceOnChannel(SoundVoiceData* voiceData, u32 channelIndex) {

    if( channelIndex < NUM_VOICES && g_SoundChannels[channelIndex] == voiceData ) {

        g_SoundKeyOffFlags = (1 << channelIndex) | g_SoundKeyOffFlags;
    }
}

void SoundStepElementEnvelopes(AudioManager* pAudioManager, AudioElement* pElements, s32 count) {
    AudioEnvelope* pEnvelope;
    u16 statusFlags;
    s16 numElements = count;
    s32 value;
    s32 i;

    do {
        if (pElements->active_flag != 0) {
            pElements->panOffset = 0;
            pElements->volumeOffset = 0;
            pElements->noteOffset = 0;
            if (pElements->activeEnvelopeMask != 0) {
                i = NUM_VOICE_ENVELOPES;
                pEnvelope = pElements->envelopes;
                statusFlags = pElements->status_flags;
                for (; i != 0; i--) {
                    if ((pEnvelope->flags & SOUND_ENVELOPE_FLAG_ENABLED) != 0) {
                        if (pEnvelope->delayCount != 0) {
                            pEnvelope->delayCount--;
                        } else {
                            value = pEnvelope->pStepHandler(pEnvelope);
                            if ((s16)pEnvelope->rampLevel < SOUND_ENVELOPE_RAMP_SCALE) {
                                value = (value >> 10) * (s16)pEnvelope->rampLevel;
                                pEnvelope->rampLevel += pEnvelope->rampStep;
                            }
                            value >>= 16;
                            switch (pEnvelope->target) {
                            case SOUND_ENVELOPE_TARGET_PITCH:
                                pElements->noteOffset += value;
                                statusFlags |= SOUND_STATUS_PLAYING_NTOE;
                                break;
                            case SOUND_ENVELOPE_TARGET_VOLUME:
                                pElements->volumeOffset += value;
                                statusFlags |= SOUND_STATUS_VOLUME_CHANGE;
                                break;
                            case SOUND_ENVELOPE_TARGET_PAN:
                                pElements->panOffset += value;
                                statusFlags |= SOUND_STATUS_VOLUME_CHANGE;
                                break;
                            }
                        }
                    }
                    pEnvelope++;
                }
                pElements->status_flags = statusFlags;
            }
        }
        pElements++;
    } while (--numElements != 0);
}

void SoundClearEnvelopeFlags(AudioEnvelope* pEnvelope) {
    pEnvelope->flags &= ~SOUND_ENVELOPE_FLAG_ENABLED;
}

s32 SoundEnvelopeStepPulse(AudioEnvelope* pEnvelope) {
    if (--pEnvelope->count == 0) {
        pEnvelope->count = pEnvelope->reload;
        pEnvelope->value = pEnvelope->value ? 0 : pEnvelope->delta;
    }

    return pEnvelope->value;
}

s32 SoundEnvelopeStepSquare(AudioEnvelope* pEnvelope) {
    if (--pEnvelope->count == 0) {
        s32 delta = pEnvelope->delta;

        pEnvelope->count = pEnvelope->reload;
        if (pEnvelope->flags & SOUND_ENVELOPE_FLAG_DESCENDING) {
            delta = -delta;
        }
        pEnvelope->value = delta;
        pEnvelope->flags ^= SOUND_ENVELOPE_FLAG_DESCENDING;
    }

    return pEnvelope->value;
}

s32 SoundEnvelopeStepTriangle(AudioEnvelope* pEnvelope) {
    if (--pEnvelope->count == 0) {
        s32 delta = pEnvelope->delta;

        pEnvelope->count = pEnvelope->reload;
        if (pEnvelope->flags & SOUND_ENVELOPE_FLAG_DESCENDING) {
            delta = -delta;
        }
        pEnvelope->stepDelta = delta;
        pEnvelope->flags ^= SOUND_ENVELOPE_FLAG_DESCENDING;
    }

    pEnvelope->value += pEnvelope->stepDelta;
    return pEnvelope->value;
}

s32 SoundEnvelopeStepTriangleHalfRate(AudioEnvelope* pEnvelope) {
    s32 count = pEnvelope->count;

    count--;
    if (count == 0) {
        u16 flags = pEnvelope->flags;
        s32 delta;

        count = pEnvelope->reload;
        if (flags & SOUND_ENVELOPE_FLAG_HALF_RATE) {
            count <<= 1;
        }
        delta = pEnvelope->delta;
        pEnvelope->stepDelta = delta;
        if (flags & SOUND_ENVELOPE_FLAG_DESCENDING) {
            pEnvelope->stepDelta = -delta;
        }
        flags = (flags | SOUND_ENVELOPE_FLAG_HALF_RATE) ^ SOUND_ENVELOPE_FLAG_DESCENDING;
        pEnvelope->flags = flags;
    }

    pEnvelope->count = count;
    pEnvelope->value += pEnvelope->stepDelta;
    return pEnvelope->value;
}

s32 SoundEnvelopeStepSawtooth(AudioEnvelope* pEnvelope) {
    if (--pEnvelope->count == 0) {
        pEnvelope->count = pEnvelope->reload;
        pEnvelope->value = 0;
    } else {
        pEnvelope->value += pEnvelope->delta;
    }

    return pEnvelope->value;
}

s32 SoundEnvelopeStepRandom(AudioEnvelope* pEnvelope) {
    s32 random = SoundRandomNext();

    if (--pEnvelope->count == 0) {
        pEnvelope->count = pEnvelope->reload;
        random = SoundRandomNext();
        pEnvelope->value = (pEnvelope->delta >> 15) * random;
    }

    return pEnvelope->value;
}

s32 SoundEnvelopeStepRandomBipolar(AudioEnvelope* pEnvelope) {
    if (--pEnvelope->count == 0) {
        s32 delta;
        s32 random;

        pEnvelope->count = pEnvelope->reload;
        random = SoundRandomNext();
        delta = pEnvelope->delta;
        pEnvelope->value = (delta >> 14) * random - delta;
    }

    return pEnvelope->value;
}

void SoundSetRandomSeed(s32 seed) {
    g_SoundRandomSeed = seed;
}

s32 SoundRandomNext(void) {
    s32 seed = g_SoundRandomSeed;

    seed ^= seed << 17;
    seed ^= seed >> 15;
    g_SoundRandomSeed = seed;

    return seed & 0x7FFF;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVoiceKeyOn(u32 voiceFlags) {
    g_pSoundSpuRegisters->_rxx.key_on[0] = voiceFlags;
    g_pSoundSpuRegisters->_rxx.key_on[1] = (u16)(voiceFlags >> 0x10);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVoiceKeyOff(u32 voiceFlags) {
    g_pSoundSpuRegisters->_rxx.key_off[0] = voiceFlags;
    g_pSoundSpuRegisters->_rxx.key_off[1] = (u16)(voiceFlags >> 0x10);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetReverbVoices(u32 voiceFlags) {
    g_pSoundSpuRegisters->_rxx.rev_mode[0] = voiceFlags;
    g_pSoundSpuRegisters->_rxx.rev_mode[1] = (u16)(voiceFlags >> 0x10);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundUnkDebugNoReturn_8003F4BC(void) {}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVoiceStartAddress(s32 voiceIndex, s32 addr) {
    SPU_VOICE_REG* voice = &g_pSoundSpuRegisters->_rxx.voice[voiceIndex];
    voice->addr = addr >> 3;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVoiceLoopAddress(s32 voiceIndex, s32 addr) {
    SPU_VOICE_REG* voice = &g_pSoundSpuRegisters->_rxx.voice[voiceIndex];
    voice->loop_addr = addr >> 3;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVoiceVolume(s32 voiceIndex, s32 volL, s32 volR) {
    SPU_VOICE_REG* voice = &g_pSoundSpuRegisters->_rxx.voice[voiceIndex];
    voice->volume.left = volL;
    voice->volume.right = volR;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVoicePitch(s32 voiceIndex, s32 pitch) {
    SPU_VOICE_REG* voice = &g_pSoundSpuRegisters->_rxx.voice[voiceIndex];
    voice->pitch = pitch;
}

//----------------------------------------------------------------------------------------------------------------------
// ADSR Functions
void SoundSetVoiceAdsrAttackModeAndRate(s32 voiceIndex, s32 attackRate, s32 attackModeBit2) {
    SPU_VOICE_REG* voice = &g_pSoundSpuRegisters->_rxx.voice[voiceIndex];
    voice->adsr[0] = (voice->adsr[0] & 0x00FF) +
        (attackRate << 8) +
        ((attackModeBit2 >> 2) << 15);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVoiceAdsrDecayShift(s32 voiceIndex, s32 decayShift) {
    SPU_VOICE_REG* voice = &g_pSoundSpuRegisters->_rxx.voice[voiceIndex];
    voice->adsr[0] = (voice->adsr[0] & 0xFF0F) + (decayShift << 4);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVoiceAdsrSustainRateAndDirection(s32 voiceIndex, s32 sustainRate, s32 sustainDirBit1) {
    SPU_VOICE_REG* voice = &g_pSoundSpuRegisters->_rxx.voice[voiceIndex];
    voice->adsr[1] = (voice->adsr[1] & 0x003F) + (sustainRate << 6) + ((sustainDirBit1 >> 1) << 14);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVoiceAdsrReleaseShiftAndMode(s32 voiceIndex, s32 releaseRate, s32 releaseModeBit2) {
    SPU_VOICE_REG* voice = &g_pSoundSpuRegisters->_rxx.voice[voiceIndex];
    s32 combinedValue = releaseRate + ((releaseModeBit2 >> 2) << 5);
    voice->adsr[1] = (voice->adsr[1] & 0xFFC0) + combinedValue;
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetVoiceAdsrSustainLevel(s32 voiceIndex, s32 sustainLevel) {
    SPU_VOICE_REG* voice = &g_pSoundSpuRegisters->_rxx.voice[voiceIndex];
    voice->adsr[0] = (voice->adsr[0] & 0xFFF0) + sustainLevel;
}
// End ADSR functions

//----------------------------------------------------------------------------------------------------------------------
int SoundValidateFile(SoundFile* pSoundFile, u32 magicBytes, unsigned short targetValue) {
    unsigned char bIsError;
    
    if (pSoundFile->magic != magicBytes) {
        return SOUND_ERR_INVALID_SIGNATURE;
    }
    
    if (SoundFileComputeChecksum(pSoundFile) == 0) {
        // Version check?
        bIsError = (pSoundFile->version != targetValue);
        return bIsError * SOUND_ERR_UNK_0X4;
    }
    
    return SOUND_ERR_INVALID_CHECKSUM;
}

//----------------------------------------------------------------------------------------------------------------------
s32 SoundUnkDebug0(void* p) {
#if 0
    // Secrets of the universe
#endif

    return 0;
}

//----------------------------------------------------------------------------------------------------------------------
int SoundFileComputeChecksum(SoundFile* pSoundFile) {
    int nResult;
    int* pCurrent;
    unsigned int nCount;

    pCurrent = pSoundFile;
    nCount = (pSoundFile->fileSize + 3) / 4; // Align to 4-byte boundary
    nResult = 0;
    do {
        nResult += *pCurrent++;
    } while (--nCount);
    
    return nResult;
}


extern u8 g_SoundErrorSedsFile[];
extern u16 g_SoundErrorSedsIdAlias;
extern u8 g_SoundErrorWdsFile[];

void SoundHandleError(s16 errorId) {
    if (!(g_SoundControlFlags & (SOUND_CTL_FLAG_SKIP_DUPLICATE_CHECK | SOUND_CTL_FLAG_ERROR_REPORTED))) {
        g_SoundControlFlags |= SOUND_CTL_FLAG_ERROR_REPORTED;
        g_SoundSpuErrorId = errorId;
        SoundSpuMemoryFreeBlock(0x10000);
        SoundLoadWdsFile(g_SoundErrorWdsFile, NULL);
        SoundAddSedsEntry((SoundFile*)g_SoundErrorSedsFile);
        SoundGetPendingSpuCommandType(SOUND_CTL_FLAG_TRANSFER_BUSY);
        SoundPlaySoundEffectOnFreePair(((u32)g_SoundErrorSedsIdAlias << 16) | 1);
    }
}
