#include "common.h"
#include "system/sound.h"
#include "psyq/kernel.h"
#include "psyq/libspu.h"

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
#define SOUND_CTL_FLAG_EVENT_ENABLED        (1 << 0)  // g_unk_SoundEvent is enabled
#define SOUND_CTL_FLAG_ERROR_REPORTED       (1 << 3)  // SoundHandleError has already loaded and played the error sounds
#define SOUND_CTL_FLAG_SKIP_DUPLICATE_CHECK (1 << 7)  // SoundAddSedsEntry adds files whose sedId is already in the list
#define SOUND_CTL_FLAG_REVERB_TRANSFER      (1 << 5)  // the reverb work area upload is in progress
#define SOUND_CTL_FLAG_MUTED                (1 << 6)  // every voice silenced, the timer handler does nothing
#define SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED (1 << 11) // gate the SoundPlaySoundEffect* family tests
#define SOUND_CTL_FLAG_REVERB_ENABLED       (1 << 12) // managers apply their reverb settings to the SPU
#define SOUND_CTL_FLAG_CD_MIX               (1 << 14) // the CD input mix is pushed to the SPU on init and on every volume mode change
#define SOUND_CTL_MASK_VOLUME_MODE          ((1 << 8) | (1 << 9) | (1 << 10)) // SoundGetVolumeMode decodes it and reports 0 while it is clear
// AudioManager.flags bits (bit 15 is what SoundAudioManagerIsActive reports)
#define SOUND_MANAGER_FLAG_IN_PLACE         (1 << 14) // manager lives in caller-provided memory, do not free it
#define SOUND_MANAGER_FLAG_PLAYING          (1 << 15)
#define SOUND_MANAGER_FLAG_SEQUENCE_LOADED  (1 << 0)  // pSeqHeader has been read into the manager's fields
#define SOUND_MANAGER_FLAG_BACKUP_SAVED     (1 << 4)  // pBackup holds a snapshot of the manager
#define SOUND_MANAGER_FLAG_STOP_PENDING     (1 << 5)  // stop at stopBar, the elements are not mixed meanwhile
#define SOUND_MANAGER_FLAG_NEEDS_ACTIVATION (1 << 8)  // playback resumes once a non-zero volume arrives
// SoundTransferCommand.commandType, the rest of the family is SOUND_SPU_COMMAND_WRITE/READ in sound.h
#define SOUND_SPU_COMMAND_READ_DECODED_ALL      0x3
#define SOUND_SPU_COMMAND_READ_DECODED_CDONLY   0x4
// AudioElement.active_flag bits (the percussion, hold, rest and instrument bits are SOUND_CHANNEL_* in sound.h)
#define SOUND_CHANNEL_ACTIVE                0x1     // element is playing and gets stepped
#define SOUND_CHANNEL_MUTED                 0x20    // silenced by SoundMuteElementsByFlags
#define SOUND_CHANNEL_NTOE                  0x200   // the 0x81 script command sets it, 0x80 and the 0xB0/0xB1 pair clear it
// AudioElement.status_flags bit 0 (the rest of the field is SOUND_STATUS_* in sound.h)
#define SOUND_STATUS_KEY_ON                 0x1     // SoundSetElementsStatusFlag1 queues it, the element mixer assigns and keys the voice on
// AudioElement.rampFlags: one bit per interpolator the element runs (bit 1 has no known use)
#define SOUND_RAMP_FLAG_NOTE                0x1     // noteFrames/noteStep slide the pitch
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
#define SOUND_VOICE_FLAG_ATTACK             0x10
#define SOUND_VOICE_FLAG_DECAY              0x20
#define SOUND_VOICE_FLAG_SUSTAIN            0x40
#define SOUND_VOICE_FLAG_RELEASE            0x80
#define SOUND_VOICE_FLAG_SUSTAIN_LEVEL      0x100
#define SOUND_VOICE_FLAG_NOISE              0x2000  // the noise scripts set it with SpuSetNoiseClock, the voice update rewrites noise_mode
#define SOUND_VOICE_FLAG_ALL                (SOUND_VOICE_FLAG_VOLUME | SOUND_VOICE_FLAG_PITCH | SOUND_VOICE_FLAG_ATTACK | SOUND_VOICE_FLAG_DECAY | SOUND_VOICE_FLAG_SUSTAIN | SOUND_VOICE_FLAG_RELEASE | SOUND_VOICE_FLAG_SUSTAIN_LEVEL)
// AudioEnvelope.flags bits
#define SOUND_ENVELOPE_FLAG_ENABLED         0x1
#define SOUND_ENVELOPE_FLAG_HALF_RATE       0x4     // the reloaded count doubles, the envelope steps every other tick
#define SOUND_ENVELOPE_FLAG_DESCENDING      0x8     // the step handlers negate delta while this is set
#define SOUND_ENVELOPE_RAMP_SCALE           0x400   // rampStep at full speed, and the rampLevel the step is scaled below
#define SOUND_EFFECT_ELEMENT_COUNT          16      // elements of the sound-effect manager SoundInitialize creates
#define SOUND_EFFECT_ELEMENT_PAIR_COUNT     2       // elements one sound-effect pair spans, what g_SoundEffectElementPairCount reports
#define SOUND_EFFECT_ELEMENT_PAIR_STRIDE    8       // the two elements of a pair sit this far apart in the table, so bit 3 picks the half
#define SOUND_EFFECT_PAIR_VOLUME            0x6000  // level the pair play helpers start a sound effect at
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
#define SOUND_MANAGER_VOLUME_MAX            0x7F00  // SoundSetAudioManagerMaxVolume scales the tempo by this (max volume << 8)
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

#define SPU_VOICE_REG_VOLUME_L    0
#define SPU_VOICE_REG_VOLUME_R    1
#define SPU_VOICE_REG_PITCH       2
#define SPU_VOICE_REG_ADDR        3
#define SPU_VOICE_REG_ADSR1       4
#define SPU_VOICE_REG_ADSR2       5
#define SPU_VOICE_REG_VOLUMEX     6
#define SPU_VOICE_REG_LOOP_ADDR   7
#define SPU_VOICE_REG_SIZE        8
#define NUM_VOICES               24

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

// Voice Registers (0x00 - 0xBF)
#define SPU_RXX_VOICE_BASE              0x00    // Voice registers start (24 voices × 8 regs each)
#define SPU_RXX_VOICE_SIZE              8       // Registers per voice
#define SPU_RXX_VOICE_END               0xBF    // Last voice register
// Global Volume Registers (0xC0 - 0xC3)
#define SPU_RXX_MAIN_VOL_L              0xC0    // Main volume left
#define SPU_RXX_MAIN_VOL_R              0xC1    // Main volume right
#define SPU_RXX_REV_VOL_L               0xC2    // Reverb volume left
#define SPU_RXX_REV_VOL_R               0xC3    // Reverb volume right
// Voice Flag Registers (0xC4 - 0xCF) - 32-bit values stored as pairs
#define SPU_RXX_KEY_ON_LOW              0xC4    // Key on flags (bits 0-15)
#define SPU_RXX_KEY_ON_HIGH             0xC5    // Key on flags (bits 16-31)
#define SPU_RXX_KEY_OFF_LOW             0xC6    // Key off flags (bits 0-15)
#define SPU_RXX_KEY_OFF_HIGH            0xC7    // Key off flags (bits 16-31)
#define SPU_RXX_PITCH_MOD_LOW           0xC8    // Pitch modulation flags (bits 0-15)
#define SPU_RXX_PITCH_MOD_HIGH          0xC9    // Pitch modulation flags (bits 16-31)
#define SPU_RXX_NOISE_LOW               0xCA    // Noise flags (bits 0-15)
#define SPU_RXX_NOISE_HIGH              0xCB    // Noise flags (bits 16-31)
#define SPU_RXX_REVERB_LOW              0xCC    // Reverb flags (bits 0-15)
#define SPU_RXX_REVERB_HIGH             0xCD    // Reverb flags (bits 16-31)
#define SPU_RXX_ENDX_LOW                0xCE    // End flags (bits 0-15)
#define SPU_RXX_ENDX_HIGH               0xCF    // End flags (bits 16-31)
// Memory Address Registers (0xD0 - 0xD4)
#define SPU_RXX_UNKNOWN_D0              0xD0    // Unknown register
#define SPU_RXX_REV_WA_START_ADDR       0xD1    // Reverb work area start address
#define SPU_RXX_IRQ_ADDR                0xD2    // IRQ address
#define SPU_RXX_TRANS_ADDR              0xD3    // Transfer address
#define SPU_RXX_TRANS_FIFO              0xD4    // Transfer FIFO
// Control Registers (0xD5 - 0xD7)
#define SPU_RXX_SPUCNT                  0xD5    // SPU control register
#define SPU_RXX_TRANS_CTRL              0xD6    // Transfer control
#define SPU_RXX_SPUSTAT                 0xD7    // SPU status register
// Audio Input Volume Registers (0xD8 - 0xDB)
#define SPU_RXX_CD_VOL_L                0xD8    // CD input volume left
#define SPU_RXX_CD_VOL_R                0xD9    // CD input volume right
#define SPU_RXX_EXT_VOL_L               0xDA    // External input volume left
#define SPU_RXX_EXT_VOL_R               0xDB    // External input volume right
// Current Volume Registers (0xDC - 0xDD)
#define SPU_RXX_CURR_MAIN_VOL_L         0xDC    // Current main volume left
#define SPU_RXX_CURR_MAIN_VOL_R         0xDD    // Current main volume right
// Unknown Register (0xDE - 0xDF)
#define SPU_RXX_UNKNOWN2_LOW            0xDE    // Unknown register (bits 0-15)
#define SPU_RXX_UNKNOWN2_HIGH           0xDF    // Unknown register (bits 16-31)
// Reverb Registers start at 0xE0
#define SPU_RXX_REVERB_BASE             0xE0    // Reverb parameter registers start

// SPU Register volume modes
#define SPU_VOL_MODE_DIRECT     0x0000
#define SPU_VOL_MODE_LINEARIncN 0x8000
#define SPU_VOL_MODE_LINEARIncR 0x9000
#define SPU_VOL_MODE_LINEARDecN 0xA000
#define SPU_VOL_MODE_LINEARDecR 0xB000
#define SPU_VOL_MODE_EXPIncN    0xC000
#define SPU_VOL_MODE_EXPIncR    0xD000
#define SPU_VOL_MODE_EXPDec     0xE000

#define SPU_VOL_MODE_MASK (1 << 15)
#define SPU_VOL_MAX 0x7F

// SPU Control Register (SPUCNT) bit masks
#define SPU_CTRL_MASK_CD_AUDIO_ENABLE        (1 <<  0)              // 0
#define SPU_CTRL_MASK_EXT_AUDIO_ENABLE       (1 <<  1)              // 1
#define SPU_CTRL_MASK_CD_AUDIO_REVERB        (1 <<  2)              // 2
#define SPU_CTRL_MASK_EXT_AUDIO_REVERB       (1 <<  3)              // 3
#define SPU_CTRL_MASK_SRAM_TRANSFER_MODE    ((1 <<  4) | (1 << 5))  // 4-5
#define SPU_CTRL_MASK_IRQ9_ENABLE            (1 <<  6)              // 6
#define SPU_CTRL_MASK_REVERB_MASTER_ENABLE   (1 <<  7)              // 7
#define SPU_CTRL_MASK_NOISE_FREQ_STEP       ((1 <<  8) | (1 << 9))  // 8-9
#define SPU_CTRL_MASK_NOISE_FREQ_SHIFT      ((1 << 10) | (1 << 11) | (1 << 12) | (1 << 13))  // 10-13
#define SPU_CTRL_MASK_MUTE_SPU               (1 << 14)              // 14
#define SPU_CTRL_MASK_SPU_ENABLE             (1 << 15)              // 15

// SPU Control Register shift amounts for multi-bit fields
#define SPU_CTRL_SRAM_TRANSFER_SHIFT     4
#define SPU_CTRL_NOISE_FREQ_STEP_SHIFT   8
#define SPU_CTRL_NOISE_FREQ_SHIFT_SHIFT 10

#define SPU_CTRL_TRANSFER_MODE_STOP         ( 0 << SPU_CTRL_SRAM_TRANSFER_SHIFT ) // 0x00
#define SPU_CTRL_TRANSFER_MODE_MANUAL_WRITE ( 1 << SPU_CTRL_SRAM_TRANSFER_SHIFT ) // 0x10
#define SPU_CTRL_TRANSFER_MODE_DMA_WRITE    ( 2 << SPU_CTRL_SRAM_TRANSFER_SHIFT ) // 0x20
#define SPU_CTRL_TRANSFER_MODE_DMA_READ     ( 3 << SPU_CTRL_SRAM_TRANSFER_SHIFT ) // 0x30

// SPU Status Register (SPUSTAT) bit masks
#define SPU_STAT_MASK_CURRENT_SPU_MODE      ((1 <<  0) | (1 << 1) | (1 << 2) | (1 << 3) | (1 <<  4) | (1 <<  5))  // 0-5
#define SPU_STAT_MASK_IRQ9_FLAG              (1 <<  6)              // 6
#define SPU_STAT_MASK_DMA_READ_WRITE_REQUEST (1 <<  7)              // 7
#define SPU_STAT_MASK_DMA_WRITE_REQUEST      (1 <<  8)              // 8
#define SPU_STAT_MASK_DMA_READ_REQUEST       (1 <<  9)              // 9
#define SPU_STAT_MASK_DATA_TRANSFER_BUSY     (1 << 10)              // 10
#define SPU_STAT_MASK_CAPTURE_BUFFER_HALF    (1 << 11)              // 11
#define SPU_STAT_MASK_UNKNOWN_UNUSED        ((1 << 12) | (1 << 13) | (1 << 14) | (1 << 15))  // 12-15

// SPU Status Register shift amounts for multi-bit fields
#define SPU_STAT_CURRENT_SPU_MODE_SHIFT      0
#define SPU_STAT_UNKNOWN_UNUSED_SHIFT        12

// SPU Status Register values
#define SPU_STAT_CAPTURE_FIRSTHALF           (0 << 11)  // Writing to first half
#define SPU_STAT_CAPTURE_SECONDHALF          (1 << 11)  // Writing to second half
#define SPU_STAT_TRANSFER_READY              (0 << 10)  // Transfer ready
#define SPU_STAT_TRANSFER_BUSY               (1 << 10)  // Transfer busy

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
    u16 unk12;       // 0x12
    u8 unk14[0x22];  // 0x14
    s16 unk36;       // 0x36
    s16 unk38;       // 0x38
    s16 unk3A;       // 0x3A
    u8 unk3C[0x26];  // 0x3C
    s16 unk62;       // 0x62
    s16 unk64;       // 0x64
    s16 unk66;       // 0x66
} SoundCdSeqState; // Size: 0x68
extern SoundCdSeqState* g_SoundCdSequencerState;
extern AudioManager* g_SoundEffectAudioManager;
// Script interpreter tables (the bytes live in the exe's .sdata, one entry per command).
typedef u8* (*SoundScriptHandler)(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements);
extern SoundScriptHandler g_SoundScriptHandlers[];
extern u8 g_SoundScriptCommandLengths[]; // bytes of arguments the command carries, indexed by command - 0x80
extern u8 g_SoundNoteDefaultDurations[]; // default duration of a note command in ticks, 0 = the script carries it
extern u8 g_SoundNoteTypePitchOffsets[]; // offset of the note command's pitch from the element's octave

s32 SoundTimerInterruptHandler(void);
void SoundSpuIRQHandler(void);
void SoundOnTransferCallback(void);
void SoundSetVolumeMode(s32 mode);
void SoundHeapInitialize(void* startAddress, unsigned int size);
void SoundSpuMemoryInitialize(void);
void* SoundHeapAllocate(unsigned int allocSize);
void SoundClearVoiceDataPointers(void);
void SoundSetCdAttr(long reverb, long mix);
void SoundSetMasterVolumeWithFade(s32 volume, s32 frames);
void SoundSetCdVolumeWithFade(s32 targetVolume, s32 fadeFrames);
void SoundSetupCdMix(s32 vol);
int SoundSpuMemoryAllocateBlockAtAddress(int size, int address, int unkArg);
AudioManager* SoundCreateAudioManagerForElementCount(s32 elementCount);
void SoundSetReverbModeWithAllocation(s32 reverbType, s32 reverbDepth, s32 reverbDelay, s32 reverbFeedback);

void SoundInitialize(s32 flags) {
    if (g_SoundControlFlags < 0) {
        SoundHandleError(SOUND_ERR_ALREADY_INITIALIZED);
        return;
    }

    g_SoundControlFlags = flags | 0xB801;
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
    g_unk_VoicesNeedingProcessing = 0;
    g_SoundVolumeController.commonAttr.mvolmode.left = 0;
    g_SoundVolumeController.commonAttr.mvolmode.right = 0;
    g_SoundVolumeController.commonAttr.mask = SPU_COMMON_MVOLMODEL | SPU_COMMON_MVOLMODER;

    EnterCriticalSection();
    g_unk_SoundEvent = OpenEvent(RCntCNT2, EvSpINT, RCntMdINTR, SoundTimerInterruptHandler);
    SetRCnt(RCntCNT2, SOUND_TIMER_RELOAD, RCntMdINTR);
    StartRCnt(RCntCNT2);
    SpuSetTransferCallback(&SoundOnTransferCallback);
    SpuSetIRQCallback(&SoundSpuIRQHandler);
    SpuSetIRQ(SPU_OFF);
    g_SoundTimerTickCounter = 0;
    g_SoundSpuIRQCount = 0;
    ExitCriticalSection();

    SoundSpuMemoryAllocateBlockAtAddress(0x2000, 0x10000, 4);
    SoundSetVolumeMode(1);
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
    CloseEvent(g_unk_SoundEvent);
    ExitCriticalSection();
    for (i = 0; i < NUM_VOICES; i++) {
        SoundSetVoiceAdsrReleaseShiftAndMode(i, 6, 3);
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
        EnableEvent(g_unk_SoundEvent);
    }
}

void SoundDisableEvent(void) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_EVENT_ENABLED) {
        DisableEvent(g_unk_SoundEvent);
        g_SoundControlFlags &= ~SOUND_CTL_FLAG_EVENT_ENABLED;
    }
}



SoundWDSEntry* SoundLoadWdsFile(SoundWDSEntry* pWdsFile, void* pUnk) {
    SoundWDSEntry* pEntry;
    SoundWDSEntry** ppLink;
    int spuAddress;

    spuAddress = SoundSpuMemoryAllocateWDS(pWdsFile);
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

    DisableEvent(g_unk_SoundEvent);
    ppLink = &g_SoundWdsLinkedList;
    while (*ppLink != NULL) {
        ppLink = &(*ppLink)->pNext;
    }
    *ppLink = pEntry;
    pEntry->pNext = NULL;
    EnableEvent(g_unk_SoundEvent);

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

    DisableEvent(g_unk_SoundEvent);
    ppLink = &g_SoundWdsLinkedList;
    while (*ppLink != NULL) {
        ppLink = &(*ppLink)->pNext;
    }
    *ppLink = pEntry;
    pEntry->pNext = NULL;
    EnableEvent(g_unk_SoundEvent);

    return pEntry;
}

void SoundSpuMemoryAllocateWDS(SoundWDSEntry* pWdsFile, int mode) {
    if (mode == SOUND_WDS_ALLOCATE_AT_ADDRESS) {
        mode = pWdsFile->spuMemoryAddress;
    } else if (mode == SOUND_WDS_ALLOCATE_AUTOMATIC) {
        mode = 0;
    }
    
    if (mode == 0) {
        SoundSpuMemoryAllocateBlock(pWdsFile->adpcmDataSize, pWdsFile->unk1E);
        return;
    }
    
    SoundSpuMemoryAllocateBlockAtAddress(pWdsFile->adpcmDataSize, pWdsFile->spuMemoryAddress, pWdsFile->unk1E);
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

    DisableEvent(g_unk_SoundEvent);
    if (pPrev != NULL)
        pPrev->pNext = pTargetEntry->pNext;
    else 
        g_SoundWdsLinkedList = pTargetEntry->pNext;
    EnableEvent(g_unk_SoundEvent);
    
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
    DisableEvent(g_unk_SoundEvent);
    pList = &g_SoundSedsLinkedList;
    while (*pList != NULL)
        pList = &((*pList)->pNext);
    *pList = pSoundFile;
    pSoundFile->pNext = NULL;
    EnableEvent(g_unk_SoundEvent);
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
    DisableEvent(g_unk_SoundEvent);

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

    EnableEvent(g_unk_SoundEvent);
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
        case 0:
            break;
        case 1:
            g_SoundControlFlags |= 0x100;
            break;
        case 2:
            g_SoundControlFlags |= 0x300;
            break;
        case 3:
            g_SoundControlFlags |= 0x500;
            break;
    }

    SoundApplyVolumeSettings();
    SpuSetReverbModeDepth(g_SoundReverbDepth.left, g_SoundReverbDepth.right);

    pManager = g_SoundAudioManagerListHead;
    while (pManager != NULL) {
        unk_SoundSetFlagsOnActiveVoices(SOUND_STATUS_VOLUME_CHANGE, pManager);
        pManager = pManager->next;
    }

    if (g_SoundControlFlags & SOUND_CTL_FLAG_CD_MIX) {
        SoundSetupCdMix(g_SoundVolumeController.cdMixVolume);
    }

    pState = g_SoundCdSequencerState;
    if (pState != NULL) {
        if (pState->active & 0x1) {
            volume = pState->unk12;
            if (SoundGetVolumeMode() != 0) {
                volume <<= 7;
                pState->unk38 = volume;
                pState->unk3A = 0;
                pState->unk64 = 0;
                pState->unk66 = volume;
            } else {
                volume <<= 6;
                pState->unk38 = volume;
                pState->unk3A = volume;
                pState->unk64 = volume;
                pState->unk66 = volume;
            }
            pState->unk36 = 1;
            pState->unk62 = 1;
        }
    }
}

//----------------------------------------------------------------------------------------------------------------------
s32 SoundGetVolumeMode(void) {
    s32 out;

    if (g_SoundControlFlags & SOUND_CTL_MASK_VOLUME_MODE) {
        out = 1;
        if (g_SoundControlFlags & ((1 << 9) | (1 << 10))) {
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
void SoundSetReverbEnabled(s32 arg0) {

    if (arg0 != 0) {
        g_SoundControlFlags |= SOUND_CTL_FLAG_REVERB_ENABLED;
    } else {
        g_SoundControlFlags &= ~SOUND_CTL_FLAG_REVERB_ENABLED;
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSetAudioManagerFlag1(AudioManager* manager, s32 bIn) {
    if (bIn != 0) {
        manager->flags &= ~(1 << 0);
    } else {
        manager->flags |= (1 << 0);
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
    s32 temp_v0;

    g_SoundUploadSourceAddr = addr;
    g_SoundUploadBytesRemaining = size;
    if (g_SoundUploadDestBuffer == 0) {
        temp_v0 = SoundHeapAllocate(SOUND_UPLOAD_BUFFER_SIZE);
        g_SoundUploadDestBuffer = temp_v0;
        if (temp_v0 == 0) {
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
        SoundHeapFree(g_SoundUploadDestBuffer);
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

        SoundQueueSpuWriteCommand(currentSourceAddr, g_SoundUploadDestBuffer, chunkSize, SoundExecuteReverbWorkAreaTransfer);

        if ((g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY) == 0) {
            SoundQueueSpuWriteCommand(currentSourceAddr, g_SoundUploadDestBuffer, chunkSize, NULL);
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

    if ((g_SoundControlFlags & ((1 << 9) | (1 << 10))) != 0) {
        channelSelect &= 0xFF;
        if (!(g_SoundControlFlags & (1 << 9))) {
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
        pHeapBlock = ((u32)pHeapBlock + 0xF) & ~0xF;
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

    DisableEvent(g_unk_SoundEvent);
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
        EnableEvent(g_unk_SoundEvent);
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

    DisableEvent(g_unk_SoundEvent);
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
    EnableEvent(g_unk_SoundEvent);
    SoundHeapClearBlockMemory(pMemory, size);

    return pMemory;
}

void SoundHeapFree(void* pMemory) {
    SoundHeapBlockHeader* pBlock;
    SoundHeapBlockHeader* pCurrent = g_SoundHeapHead;
    SoundHeapBlockHeader* pPrev;
    SoundHeapBlockHeader* pEntry;

    DisableEvent(g_unk_SoundEvent);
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
    EnableEvent(g_unk_SoundEvent);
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
    u32 v0,v1,v2,v3;

    unsigned int nCount;
    pCurDst = pBlockMemory;
    pCurSrc = pSrc;
    
    for (nCount = size >> 4; nCount != 0; nCount--) {
        v0 = pCurSrc[0];
        v1 = pCurSrc[1];
        v2 = pCurSrc[2];
        v3 = pCurSrc[3];
        
        pCurDst[0] = v0;
        pCurDst[1] = v1;
        pCurDst[2] = v2;
        pCurDst[3] = v3;

        pCurSrc += 4;
        pCurDst += 4;
    }

    for (nCount = (size >> 2) & 3; nCount != 0; nCount--) {
        *pCurDst++ = *pCurSrc++;
    }

    for (nCount = size & 3; nCount != 0; nCount--) {
        *((u8*)pCurDst)++ = *((u8*)pCurSrc)++;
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
    g_SoundSpuMemoryBlocks[0].size = 0x1010;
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

// PARKED round 604 re-measure (unchanged since 564): 98.82% / 296 bytes / 74 insns = retail's exact size and
// instruction stream; the residual is ONE mirrored callee-saved pair, retail pPrevBlock=$s0 / address=$s1
// against this body's swap (30 differing lines, all of them that pair). The pair is a documented ceiling, and
// round 604 added the argument from retail's own operands: -dl reads address 8 refs / 43 insns = 2.233 against
// pPrevBlock 8 refs / 44 insns = 2.180, and the emitted operands rank them the same way (s1 has 7 register
// operands - def move + addu a3 + two slt + slt a1 + sw 4(a0) + the return move - against s0's 6: def lui/addiu
// + addu t0 + lh + def addu s0,a0 + lhu + sh), so retail hands $s0 to the LOSER of both quotient terms. Both ends
// of each range are pinned by retail's own stream (pPrevBlock: def = prologue lui/addiu, last use = the
// 'sh a1,2(s0)' in the j delay slot; address: 'move s1,a1' and 'move v0,s1'), so the flip would need 9 refs or a
// <= 42-insn range, i.e. an instruction that is not in the stream. Tried and dead on this body, all at 296 bytes
// / 74 insns: freeAddress read off 'g_SoundSpuMemoryBlocks[0].spuAddress + .size' instead of the pPrevBlock deref
// (byte-identical - cc1 folds both to the same four abs-symbol insns), do { ... } while (0) around the insert
// group and an empty do-while between the loop and the alloc test (both byte-identical: a label is not a
// barrier for a GLOBAL live range), all four values as plain assignments in retail's emission order (98.82),
// nSpace declared first (97.30, pair retail's but 'move a2,zero' 3 insns early), declaration-only nSpace (98.22,
// nSpace displaced to a1), 'int startAddress = address;' (92.91), separate ifs (87-90.51), pPrevBlock defined
// after the global read (87.91 / 300 / 75: pair retail's but 'addiu s0,v0,-4' plus an extra 'addiu v0,v0,4',
// i.e. the flip costs 4 bytes). Preset is not the question: gcc-2.7.2 -O2 -G8 reproduces this map exactly and
// 2.7.2-cdk is 91.08. A 3-minute permuter run from this body reached base=85 best=60 and its only find was the
// spelling below, so do not permute it again.
// The ONLY body that flips the pair (97.16, 2 differing lines) declares 'int nSpace;' uninitialised and zeroes it
// as the loop body's first statement - UB on the path where the while test fails at once, and retail's own stream
// proves its zero is pre-loop (the 'move a2,zero' sits four insns before 'beqz v0,.L80039644'), so it is not
// shippable. Verdict: no body emitting these 74 instructions ranks the pair retail's way; park on the arithmetic.
// Round 658 re-measured the un-parked body: 98.82% / 296 bytes / 74 insns / 30 differing lines, exactly round 604's reading (the mirrored pPrevBlock/address pair and nothing else). Read the round 604 note above in full before re-entering: the pair is pinned by -dl arithmetic (8 refs both; live 44 vs 43), so the flip needs 9 refs or <=42 insns, i.e. an instruction retail does not have. lever.py points back at a-temporary-only-zeroed-inside-the-loop-flips-a-saved-pair (round 510, this very function) whose only flipping spelling is UB and unshippable. Not permuted again (round 428's run found only that UB edit).
// Round 678: re-measured un-parked at 98.82% / 296 bytes / 74 insns / 30 differing lines = round 658's reading (the mirrored pPrevBlock/address saved pair, nothing else).
// NEW axis measured this round: the block-barrier lever (rounds 612/637 - a do-while around a group that CONTAINS A BRANCH, which the round 604 note's straight-line insert group and empty do-while do not cover). Both shapes are worse, and neither flips the pair:
// (1) the whole insert tail (SoundSpuMemoryGetFreeBlock + its if + the six stores) in one do-while(0) = 87.95% / 296 / 74 with 42 differing lines: the jal group sinks below the store group, so the barrier does move blocks here but not the saved pair;
// (2) the while body in one do-while(0) = 75.61% / 296 / 74 with 35 differing lines (the jal moves up into the nSpace arm's slot). Reverted to the plain body.
// So the barrier axis is measured-dead on this body; round 433/604's refs-over-live arithmetic (8 refs both, live 44 against 43) still stands as the reason.
// Worth reading before re-entering: the matched neighbour SoundSpuMemoryAllocateBlock (same unit, 0x29BB8) is the near-twin of this function and DID match with retail's hand-out, but its live value is a LOCAL (address, 5 refs, $s0) against a 6-ref pointer ($s1) - i.e. its two saved pseudos rank the opposite way to this function's param-vs-pointer pair, so its arrangement does not transfer.
/*
// PARK_LIVE: 98.82% 296 bytes / 74 insns, retail 296/74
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
        freeAddress = pBlock->spuAddress + pBlock->size;
        pPrevBlock = pBlock;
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
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/sound", SoundSpuMemoryAllocateBlockAtAddress);

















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

AudioManager* SoundCreateAndPlayAudioManager(SoundFile* pFile, s32 arg1, s32 arg2) {
    AudioManager* pManager = SoundCreateAudioManagerOnHeap(pFile);

    SoundPlayAudioManager(pManager, arg1, arg2);
    return pManager;
}

AudioManager* SoundCreateAudioManagerOnHeap(AudioManager* pManager) {
    AudioManager* pSource = pManager;
    AudioManager* pNew;
    s16 status;
    s32 size;

    status = (s16)SoundUnkDebug0(pManager);
    if (status != 0) {
        SoundHandleError(status);
        return NULL;
    }

    size = SoundCalculateAudioManagerSize(pManager->elementCount);
    if (pManager->percussionCount != 0) {
        size += SOUND_PERCUSSION_TABLE_SIZE;
    }

    pNew = SoundHeapAllocate(size);
    if (pNew == NULL) {
        SoundHandleError(SOUND_ERR_HEAP_ALLOC_FAILED);
        return NULL;
    }

    pNew->pSeqHeader = (s32)pSource;
    if (pSource->percussionCount != 0) {
        SoundCopyPercussionTable(pNew, pSource);
    }
    SoundLoadAudioManagerSequenceHeader(pNew);
    func_8003B424(pNew);
    pNew->muteFlags = 0;
    SoundAddAudioManagerToList(pNew);

    return pNew;
}

AudioManager* SoundCreateAudioManagerInPlace(AudioManager* pManager, AudioManager* pNew) {
    s16 status;
    s32 size;

    status = (s16)SoundUnkDebug0(pManager);
    if (status != 0) {
        SoundHandleError(status);
        return NULL;
    }

    size = SoundCalculateAudioManagerSize(pManager->elementCount);
    if (pManager->percussionCount != 0) {
        size += SOUND_PERCUSSION_TABLE_SIZE;
    }
    SoundHeapClearBlockMemory(pNew, size);

    pNew->pSeqHeader = (s32)pManager;
    if (pManager->percussionCount != 0) {
        SoundCopyPercussionTable(pNew, pManager);
    }
    SoundLoadAudioManagerSequenceHeader(pNew);
    func_8003B424(pNew);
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

    DisableEvent(g_unk_SoundEvent);
    SoundLoadAudioManagerSequenceHeader(pManager);
    func_8003B424(pManager);
    pManager->volumeInterpolator.currentValue = 0;
    SoundSetAudioManagerVolumeWithFade(pManager, volume, frames);

    pManager->flags |= SOUND_MANAGER_FLAG_PLAYING;
    EnableEvent(g_unk_SoundEvent);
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
        pElement->voice_data.flags = 0xFFFF;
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
    SoundReleaseAllVoices();
}

//----------------------------------------------------------------------------------------------------------------------
void SoundFadeOutAudioManager(AudioManager* manager, s32 arg1) {
    if (manager == NULL) {
        SoundHandleError(SOUND_ERR_INVALID_MANAGER);
        return;
    }
    SoundSetAudioManagerVolumeWithFade(manager, 0, arg1);
}

//----------------------------------------------------------------------------------------------------------------------
void SoundStopAllAudioManagers(void) {
    AudioManager* pManager;

    pManager = g_SoundAudioManagerListHead;
    if (pManager != NULL) {
        do {
            if (pManager->flags & 1) {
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
void SoundSetControlFlag800(s32 bIn) {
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

void SoundPlaySoundEffectOnLastPair(s32 arg0) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        s32 value = g_SoundEffectElementCount;

        value -= SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        func_8003B644((s16)(value | (s16)0x8000), arg0, SOUND_EFFECT_PAIR_VOLUME, SOUND_PAN_CENTER);
    }
}

//----------------------------------------------------------------------------------------------------------------------
// Wowoweewa flag central
void SoundSendCommandConstant(s32 arg0) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        func_8003B644((1 << 2) | (1 << 3) | (1 << 13) | (1 << 14), arg0, SOUND_EFFECT_PAIR_VOLUME, SOUND_PAN_CENTER);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundPlaySoundEffectOnFreePair(s32 arg0) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        s32 value = SoundAllocateSoundEffectElements(arg0, SOUND_EFFECT_ELEMENT_PAIR_COUNT);

        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        func_8003B644((s16)(value | 0x2000), arg0, SOUND_EFFECT_PAIR_VOLUME, SOUND_PAN_CENTER);
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundPlaySoundEffectOnPair(s32 arg0, s32 arg1) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        func_8003B644(
            ((arg1 & 0xFE) ^ SOUND_EFFECT_ELEMENT_PAIR_STRIDE) | (1 << 13), // wtf is this... we really need to figure out some of these macros
            arg0,
            SOUND_EFFECT_PAIR_VOLUME,
            SOUND_PAN_CENTER
        );
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundSendCommandByIdWithLevels(s32 arg0, s32 arg1, s32 arg2) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        s32 value = SoundAllocateSoundEffectElements(arg0, SOUND_EFFECT_ELEMENT_PAIR_COUNT);

        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        func_8003B644((s16)(value | 0x2000), arg0, (s16)(arg1 << 8), (s16)(arg2 << 8));
    }
}

void SoundPlaySoundEffectOnPairWithLevels(s32 arg0, s32 arg1, s32 arg2, s32 arg3) {
    if (g_SoundControlFlags & SOUND_CTL_FLAG_SOUND_EFFECT_ENABLED) {
        g_SoundEffectElementPairCount = SOUND_EFFECT_ELEMENT_PAIR_COUNT;
        func_8003B644(((arg1 & 0xFE) ^ SOUND_EFFECT_ELEMENT_PAIR_STRIDE) | 0x2000, arg0, (s16)(arg2 << 8), (s16)(arg3 << 8));
    }
}

void SoundStopAllElements(void) {
    AudioManager* pManager = g_SoundEffectAudioManager;
    AudioElement* pElement = &pManager->elements[0];
    u32 cnt = g_SoundEffectElementCount;

    DisableEvent(g_unk_SoundEvent);
    do {
        if (pElement->active_flag & SOUND_CHANNEL_ACTIVE) {
            pElement->active_flag = 0;
            SoundReleaseVoiceFromChannel(&pElement->voice_data, pElement->voice_number);
        }
        pElement++;
        cnt--;
    } while (cnt);
    pManager->activeElementMask = 0;
    EnableEvent(g_unk_SoundEvent);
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
            if (pElement->startTick < bestTick && (u8)pElement->requestFlags < 0x21) {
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

void SoundSetAudioManagerMasterVolumeWithFade(AudioManager* pManager, s32 volume, s32 frames) {
    s32 delta;

    if (volume == 0) {
        volume = 0x100;
    }

    pManager->tempoScaleInterpolator.targetValue = volume;

    if (frames == 0) {
        s32 product = (s16)(pManager->tempo >> 16) * volume;

        pManager->tempoScaleInterpolator.counter = 0;
        pManager->tempoScaleInterpolator.currentValue = volume << 16;
        pManager->tickRate = product;
    } else {
        delta = (volume << 16) - pManager->tempoScaleInterpolator.currentValue;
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
        unk_SoundSetFlagsOnActiveVoices(SOUND_STATUS_VOLUME_CHANGE, pManager);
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

void SoundFadeAudioManagerInterpolator7c(AudioManager* pManager, s16 volume, s32 frames) {
    s32 delta;

    pManager->noteInterpolator.targetValue = volume << 8;

    if (frames == 0) {
        pManager->noteInterpolator.currentValue = volume << 24;
        pManager->noteInterpolator.counter = 0;
        unk_SoundSetFlagsOnActiveVoices(SOUND_STATUS_PLAYING_NTOE, pManager);
    } else {
        delta = (volume << 16) - (pManager->noteInterpolator.currentValue >> 8);
        if (delta != 0) {
            pManager->noteInterpolator.counter = frames;
            pManager->noteInterpolator.stepIncrement = (delta / frames) << 8;
        }
    }
}

void SoundFadeAudioManagerInterpolator88(AudioManager* pManager, s16 volume, s32 frames) {
    s32 delta;

    pManager->panInterpolator.targetValue = volume << 8;

    if (frames == 0) {
        pManager->panInterpolator.currentValue = volume << 24;
        pManager->panInterpolator.counter = 0;
        unk_SoundSetFlagsOnActiveVoices(SOUND_STATUS_VOLUME_CHANGE, pManager);
    } else {
        delta = (volume << 16) - (pManager->panInterpolator.currentValue >> 8);
        if (delta != 0) {
            pManager->panInterpolator.counter = frames;
            pManager->panInterpolator.stepIncrement = (delta / frames) << 8;
        }
    }
}

void SoundActivateAudioManager(AudioManager* pManager) {
    DisableEvent(g_unk_SoundEvent);

    if (g_SoundControlFlags & SOUND_CTL_FLAG_REVERB_ENABLED) {
        SoundSetReverbModeWithAllocation(pManager->reverbType, pManager->reverbDepth, pManager->reverbDelay, pManager->reverbFeedback);
    }

    SoundSetFlagsOnActiveVoices(pManager, 0xFFFF);
    SoundSetElementsStatusFlag1(pManager);
    pManager->flags = (pManager->flags & ~SOUND_MANAGER_FLAG_NEEDS_ACTIVATION) | SOUND_MANAGER_FLAG_PLAYING;
    EnableEvent(g_unk_SoundEvent);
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

void SoundSetAudioManagerUnk1B(AudioManager* pManager, u8 value) {
    pManager->unk_0x1b = value;
}

// The play-time record SoundGetAudioManagerPlayTime fills.
typedef struct {
    /* 0x0 */ u32 playTicks;
    /* 0x4 */ u16 unk4; // total - field * 240
    /* 0x6 */ u16 unk6; // field - index * 60
    /* 0x8 */ u16 unk8; // index
} SoundPlayTime; // Size: 0xA

void SoundGetAudioManagerPlayTime(AudioManager* pManager, SoundPlayTime* pOut) {
    u32 total = (u32)pManager->playTime >> 8;
    u32 field = total / SOUND_TIMER_TICKS_PER_SECOND;
    u32 index = field / SOUND_SECONDS_PER_MINUTE;

    pOut->playTicks = pManager->playTicks;
    pOut->unk4 = total - field * SOUND_TIMER_TICKS_PER_SECOND;
    pOut->unk6 = field - index * SOUND_SECONDS_PER_MINUTE;
    pOut->unk8 = index;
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

// Header of an in-memory sequence file, reached through AudioManager::pSeqHeader.
typedef struct {
    /* 0x00 */ u8 unk00[0x10];
    /* 0x10 */ u16 unk10;
    /* 0x12 */ u16 unk12;
    /* 0x14 */ u8 elementCount;
    /* 0x15 */ u8 unk15;
    /* 0x16 */ u16 unk16;
    /* 0x18 */ u16 unk18;
    /* 0x1A */ u8 unk1A;
    /* 0x1B */ u8 unk1B;
    /* 0x1C */ u8 unk1C;
    /* 0x1D */ u8 unk1D;
    /* 0x1E */ u16 unk1E;
} SoundSeqHeader; // Size: 0x20

s32 SoundGetAudioManagerSeqOffsetPointer(AudioManager* pManager) {
    AudioManager* pCurrent = g_SoundAudioManagerListHead;
    s32 result;

    if (pManager != NULL) {
        while (pCurrent != NULL && pCurrent != pManager) {
            pCurrent = pCurrent->next;
        }
    }

    if (pCurrent != NULL) {
        SoundSeqHeader* pSeq = (SoundSeqHeader*)pCurrent->pSeqHeader;

        result = pSeq->unk1E + (s32)pSeq;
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

    DisableEvent(g_unk_SoundEvent);
    size = SoundCalculateAudioManagerSize(pManager->elementCount);
    if (pManager->pBackup == NULL) {
        pCopy = SoundHeapAllocate(size);
    }
    if (pCopy == NULL) {
        EnableEvent(g_unk_SoundEvent);
        return;
    }

    pManager->flags |= SOUND_MANAGER_FLAG_BACKUP_SAVED;
    pManager->pBackup = pCopy;
    SoundHeapSetBlockMemory(pCopy, pManager, size);
    pCopy->next = NULL;
    pCopy->pBackup = NULL;
    pManager->restoreTicks = 0;
    EnableEvent(g_unk_SoundEvent);
}

void SoundRestoreAudioManagerBackup(AudioManager* pManager) {
    s32 savedValue;

    if (pManager->pBackup != NULL && (pManager->flags & SOUND_MANAGER_FLAG_BACKUP_SAVED)) {
        DisableEvent(g_unk_SoundEvent);
        SoundReleaseAllVoices(pManager);
        savedValue = pManager->playTicks;
        SoundCopyAudioManagerData(pManager, pManager->pBackup);
        pManager->restoreTicks = savedValue;
        SoundSetFlagsOnActiveVoices(pManager, 0xFFFF);
        SoundSetElementsStatusFlag1(pManager);
        EnableEvent(g_unk_SoundEvent);
    }
}

void SoundSetAudioManagerMaxVolume(AudioManager* pManager, u16 volume) {
    s32 newVolume = SOUND_MANAGER_VOLUME_MAX;
    u_long event = g_unk_SoundEvent;

    pManager->flags |= SOUND_MANAGER_FLAG_STOP_PENDING;
    pManager->stopBar = volume;
    DisableEvent(event);
    SoundReleaseAllVoices(pManager);
    EnableEvent(g_unk_SoundEvent);
    pManager->tempoScaleInterpolator.targetValue = newVolume;
    pManager->tempoScaleInterpolator.counter = 0;
    pManager->tempoScaleInterpolator.currentValue = newVolume << 16;
    pManager->tickRate = (pManager->tempo >> 16) * newVolume;
}
/*
Attempt (87.10%, same size): every instruction is right; only the first eight are
ordered differently. The original schedules `lui/lw a0` (DisableEvent's argument)
before `sw ra`/`lhu`/`sh a1,30(pManager)`, gcc puts them after. Statement order of the
two field updates does not change it.
void SoundSetAudioManagerMaxVolume(AudioManager* pManager, u16 volume) {
    s32 newVolume = 0x7F00;

    pManager->flags |= 0x20;
    pManager->stopBar = volume;
    DisableEvent(g_unk_SoundEvent);
    SoundReleaseAllVoices(pManager);
    EnableEvent(g_unk_SoundEvent);
    pManager->tempoScaleInterpolator.targetValue = newVolume;
    pManager->tempoScaleInterpolator.counter = 0;
    pManager->tempoScaleInterpolator.currentValue = newVolume << 16;
    pManager->tickRate = (pManager->tempo >> 16) * newVolume;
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

void SoundCopyPercussionTable(AudioManager* pManager, AudioManager* pSrc) {
    u32* pTable;
    u32* pSlot;
    SoundPercussionEntry* pEntry;
    u16 mapOffset;
    u32 cnt;

    // the percussion map is the tail of the manager's heap block
    pTable = (u32*)((u8*)pManager + SoundCalculateAudioManagerSize(pSrc->elementCount));
    pManager->pPercussionData = (s32)pTable;
    // only the low 16 bits of unk_0x20 are the map's byte offset; the same field is a
    // 32-bit tick counter in SoundTimerInterruptHandler, so the width lives in this local
    mapOffset = pSrc->unk_0x20;
    pEntry = (SoundPercussionEntry*)((u8*)pSrc + mapOffset);
    cnt = pSrc->percussionCount;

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
    SoundSeqHeader* pSeq = (SoundSeqHeader*)pManager->pSeqHeader;
    s16 status;

    status = (s16)SoundUnkDebug0(pManager->pSeqHeader);
    if (status != 0) {
        SoundHandleError(SOUND_ERR_INVALID_SEQ_HEADER);
        return;
    }

    pManager->flags |= SOUND_MANAGER_FLAG_SEQUENCE_LOADED;
    pManager->unk_0x12 = pSeq->unk10;
    pManager->elementCount = pSeq->elementCount;
    pManager->sndId = pSeq->unk16;
    pManager->unk_0x18 = pSeq->unk18;
    pManager->reverbType = pSeq->unk1A;
    pManager->reverbDepth = pSeq->unk1B << 8;
    pManager->reverbDelay = pSeq->unk1C;
    pManager->reverbFeedback = pSeq->unk1D;

    if (g_SoundControlFlags & SOUND_CTL_FLAG_REVERB_ENABLED) {
        SoundSetReverbModeWithAllocation((s8)pManager->reverbType, pManager->reverbDepth, pManager->reverbDelay, pManager->reverbFeedback);
    }

    SoundInitializeAudioManager(pManager);
}

void SoundResetAudioManager(AudioManager* pManager) {
    pManager->flags = 2;
    pManager->unk_0x12 = 0x7FFF;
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
    manager->unk_0x1b = 0;
    manager->lowestLoopCount = 0;
    manager->beatCount = 0;
    manager->beatsPerBar = SOUND_DEFAULT_BEATS_PER_BAR;
    manager->tickCount = 1;
    manager->ticksPerBeat = SOUND_TICKS_PER_WHOLE_NOTE / SOUND_DEFAULT_BEAT_DIVISOR;
    manager->beatDivisor = SOUND_DEFAULT_BEAT_DIVISOR;
    manager->unk_0x3e = SOUND_DEFAULT_BEATS_PER_BAR;

    manager->tempoScaleInterpolator.currentValue = 0x01000000;
    manager->volumeInterpolator.currentValue = 0x7F000000;

    manager->tempo = 0x00660000;
    manager->tickRate = 0x6600;
    manager->playTime = 0;
    manager->playTicks = 0;
    manager->unk_0x20 = 0;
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

//----------------------------------------------------------------------------------------------------------------------
// PARKED round 564: 95.14% / 544 bytes / 136 insns = retail's EXACT size, 24 differing lines, all in the one
// store cluster after the flags walk. The whole residual is ONE cause, retail's schedule of that block: retail
// emits 'lhu v1,0x10(fp)' + 'addiu a0,s1,0x60' at the TOP of the cluster and stores the soundId 3 insns after its
// load, so v1 dies before the ip sum and the sum keeps v1; ours sinks 'sw v1,-0x28(s0)' to the END of the block
// (past the fourteen zero stores), so v1 stays live, the ip sum lands in v0, the envelopes pointer is born late
// and takes v1, and the zero-loop counter takes a0 instead of a1 (retail 'li a1,0x3' is in the flags-test delay
// slot, ours 'li a0,0x3' in the same slot). Store order in the source already matches retail's (requestFlags, then
// elementIndex, then soundId) and the load is already early, so nothing in the source order moves it.
// Measured dead on this body: a do { } while (0) around the whole cluster (94.22 / 62 lines - the caller-saved
// two-way lever reaches this pair the WRONG way, lever a-dead-if-else-block-flips-a-two-way-callee-saved-hand-out),
// 'u16 activeFlag' + a separate store (byte-identical to the ternary), declaration order of 'count'
// (byte-identical), aliveBits stored after the ternary (76.92 / 528 / 132), the u16-local and 'aliveBits |= bit'
// written last (both worse), and a preset screen on the 83.91 body (2.7.2-cdk 81.24, -O3 compile-failed, -G0
// 83.91, -O1 72.29) - the unit's gcc-2.6.0 is right. Rounds 496/506 closed the two real gaps that were here:
// naming 'u32 mute = pManager->muteFlags;' before 'bit = 1 << i;' (91.32, which is what puts retail's
// 'sw a2,0x10(sp)' in the beqz slot and makes retail RELOAD the active_flag halfword in '|= 4'), dropping the
// 'do { } while (0)' wrapper around the WDS lookup, storing sndId before pWds (93.19), and dropping the u32
// 'value' local so the soundId load and the ip sum share the short-lived v1 - and round 523 closed the lerp:
// 'pElement->active_flag = (bit & mute) ? 0x421 : 0x401;' (bit first) gives retail's 'and v0,v0,v1' instead of
// 'and v1,v1,v0', 94.99 -> 95.14. Do not re-enter below the soundId value's live range: it needs the store
// adjacent to its load, and every source-order knob for that is measured out.
// Round 583 re-measured the un-parked body: 95.14% / retail's exact 544 bytes / 136 insns / 24 differing
// lines, the same one cause. One new measurement, byte-identical: a `do { pElement->soundId = ...; } while (0);`
// around the load+store pair alone (2.6.0 keeps the label, round 523) does not pin it - consistent with
// h-a-do-while-wrap-helps-by-presence-not-granularity, i.e. the sink is sched2's and the barrier's granularity
// is not a knob. Do not re-enter without a way to make the store keep its source position.
// Round 627 re-measured the un-parked body: 95.14% / 544 bytes / 136 insns / 24 differing lines, the same one
// cause, and closed three more axes on it: the typed-struct spelling of the soundId load
// ('((SoundSeqHeader*)pSeqData)->unk10', round 496's sched2-re-rank lever) is byte-identical at 95.14; an
// 'AudioEnvelope* pEnvelopes = pElement->envelopes;' local for the zero loop, aimed at retail's EARLY
// 'addiu a0,s1,96' at cluster position 4, folds back into the same stream at 95.13 (the base is still the late
// $v1); and a do{}while(0) around the cluster's FIRST HALF only (status_flags..soundId) is 94.55 / 48 lines and
// mirrors the callee-saved pair (i $s3 / voice $s5), so the barrier is not direction-controlled on either half.
// Round 627 NEW BEST BODY (up from 24 differing lines): 544 bytes / 136 insns = retail's exact size, 12 differing
// lines (objdiff fuzzy 94.00, LOWER than the old body's 95.14 and the closer body by the lever
// a-three-way-rotation-is-closed-when-the-loser-needs-a-floor-log2-step's rule - read the line count and the retail
// map, not the percentage). Found by a 3-minute permuter run (base=525 best=400) from the old 24-line body: reading
// the script offset into a u16 local ('scriptOffset = *pScriptOffset;' placed between the durationBias and detune
// zero stores) and summing it ('ip = scriptOffset + (u32)pSeqData;') reproduces retail's LOOP BASE/COUNTER pair
// ('addiu a0,s1,96' + 'li a1,0x3', i.e. the envelope pointer in $a0 and the count in $a1) and keeps retail's
// 'sw v1,-40' + 'lhu v1,0(s3)' adjacency. Semantics are unchanged - nothing writes *pScriptOffset in the interval -
// and retail's own stream loads the offset early, so the local is likely the typed source. Residual, all one
// schedule: retail hoists 'lhu v1,16(s8)' + 'addiu a0,s1,96' to cluster positions 3-4 (ours keeps the soundId load at
// its source position and the store+load pair sits 8 slots late at the end of the zero run), plus the ip sum's
// operand order ('addu v1,s8,v1' vs 'addu v1,v1,s8', unmoved by writing 'scriptOffset + (u32)pSeqData').
// Measured dead on this body: moving the same local to the top of the cluster (30 lines / 94.90) and up to
// 'aliveBits |= bit' (135 insns / 540 bytes / 40 lines); earlier rounds already closed barriers, typed-struct
// spelling, the pEnvelopes local, declaration orders and the preset screen.
// Round 659 re-measure of the round-627 body: 94.00% / 544 bytes / 136 insns / 12 differing lines, unchanged - the
// park is live. One new measurement, byte-identical (12 lines, 94.00): the ip sum written base-first
// ('ip = (u32)pSeqData + scriptOffset;') compiles to the same 'addu v1,v1,s8', so the retail
// 'addu v1,s8,v1' is the local-alloc tie of lever b-a-dying-temp-result-is-tied-by-local-alloc, not a
// source-order question. Residual is one sched2 placement: retail hoists 'lhu v1,16(s8)' + 'addiu
// a0,s1,96' to cluster positions 3-4 and keeps the soundId store adjacent to its load, ours sinks the
// store+the scriptOffset load 8 slots to the end of the zero run. No park-budget left to re-open it.
// Round 683 NEW BEST body: 98.01% / 544 bytes / 136 insns (retail's exact size) / 6 differing lines, up from
// round 627/659's 94.00 / 12 lines. The axis that was missing: the script-offset read belongs at the TOP of the
// cluster, not between durationBias and detune, and the soundId load wants its own u16 local declared before
// requestFlags and stored after elementIndex ('soundId = *(u16*)(pSeqData + 0x10); pElement->requestFlags = 0x10;
// pElement->elementIndex = i; pElement->soundId = soundId; scriptOffset = *pScriptOffset;'). That re-creates
// retail's whole opening store order (status_flags, rampFlags, requestFlags, elementIndex, soundId, scriptOffset
// read, octave) AND puts the soundId value in $v1 exactly as retail does; the round-627 note's 'sink the store 8
// slots' residual is gone. Measured dead on the way here: the soundId local WITHOUT moving scriptOffset early
// (92.13 / 14 lines, the store still sinks), requestFlags before the soundId load (98.38 fuzzy but 8 lines: the
// load lands in $v0 and the requestFlags store slides under the load), and a 'AudioEnvelope* pEnvelopes' base for
// the zero loop (98.01 / 8 lines, the addiu just moves to s1+312).
// NAMED RESIDUAL, two scheduler placements plus one tie: (1) our 'addiu a0,s1,96' (zero-loop envelope base) sits at
// slot 0 of the merge block where retail puts it 5 slots later, after the soundId load - and retail's slot 0 is
// the 'li v0,0x10' for requestFlags, which ours emits 4 slots later instead. (2) 'addu v1,v1,s8' vs retail's
// 'addu v1,s8,v1' - round 659 already proved both source orders give the same 'addu v1,v1,s8', so it is the
// local-alloc tie of lever b-a-dying-temp-result-is-tied-by-local-alloc. All registers, the frame and every other
// instruction are retail's. PARKED 98.01%.
// Round 695 re-measure of the round-683 body: 98.01% / 544 bytes / 136 insns / 6 differing lines, unchanged - the park
// is live. One new measurement, byte-identical: the ip sum written as pointer arithmetic
// ('ip = (u32)(pSeqData + scriptOffset);') compiles to the same 'addu v1,v1,s8', so that row is the local-alloc tie and
// not a tree shape. Also re-measured dead: retail's requestFlags/elementIndex store order (elementIndex assigned first)
// is 97.93 / 8 lines - it fixes that store pair but pushes the addiu to slot 2 and the li to slot 6, further from
// retail's 5 and 3. The residual is only where the two hoisted words ('addiu a0,s1,96', 'li v0,0x10') are disposed of.
// Round 734 re-measure: 98.01% / 544 bytes / 136 insns / 6 differing lines, the three documented
// residuals unchanged (the addiu a0,s1,96 and li v0,0x10 dispositions and the addu operand tie), so the park is
// live. Nothing new attempted: rounds 450/463/552/561/583/604/627/637/659/683/695 measured the cluster orders,
// the barrier forms, the typed-struct spelling and the pEnvelopes local, and the two permuter runs are NONE.
/*
// PARK_LIVE: 98.01% 544 bytes / 136 insns, retail 544/136
void func_8003B424(AudioManager* pManager) {
    s32 count = pManager->elementCount;
    u8* pSeqData;
    AudioElement* pElement;
    u16* pScriptOffset;
    SoundWDSEntry* pWds;
    u16 soundId;
    u16 scriptOffset;
    u32 ip;
    u32 aliveBits;
    s32 bit;
    s32 i;
    s32 voice;
    s32 j;
    u32 mute;

    if (count == 0) {
        return;
    }

    pElement = pManager->elements;
    i = 0;
    voice = -1;
    aliveBits = 0;
    pSeqData = (u8*)pManager->pSeqHeader;
    pScriptOffset = (u16*)(pSeqData + 0x22);
    pWds = SoundFindWdsEntry(pManager->sndId);
    if (pWds == NULL) {
        pWds = g_SoundWdsLinkedList;
    }

    do {
        if (*pScriptOffset != 0) {
            mute = pManager->muteFlags;
            bit = 1 << i;
            aliveBits |= bit;
            pElement->active_flag = (bit & mute) ? 0x421 : 0x401;
            if (pManager->flags & 4) {
                pElement->active_flag |= 4;
            }

            pElement->status_flags = 0x170;
            pElement->rampFlags = 0;
            soundId = *(u16*)(pSeqData + 0x10);
            pElement->requestFlags = 0x10;
            pElement->elementIndex = i;
            pElement->soundId = soundId;
            scriptOffset = *pScriptOffset;
            pElement->octave = 0x3C;
            pElement->gateRatio = 0xF;
            pElement->loopIndex = 0xFFFF;
            pElement->volume = 0x6000;
            pElement->elementVolume = 0x7F000000;
            pElement->savedScriptIP = NULL;
            pElement->unk_0x1C = 0;
            pElement->loopCount = 0;
            pElement->unk_0x22 = 0;
            pElement->fermataDuration = 0;
            pElement->durationBias = 0;
            pElement->detune = 0;
            pElement->currentNote = 0;
            pElement->pan = 0x4000;
            pElement->slideFrames = 0;
            pElement->noteOffset = 0;
            pElement->volumeOffset = 0;
            pElement->panOffset = 0;
            pElement->voice_data.unkC = 0;
            pElement->voice_data.unkE = 0;
            pElement->activeEnvelopeMask = 0;
            ip = (u32)(pSeqData + scriptOffset);
            pElement->scriptStartIP = ip;
            pElement->pScriptIP = ip;

            for (j = NUM_VOICE_ENVELOPES - 1; j >= 0; j--) {
                pElement->envelopes[j].flags = 0;
            }

            pElement->sndId = (u8)pManager->sndId;
            pElement->pWds = (u32)pWds;
            if (pWds != NULL) {
                SoundApplyToneToElement(0, pElement);
            }
            pElement->voice_number = voice;
            pElement->voice_data.modeFlags = 0;
            pElement->voice_data.priority = 0x100;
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
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/sound", func_8003B424);

// Round 463 re-measure: 96.74%, retail's exact 748 bytes / 187 insns, the same 4 clusters and the
// same single cause (srl v0,s8,0xf against srl v0,v0,0x16). No new spelling attempted: lever
// d-combine-folds-through-any-intervening-statement measures that the fold survives copies,
// reorders and declaration changes, and its two named doors are both shut here - a different basic
// block would need a branch retail does not have (any branch between the two shifts changes bytes,
// so it is unspellable by construction, not by measurement), and an untracked value would need the
// volume to come from memory, i.e. a stack slot retail does not have. Clusters 2-4 stay downstream
// as round 450 proved.
// Round 450 re-measure: 96.74%, retail's exact 748 bytes / 187 insns, 8 differing
// lines in 4 clusters - unchanged, and the body is real (not a stale object).
// Cluster 1 is the wall (lever d-combine-folds-through-any-intervening-statement):
// retail srl v0,s8,0xf then andi v0,v0,1 reads the volume VARIABLE, every spelling
// here folds to srl v0,v0,0x16 off the mflo result.
// NEW this round, and the reason clusters 2-4 are not worth reordering: the fold is
// not register-neutral. Retail's first srl reads v0 and kills it; the folded form
// drags v0 (the mflo result) four bytes further, and that is exactly the live range
// competing for the later lhu t0,24(sp) (pan) / addiu a0,s1,96
// (&pElement->voice_data) placements and for the lbu v0,22(s2) slot near the loop
// latch. So clusters 2-4 are DOWNSTREAM of cluster 1, not independent statement-order
// differences: no reorder can close them while the fold stands.
// Also measured this round: -O1 67.76, -O3 compile-fails (cc1 rejects), so the unit's
// -O2 is the only level. Preset already ruled out in round 437 (cdk 94.57, 2.7.2
// 94.72 vs 2.6.0's 96.74) and two permuter runs are PERMUTER_NONE (base 190 best 190).
// Do not reopen without a new compiler.
// Round 552: NEW BEST 97.81% (was 96.74%), retail's exact 748 bytes / 187 insns, 8 -> 6 differing lines. Cluster 4 CLOSED by writing pElement->sndId = pSoundFile->sndId; BEFORE pElement->pWds = (u32)pWds; - the load lbu v0,22(s2) then sits before the sw as retail has it (statement order, no byte change). Residual now 3 relocations in one block plus the shift fold: (1) srl v0,s8,0xf vs srl v0,v0,0x16 (combine merges (x>>7)>>15 into x>>22; two permuter runs PERMUTER_NONE); (2) the &pElement->voice_data addiu a0,s1,96 which retail places immediately before the envelope zeroing loop and this body hoists ~30 insns earlier; (3) the pan reload lhu t0,24(sp) which retail places at that same point. Measured dead earlier: -O1 67.76, -O3 compile-fails, cdk 94.57, 2.7.2 94.72.
// Round 604 re-measure: 97.81% / retail's exact 748 bytes / 187 insns / 6 differing lines, unchanged, so the
// park is live and the residual is still exactly the three named items (the combine fold v0,v0,0x16 against
// s8,0xf, the hoisted addiu a0,s1,96 and the sunk lhu t0,24(sp)). Two independent readings now agree that item 1
// cannot be closed without moving the callee-saved hand-out, and that the hand-out trade is itself
// arithmetically contradicted by retail's own operands (retail has the 2-def shift-in-place body AND volume in
// the LAST callee-saved slot $s8, which the ref-count sort that our 2-def body feeds ranks first, $s6) - the
// same class as SoundSpuMemoryAllocateBlockAtAddress's inverted pair above, so treat this as a compiler-pseudo-set
// ceiling rather than a missing spelling. Do not reopen without a new compiler.
// Round 561: the shift fold (residual 1) IS closable, and the door is measured: combine folds (x>>7)>>15 into x>>22 only when the shift sits in an initializer or off a DIFFERENT variable; writing the product into volume and then shifting volume INTO ITSELF (volume = (s16)volume * volTable[i]; volume >>= 7;) keeps retail's srl v0,s8,0xf (cc1_probe on this unit's cc1 proves it, a2/b3 shapes). Measured in place: 95.79% / 748 / 187 - the fold closes but the extra definition of volume raises its allocno priority and permutes the top three callee-saved hand-out (volume s6, pWds s8, count s7 instead of retail's s8/s7/s6), 46 differing lines. The same split with an existing local as the product temp (value = mult; volume = value >> 7;) keeps the hand-out exactly and scores 96.34 / 16 lines, but the fold returns and the IP sum lands in v0 instead of v1. So residual 1 and the hand-out are ONE trade-off in global-alloc's ref-count sort, not two independent walls: the winning move is a spelling that gives volume a shift-in-place WITHOUT a second definition, or one that demotes volume's priority by one class in the split form. Residuals 2 and 3 (addiu a0,s1,96 hoisted, lhu t0,24(sp) sunk) are unchanged in every variant, so round 450's 'downstream of the fold' claim is wrong: they are independent sched2 placements.
// Round 637 re-measured the park (97.81 / 748 / 187 / 6 lines, unchanged) and the round-561 in-place door with the
// cast kept on the product (`volume = (u32)((s16)volume * tab); volume >>= 7;`): 97.20% / 748 / 187, fold closed
// (srl v0,s6,0xf) but 42 differing lines - the whole hand-out rotates one place (volume s6, pWds s8, count s7
// against retail's s8/s7/s6, prologue save order with it), i.e. the 3-def volume rises a priority class exactly
// as round 561 said. So the 6-line fold-open body stays the park. Nothing else moved: two permuter runs on this
// family are PERMUTER_NONE, and residuals 2/3 are sched2 placements that no statement order reached.
// Round 659 re-measure: 97.81% / retail's exact 748 bytes / 187 insns / 6 differing lines, unchanged - the park is
// live and the residual is still the three documented items. Size of each, for the next lane: item 1 is one
// instruction ('srl v0,v0,0x16' where retail has 'srl v0,s8,0xf'); items 2/3 are PLACEMENT shunts, not extra
// code - our 'addiu a0,s1,96' (envelope loop base) sits 2 slots BEFORE retail's and our 'lhu t0,24(sp)' (the
// pan stack argument) 5 slots AFTER retail's, both inside the same straight-line store run, i.e. sched2 only.
// Nothing new measured this round (no budget); the two measured doors on item 1 (in-place volume >>= 7 closes
// the fold and rotates the callee-saved hand-out, 42 lines; the split 'value = mult; volume = value >> 7;'
// keeps the hand-out and re-opens the fold) stand.
// Round 689 re-measure: 97.81% / 748 bytes / 187 insns / the same 6 lines, park live. One new door on item 1
// measured dead: reading the RAW parameter in the product ('volume = (u32)((s16)level * tab); volume >>= 7;',
// which gives volume 2 defs instead of round 561's 3) DOES keep the fold closed ('srl s7,s7,0x7' then
// 'srl v0,s7,0xf') but scores 97.12% / 748 / 187 with 40 differing lines - 'level' becomes its own pseudo and
// the hand-out rotates the other way (level s0, pWds s8, volume s7, count s6 against retail's volume s8, pWds
// s7, count s6, element s0). Item 1 stays a global-alloc hand-out trade under every spelling tried so far.
// Round 734 re-measure: 97.81% / retail's exact 748 bytes / 187 insns / the same 6 lines, park live.
// NEW measurement this round: putting the volume computation IN PLACE ON THE PARAMETER (signature
// "u32 volume" instead of "s32 level", the "u32 volume = level;" local deleted, and
// "volume = (s16)volume * *tab; volume >>= 7;") keeps the fold closed but scores 97.20% / 748 / 187 with 42
// differing lines - exactly round 637's rotated hand-out (volume s6, pWds s8, count s7 against retail's
// volume s8, pWds s7, count s6). So the 3-def trade is the parameter's too, not an artefact of the local:
// item 1 stays a global-alloc hand-out trade under every spelling tried (561/637/689/734).
/*
// PARK_LIVE: 97.81% 748 bytes / 187 insns, retail 748/187
void func_8003B644(s16 element, s32 soundId, s32 level, s16 pan) {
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
    u32 volume = level;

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

    volume = (u32)((s16)volume * *(u8*)((u8*)pSoundFile - (-pSoundFile->volumeTableOffset) + (soundId & 0xFFFF))) >> 7;
    if ((volume >> 15) & 1) {
        volume = 0x7FFF;
    }

    elementFlags = element >> 8;
    pScriptOffset = &pSoundFile->scriptOffsets[(soundId & 0xFFFF) * 2];
    pElement = &pManager->elements[element & 0xFF];
    count = g_SoundEffectElementPairCount;

    DisableEvent(g_unk_SoundEvent);

    do {
        pElement->soundId = soundId;
        pElement->startTick = g_SoundTimerTickCounter;
        pElement->requestFlags = elementFlags;

        if (*pScriptOffset != 0) {
            pManager->activeElementMask |= 1 << (u8)pElement->elementIndex;
            pElement->active_flag = 0x409;
            if (pSoundFile->flags & 0x1) {
                pElement->active_flag = 0x40B;
            }

            pElement->status_flags = 0x170;
            pElement->rampFlags = 0;
            value = (u32)pSoundFile + *pScriptOffset;
            pElement->octave = 0x3C;
            pElement->gateRatio = 0xF;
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
            pElement->elementVolume = 0x7F000000;
            pElement->slideFrames = 0;
            pElement->noteOffset = 0;
            pElement->volumeOffset = 0;
            pElement->panOffset = 0;
            pElement->voice_data.unkC = 0;
            pElement->voice_data.unkE = 0;
            pElement->activeEnvelopeMask = 0;
            pElement->pan = pan;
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
            pElement->voice_data.priority = 0x200;
            SoundAssignVoiceToChannelAndStop(&pElement->voice_data, pElement->voice_number);
        } else {
            pManager->activeElementMask &= ~(1 << (u8)pElement->elementIndex);
            pElement->active_flag = 0;
            SoundReleaseVoiceFromChannel(&pElement->voice_data, pElement->voice_number);
        }

        pScriptOffset++;
        pElement++;
    } while (--count != 0);

    pManager->flags |= 0x8000;
    EnableEvent(g_unk_SoundEvent);
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/sound", func_8003B644);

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
    AudioManager* temp;

    DisableEvent(g_unk_SoundEvent);
    temp = manager;
    manager->next = g_SoundAudioManagerListHead;
    g_SoundAudioManagerListHead = temp;
    EnableEvent(g_unk_SoundEvent);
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
    pCmd = nNextIndex * sizeof(SoundTransferCommand) + (u32)g_SoundTransferQueue;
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
        while (*(volatile u16*)&g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY) {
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
    pCmd = nNextIndex * sizeof(SoundTransferCommand) + (u32)g_SoundTransferQueue;
    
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
    g_SoundSpuIrqCallbackFn = func;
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

    func_8003E900();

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
            unk_SoundSetFlagsOnActiveVoices(SOUND_STATUS_VOLUME_CHANGE, pManager);
        }

        if (pManager->noteInterpolator.counter != 0) {
            SoundTickInterpolator(&pManager->noteInterpolator);
            unk_SoundSetFlagsOnActiveVoices(SOUND_STATUS_PLAYING_NTOE, pManager);
        }

        if (pManager->panInterpolator.counter != 0) {
            SoundTickInterpolator(&pManager->panInterpolator);
            unk_SoundSetFlagsOnActiveVoices(SOUND_STATUS_VOLUME_CHANGE, pManager);
        }

        pManager->unk_0x20++;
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
                    SoundTickTempoAndElementRamps(pManager, pElements, count);
                    func_8003C6E8(pManager, pElements, count);
                }

                if (cdVolume = pManager->activeElementMask != 0) {
                    pManager->playTicks++;
                    if (pManager->volumeInterpolator.currentValue == 0) {
                        SoundStopAudioManager(pManager);
                        pManager->flags |= SOUND_MANAGER_FLAG_NEEDS_ACTIVATION;
                    }

                    if ((u16)pManager->barCount == pManager->stopBar) {
                        pManager->flags &= ~SOUND_MANAGER_FLAG_STOP_PENDING;
                        SoundSetAudioManagerMasterVolumeWithFade(pManager, 0, 0);
                        pManager->stopBar = 0;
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
// `pFlags` holds &status_flags (the loop's offset-2 giv, $a0 in retail) and the volatile cast on the
// rampFlags store keeps reorg from sinking that store into the `bne` delay slot.
void SoundTickTempoAndElementRamps(AudioManager* pManager, AudioElement* pElement, u32 elementCount) {
    u16 activeFlags;
    s16 count = elementCount;
    u16 tickCounter = pManager->tempoFrames;
    u32 fermataTimer;
    s32 fermataTicks;
    s32 restTicks;
    u16 statusFlags;
    u16 elementFlags;
    u16* pFlags;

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
        pFlags = &pElement->status_flags;
        activeFlags = pElement->active_flag;
        if (activeFlags != 0) {
            fermataTimer = *(u32*)&pElement->fermataDuration;
            fermataTicks = fermataTimer & 0xFFFF;
            restTicks = fermataTimer >> 16;
            statusFlags = *pFlags;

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
                    if (!(elementFlags & 0x2)) {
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
                *(volatile u16*)(pFlags + 1) = elementFlags;
                if (--fermataTicks == 1) {
                    if (activeFlags & 0x1000) {
                        pElement->voice_data.releaseRate = 6;
                        pElement->voice_data.flags |= SOUND_VOICE_FLAG_RELEASE;
                    }
                }
                if (--restTicks == 0) {
                    pElement->active_flag |= SOUND_CHANNEL_REST_NOTE;
                    statusFlags |= SOUND_STATUS_REST_NOTE;
                }
                *(u32*)&pElement->fermataDuration = fermataTicks + (restTicks << 16);
            }
            *pFlags = statusFlags;
        }
        pElement++;
    } while (--count != 0);
}
// ROUND 553 re-park, best of this lane. 76.01% / 1440 bytes / 360 insns against retail's
// 1436 / 359 (ONE instruction long), 246 differing lines. Un-parked, compiled clean, re-measured
// (75.84 for this body without the width probe in item 2), so the number is live.
// WHAT IS RIGHT: the element loop, the note path, the gate/duration arithmetic, the envelope reset
// and the frame (0x48, s0-s8+ra) are instruction for instruction right.
// NAMED RESIDUAL, TWO CAUSES: (a) BLOCK ORDER in the scan loop. Retail places the handler block
// (.L8003C8A0), the clear-channel-mask block (.L8003C90C) and the 0x80/0x81 arms (.L8003C928/C93C)
// OUT OF LINE between the note path and .L8003C950, and makes the 0x90 arm a TAKEN branch to the
// shared latch (`bnez s1,.L8003CA48`); ours inlines those arms and re-emits the latch behind the
// 0x90 test, and that duplication IS the +1 instruction. (b) CALLEE-SAVED HAND-OUT: retail
// `li s7,1` / `li s8,0x90` and saves its parameters in the order s4(a0), s6(a2), s2(a1); ours has
// the two constants and the two saves swapped, and 51 of the 246 differing lines are only that
// rename. Declaration order of the locals, of the two `1`s (status_flags and envelope count) and of
// the pScript assignment were tried in rounds 442/429 and do not move it.
// NEW IN 553, do not re-derive:
//  1. The scan value that the 0x90/0x80/0x81/0xB0/0x99/0x9A chain compares is HImode canonicalised
//     from SImode - retail emits `sll v1,a2,0x10` in the loop tests' delay slots and
//     `sra v1,v1,0x10` at the loop top - so it was NOT born as a u8 local. That closes the round-442
//     `u8 cmd` / `s16 cmd` / `int cmd` question from the other side: no declaration of the script
//     byte produces that pair (measured 75.02 / 74.51 / folded respectively).
//  2. WIDTH PROBE, 0.17%: retail reads octave (0x66) with `lbu` although sound.h declares it u16,
//     and durationBias (0x60) with `lbu` + `sll 24`/`sra 24` although sound.h declares it s8. The
//     two cast reads in the body below are that probe, NOT a shipping spelling (75.84 -> 76.01).
//     That is FIELD evidence for a header round, and worth almost nothing on this function.
//  3. Preset is settled: gcc-2.7.2 74.47 and breaks already-matched neighbours, cdk rejects the
//     unit (cc1 exit 33). twins: none (twin_for.py). No jtbl and no dlabel in this stub, so it is
//     convertible once the C is right (convertible.py: no data owned).
// MEASURED DEAD on this body, do not repeat: `while (1) { if (cmd < 0x80) break; ... }` 48.89
// (reorders every block); `u8 note` 75.02; `u8 cmd` / `s16 cmd` 75.02 / 74.51; selector advance
// moved before the note add 75.53; `cmd == 0x80 || (cmd >= 0xB0 && cmd <= 0xB1)` merged 71.94;
// `*(volatile u16 *)&pElement->active_flag` at the second read 75.67; `s16 handlerIndex = cmd - 0x80`
// inside the else arm is identical to the cast; an explicit `continue` in the 0x90 arm is identical.
// ROUND 601 re-measured this body live: 76.01% / 1440 bytes / 360 insns (the note below is current).
// NEW, do not re-derive: the HImode canonicalisation of the scan value is UNREACHABLE from any
// spelling of a byte read into a local. `s16 cmd` (74.94) makes gcc move the value and compare the
// MOVE (`slti v0,v1,128`), so the raw `slti v0,a2,128` test retail has comes out wrong and still no
// `sll 16`/`sra 16`; `(s16)cmd` on each chain compare folds away completely (74.08, no extension
// emitted). gcc 2.6.0's nonzero_bits knows an `lbu` result is < 0x100, so every cast of it folds -
// retail's chain value must be an HImode pseudo gcc cannot bound. `tools/scripts/cc1_probe.sh`
// confirms the fold on a standalone loop in ~10 s, so this is a compiler-side wall, not a spelling.
// Also measured: a goto-shaped scan loop (`scan:`/`goto scanLatch`/`if (c) goto scan`, the loop.c
// no-hoist spelling) gives 73.47% / 345 insns - gcc drops the duplicated latch but loses the shared
// 0x80/0x81 arms' placement, so the do-while below stays.
// The semantic notes from earlier rounds still hold: the 0x80/0x81/0xB0-0xB1 arms set and clear
// 0x200 on ACTIVE_FLAG (element 0x0), not on status_flags; the script loop's continue test is
// `active_flag & 0x500`; the `cmd < 0x80` mark at the end sets/clears 0x1000 on active_flag;
// gateRatio is tested 0xF first and 0x10 second; the envelope loop reads flags once into a local.
// ROUND 638 measured this body live again and closed two of its differences, 76.01 -> 76.28%
// (246 -> 241 differing lines, 1444 bytes against retail's 1436, 361 insns against 359):
//  1. retail RELOADS active_flag for activeFlags (`lhu v0,0(s2)` ... `lhu s3,0(s2)`) while any plain
//     second read is cse'd into the branch's value. A volatile first read reproduces the reload
//     (probe spelling, not shipping C) - the realistic spelling is still unfound.
//  2. the note parser increments right after reading the selector: `selector = *pScript++;`
//     (retail's `addiu s1,s1,1` sits between the pitch-offset and duration table lookups).
// What remains is one cascade plus the two documented-unreachable sign-extend pairs (levers
// e-a-sign-extend-pair-implied-by-casts and e-a-sll16-sra15-index-pair-needs-an-unknown-sign-halfword,
// both written from this function): the handler index (retail `sll 16`/`sra 14`, ours `sll 2`) and
// durationBias (retail `lbu`+`sll 24`/`sra 24`, ours `lb`; the `(s8)(u8)` cast folds too, measured
// this round). The second is not fixable by a cast - see lever e-only-a-cast-around-the-shift.
// PARKED 76.28%.
// ROUND 639: the two 'compiler-side walls' above are a DECLARATION effect, not casts.
// Re-measured live, same body otherwise: s32 cmd (this park) 76.28 / 1444 B / 361 insns.
// s16 cmd 75.22 / 1468 / 367 - and it fixes what the casts could not: retail's 'li s7,0x1'
// appears (1 gets the lower saved reg) and BOTH HImode pairs come out, the handler index as
// addiu v0,a2,-0x80 / sll 16 / sra 14 and a sll 16 / sra 16 in the scan chain. It costs ~6
// extension insns elsewhere and drops 0x90 out of s8 (s8 is not even saved), so it is a
// starting point, not a win. s16 cmd + u8 note 74.26 / 1480 / 370; s32 cmd with a separate
// s16 for the scan chain only 74.87 / 1464 / 366; s32 selector 76.20 / 1440 / 360.
// NEXT ROUND: start from s16 cmd and fix what the extra extensions cost (the note-parser arm
// first), do not spend more casts. Unfixed in every variant: the prologue copies count (s6)
// after pElement (s2) where retail copies count first, and the note parser's selector comes
// out with an extra andi 0xff and no 'move' copy of the index.
// PARKED 76.28% (round 646 redo lane re-measured this body live: 1444 B / 361 insns against retail 1436 / 359).
// Four more declarations measured on this exact body, no new best:
//   s16 cmd                     75.22% / 1468 B / 367 insns (the HImode pairs do appear, as round 639 said)
//   u8 note (retail's andi)     75.32% / 1456 B / 364
//   s32 selector                76.20% / 1440 B / 360  <- SMALLEST: +1 insn only, so this is the resize base
//   do-while-0 after 'selector = *pScript++;'   76.28% / 1444 B / 361 - byte-identical to the body below
// ROOT CAUSE OF THE BYTE-COUNT GAP (new): retail keeps the chain's 0x80 / 0x81 constants in a3 / a1,
// loaded ONCE per chain entry (sll v1,a2,16 ; li a3,0x80 ; li a1,0x81 ; sra v1,v1,16, then beq v1,a3
// and beq v1,a1 are one insn each on every iteration), while every spelling here rematerialises them as
// li v0,0x80 ; beq a2,v0 ; li v0,0x81 ; beq a2,v0 (+2 insns). The other -1 is ours being SHORTER on the
// handler index (sll 2 against addiu / sll 16 / sra 14). With s32 selector the total is +1 insn, so
// fixing only those two constant loads makes the size exact; what would be left is register ties
// (retail s7=0x1 / s8=0x90, ours swapped) and the note parser's move a0,a1 index copy, which the s32
// selector spelling does not emit at all. NEXT ROUND: join that observation to the s16 body - the s16
// run is the only one that reproduces both HImode pairs AND retail's s7=0x1 tie.
// ROUND 657 completed that join and it does NOT pay off; measured live on this body:
//   s16 cmd + u8 selector        75.22% / 1468 B / 367 insns  <- prologue `li s7,0x1` now matches,
//     the handler index comes out addiu/sll 16/sra 14 and the script loop's `slti v0,a2,128` matches,
//     BUT the chain re-forms the HImode with a `move v1,a2` before every test instead of retail's
//     per-entry sll 16/sra 16, which is +6 insns on its own and also loses the shared 0x80-arm.
//   s16 cmd + s32 selector       75.14% / 1464 B / 366
//   s16 cmd, active_flag read non-volatile  75.03% / 1468 B / 367
//   u16 cmd                      73.48% / 1476 B / 369  (andi 0xffff per use, retail's is sra)
// CONCLUSION: the two constants are NOT a separate fix - `li a3,0x80` / `li a1,0x81` only exist
// because retail compares a HImode value, and loop.c then hoists them; the whole +2 is the same
// cause as the HImode pair, and the s16 body pays more for it than it gains. The residual is one
// construct: gcc 2.6.0 needs a chain `cmd` whose range it cannot bound (retail emits the sll/sra
// where ours proves 0..255 and emits a `move`), and no declaration of a value assigned from an
// `lbu` gives that. Keep the s32 body; this function needs a compiler-side idea, not a 10th lane.
// REDO LANE (this round): body re-measured live (76.28% / 1444 B / 361 insns, 241 differing lines),
// then the scan chain rewritten as a `switch (cmd) { case 0x90/0x80/0x81/0xB0/0xB1: ... default: }`
// to see whether gcc's balanced case tree would give retail's 0x90-first, 0x80, 0x81, B0-B1-range
// order and the loop.c-hoisted `li a3,0x80` / `li a1,0x81`: measured 49.46% / 1396 B / 349 insns.
// gcc 2.6.0 expands FIVE sparse case values to a 50-entry jump table (`la fp,$L763`,
// `sltu v0,v0,50`, `jr`), never a chain, so retail's chain is NOT a switch statement and the
// park's if/else-if order was already right. Do not retry a switch here.
// ROUND 687: THE CHAIN-COMPARE `sll 16`/`sra 16` PAIR IS REACHABLE - round 686's 'not a declaration
// question' is wrong, and the difference is the LOOP FORM, not the type. cc1_probe.sh on this unit's
// own cc1 (a standalone snippet) gives retail's chain verbatim for
//   s16 c;  c = *p++;  while (c >= 0x80) { ...; c = *p++; }
// i.e. `lbu` + raw `slt`/`bne` + `sll r,r,16` IN THE DELAY SLOT, then `li 0x90 / li 0x80 / li 0x81`
// hoisted before the head and `sra r,r,16` + one-insn compares at the head, and the widening again in
// the latch's delay slot. The `s16 cmd` parks measured a `move` per compare because they wrote the
// chain as a `do { } while ((cmd = *pScript) >= 0x80)`: with the test at the BOTTOM gcc keeps the
// HImode view in a move. Applying the while-at-top form to this body, measured live:
//   s16 cmd, chain `while ((cmd = *pScript) >= 0x80)`   48.47% / 1420 B / 355 insns - the chain comes
//     out retail's exactly (delay-slot `sll 3,6,16`, fp=0x90, li 0x80/0x81, `sra 3,3,16` head, latch
//     `sll 3,6,16`), but objdiff's fuzzy score FALLS from 76.28: the scan loop and note parser lose
//     their register homes (a2 -> v1/v6) and 239 lines differ against the park's 241, so the score is
//     not the judge here, the instruction diff is.
//   s32 cmd kept + a separate `s16 chainCmd` for the chain only  48.17% / 1416 B / 354 insns, frame
//     88 (vars= 32) instead of retail's 72 - the split spills, so the width has to be on the shared
//     local (same conclusion as round 639).
// NEXT ROUND: start from the s16 + while-at-top body (4 insns UNDER retail, chain exact) and recover
// the scan loop / note parser register homes, which is now the whole residual; do not re-park the s32
// body as the base. Both s16 variants measured this round also lose retail's `li s7,0x1` (s7 becomes
// 0x90 and s8 0x80).
// Body below is the 76.28% s32 cmd / u8 selector / s32 note spelling.
// ROUND 686 redo lane: re-measured live at 76.28% / 1444 B / 361 insns (retail 1436 / 359, 241 differing lines). Two more spellings measured, no new best:
//   s16 code (a SEPARATE HImode local for the chain compares, s32 cmd kept): 73.63% / 1460 B /
//     365 insns. gcc coalesces it back with cmd (the truncation is free) and still folds, so the
//     two-pseudo split is not the mechanism either.
//   s16 cmd (round 657's recommendation), re-measured in this exact file: 75.22% / 1468 B / 367.
// CORRECTION TO LEVER e-a-sign-extend-pair-implied-by-casts (its round-639 paragraph): with s16 cmd
// this body does NOT get retail's chain-compare sll/sra 16 pair. Read the generated .s: the 16/16
// pair it produces is the LENGTHS index (the same pair the s32 body already has, '(s16)(cmd-0x80)'),
// the handler index does gain retail's addiu/sll 16/sra 14, and every chain compare is a 'move'
// copy with a rematerialised li. So the only extension that s16 buys is the handler index, and it
// costs +6 elsewhere.
// SHARPEST FORM OF THE WALL (686): retail extends at three sites - chain compares (16/16 of the raw
// byte), handler index (addiu -0x80, 16/14) and lengths index (addiu -0x80, 16/16). The last two are
// explainable: '(s16)(cmd - 0x80)' has range -128..127, sign bit unknown, so gcc must extend. The
// chain-compare extension is of the RAW byte, whose sign bit gcc proves zero after any lbu, so NO
// declaration of a variable assigned from '*pScript' can produce it - the source compared a HImode
// value whose sign it could not bound, and this C has no such value. Not a switch (round 685: a
// 50-entry jump table), not a preset (2.7.2 74.47, cdk cc1 exit 33), no twin (twin_for). Keep the
// s32 body.
// ROUND 728 redo lane: this body measures 76.28% / 1444 B / 361 insns live (retail 1436 / 359). Its
// callee-saved homes ARE retail's for s0-s6 (pElement+2, pScript, pElement, activeFlags, pManager,
// noteStarted, count); only the two hoisted constants are swapped (retail s7=1 / fp=0x90, this body
// s7=0x90 / fp=1). Four spellings measured this round, none better:
//   u8 note (proves retail's note local is u8-width - it reproduces retail's 'andi a2,v0,0xff', which
//     feeds BOTH the percussion argument and 'note << 8'): 75.32% / 1456 / 364. gcc then homes the
//     local in a2 ('move a2,v0' + 'sb a2,99(s0)' where retail has a bare 'sb v0,99(s0)') and the
//     body grows 3 insns, so it lands on the wrong side of the tie.
//   u32 selector (for the u8 one): 76.20% / 1440 / 360 - removes this body's spurious
//     'andi v1,v1,0xff' (retail instead copies the index with 'move a0,a1') but loses elsewhere.
//   s16 cmd: 75.22% / 1468 / 367 (round 686's number reproduced); s16 cmd + u8 note: 74.26% / 1480.
//   the chain written 'while (cmd >= 0x80) { arms; cmd = *pScript; }' instead of do-while:
//     49.40% / 1400 / 350 insns - the do-while (test-at-bottom, assignment in the condition) is the
//     right form and must be kept.
//   AudioElement.durationBias declared u8 in include/system/sound.h with 'ticks = (s8)pElement->
//     durationBias + fermataDuration': no change at all (still 'lb' plus the extra bias copy), so the
//     header's signedness is not the lever; the header was left alone.
// WHERE THE RESIDUAL IS, per instruction: (1) the handler index - retail
//   'addiu v0,a2,-0x80; sll v0,v0,16; sra v0,v0,14' vs this body's 'addu v0,a2,-128; sll v0,v0,2'
//   (needs a HImode value, i.e. s16 cmd, which costs more than it buys); (2) the 0x90 arm duplicates
//   the loop-bottom test ('lbu a2,0(s1); slti; bnez; bne') - exactly the 2 insns this body is over;
//   (3) the durationBias block: retail 'lbu a2,0x5e; lhu v1,0x5a; sll 24; sra 24; addu a0' plus a
//   ticks copy 'addu a1,a0,zero', this body 'lb' plus a bias copy; (4) the gateRatio if-chain is laid
//   out in the opposite order (retail 'beq v1,v0' to the 0xF arm which sits after the 0x10 arm).
// (5) LARGEST ITEM, block order: retail puts the 0x80 / 0x81 / activeElementMask arm bodies OUT OF
//   LINE BEFORE the chain's loop head and shares a single latch (.L8003CA48); this body inlines the
//   arms with 'j's. That is why an LCS cannot align ~66 instructions of the chain at all, which is
//   most of the 76% - attack the block order, not the register allocation.
// PARKED 76.28% / 1444 B / 361 insns (retail 1436 / 359).
// ROUND 756 redo lane: re-measured this body live at exactly 76.28% / 1444 / 361, then ran the two
// recorded chain forms to settle the round-687 lead for good. THE s16 ROUTE IS CLOSED BY THE FRAME,
// NOT BY TASTE, and that is new and objective:
//   s16 cmd + chain 'while (cmd >= 0x80) { arms; cmd = *pScript; }' (round 687's body, rebuilt here
//     from scratch with the 0x99/0x9A arms restructured so no 'continue' skips the reload):
//     48.47% / 1420 B / 355 insns - reproduces round 687 exactly (chain verbatim: delay-slot
//     'sll 6,6,16', fp=0x90, 'sra 3,3,16' at the head, latch reload), BUT the frame grows to 88
//     (vars 32 vs retail's 16) because the HImode and SImode views of cmd are both live and gcc
//     spills four locals. Retail keeps the dual view in 72 bytes, so the dual view is not the C's
//     fault alone: this body carries MORE live values than retail did.
//   s32 cmd with the SAME while-at-top chain: 49.40% / 1400 B / 350 insns - the number round 728
//     recorded; 9 insns UNDER retail, so the do-while form (this body, +2) is much closer in size.
// NEXT ROUND, if anyone comes back: the s16 body is the only one with retail's chain, and it is
// short by 4 insns and over budget by 16 bytes of stack. Since its chain is right and its size is
// nearly right, the work is the SCAN loop's live set: this body declares length, selector, note,
// ticks, delta, gateTicks, i, next, envelopeFlags, activeFlags, noteStarted, pLoop, pEnvelope and
// an unused 'u32 spare[2]'; retail's 16-byte var area says its source held fewer live temporaries
// at once (note and length are the two most likely to be folded into their single use). Do not
// re-measure the switch form (round 685: 50-entry jump table), the separate s16 chain local
// (round 686: coalesces back), or the preset (2.7.2 74.47, cdk cc1 exit 33).
// ROUND 772 redo lane: re-measured this body live (76.28% / 1444 B / 361 insns, 241 differing lines)
// and measured ONE new chain form: the same arms written as
//   if (cmd >= 0x80) { for (;;) { arms; chainDone: cmd = *pScript; if (cmd < 0x80) break; } }
// with a `goto chainDone` from the 0x99/0x9A arms instead of the do-while condition. IDENTICAL
// output: 76.28% / 1444 B / 361 insns. So the extra dispatch block is NOT loop rotation of the
// preheader: gcc emits the 0x90 / 0x80 / 0x81 test block TWICE (once from the guard, once on the
// back edge) for both loop forms, while retail shares one head between the guard's fall-through
// (.L8003C968 -> sll16 / li a3 / li a1) and the latch (.L8003CA48 -> beqz -> .L8003C998).
// Two observations for whoever comes back: (a) that duplication plus retail's tighter slots (its
// `bnez s1,.L8003CA48` delay slot holds `slti v0,a2,0x80` on the reloaded byte, ours leaves nops)
// is the whole +2 instructions; (b) retail compares the SIGN-EXTENDED HImode (`beq v1,a3`), this
// body the raw byte (`bne a2,s7`), so the chain's `li a3,0x80` / `li a1,0x81` still follow from the
// HImode decision, as round 657 concluded. Body below unchanged.
/*
// PARK_LIVE: 76.28% 1444 bytes / 361 insns, retail 1436/359
void func_8003C6E8(AudioManager* pManager, AudioElement* pElement, s32 count) {
    u8* pScript;
    AudioLoop* pLoop;
    AudioEnvelope* pEnvelope;
    u32 activeFlags;
    s32 noteStarted;
    s32 cmd;
    u8 selector;
    s32 note;
    u8 length;
    u16 envelopeFlags;
    s32 ticks;
    s32 delta;
    u16 gateTicks;
    s32 i;
    s32 next;
    u32 spare[2];

    do {
        if (*(volatile u16*)&pElement->active_flag != 0) {
            if (pElement->fermataDuration == 0) {
                noteStarted = 0;
                activeFlags = pElement->active_flag;
                pScript = (u8*)pElement->pScriptIP;
                pElement->active_flag = activeFlags & ~0x700;

                for (;;) {
                    cmd = *pScript++;
                    if (cmd < 0x80) {
                        if (!(pElement->active_flag & 0x8)) {
                            pElement->volume = cmd << 8;
                        }
                        pElement->status_flags |= SOUND_STATUS_VOLUME_CHANGE;

                        selector = *pScript++;
                        note = *(u8*)&pElement->octave + g_SoundNoteTypePitchOffsets[selector];
                        pElement->nextNote = note;

                        length = g_SoundNoteDefaultDurations[selector];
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
                            pElement->status_flags |= 1;
                        }
                        noteStarted = 1;

                        if (pElement->active_flag & SOUND_CHANNEL_CHANGE_INSTRUMENT) {
                            pElement->active_flag &= ~SOUND_CHANNEL_CHANGE_INSTRUMENT;
                            pElement->voice_data.flags = 0xFFFF;
                            pElement->status_flags |= SOUND_STATUS_VOLUME_CHANGE | SOUND_STATUS_PLAYING_NTOE;
                        }
                    } else {
                        pScript = g_SoundScriptHandlers[(s16)(cmd - 0x80)](pScript, pManager, pElement);
                        if (pElement->active_flag == 0) {
                            pManager->activeElementMask &= ~(1 << pElement->elementIndex);
                            break;
                        }
                    }

                    if (pElement->active_flag & (SOUND_CHANNEL_HOLD_NOTE | SOUND_CHANNEL_REST_NOTE)) {
                        break;
                    }
                }

                pElement->pScriptIP = (u32)pScript;

                if (pElement->active_flag != 0) {
                    if (pElement->active_flag & 0x800) {
                        pElement->active_flag |= 0x200;
                    }

                    pLoop = &pElement->loops[pElement->loopIndex];
                    cmd = *pScript;
                    if (cmd >= 0x80) {
                        do {
                            if (cmd == 0x90) {
                                pScript = pElement->savedScriptIP;
                                if (pScript == NULL) {
                                    break;
                                }
                            } else if (cmd == 0x80) {
                                pElement->active_flag &= ~SOUND_CHANNEL_NTOE;
                                break;
                            } else if (cmd == 0x81) {
                                pElement->active_flag |= SOUND_CHANNEL_NTOE;
                                break;
                            } else if (cmd >= 0xB0 && cmd <= 0xB1) {
                                pElement->active_flag &= ~SOUND_CHANNEL_NTOE;
                                break;
                            } else {
                                if (cmd == 0x99) {
                                    if (pLoop->count != 0) {
                                        pScript = pLoop->start;
                                        continue;
                                    }
                                    pLoop--;
                                }

                                if (cmd == 0x9A && pLoop->count == 0) {
                                    pScript = pLoop->end;
                                    pLoop--;
                                } else {
                                    pScript += g_SoundScriptCommandLengths[(s16)(cmd - 0x80)];
                                }
                            }
                        } while ((cmd = *pScript) >= 0x80);
                    }
                    if (cmd < 0x80) {
                        pElement->active_flag |= 0x1000;
                    } else {
                        pElement->active_flag &= ~0x1000;
                    }

                    ticks = (s8)*(u8*)&pElement->durationBias + pElement->fermataDuration;
                    if ((s16)ticks <= 0) {
                        ticks = pElement->fermataDuration + ticks;
                        pElement->durationBias = pElement->durationBias + (u8)pElement->fermataDuration;
                    }

                    if (pElement->active_flag & 0x600) {
                        gateTicks = 0x7FFF;
                    } else if (pElement->gateRatio == 0xF) {
                        gateTicks = ticks - 1;
                    } else if (pElement->gateRatio == 0x10) {
                        gateTicks = ticks;
                    } else {
                        gateTicks = (u32)((s16)ticks * pElement->gateRatio) >> 4;
                        if (gateTicks == 0) {
                            gateTicks = 1;
                        }
                    }

                    *(u32*)&pElement->fermataDuration = (s16)ticks + (gateTicks << 16);

                    if (noteStarted != 0) {
                        if (pElement->rampFlags & 0x4) {
                            delta = (pElement->nextNote - pElement->currentNote) << 24;
                            if (delta != 0) {
                                pElement->rampFlags |= 0x1;
                                pElement->noteFrames = pElement->slideFrames;
                                pElement->note = ((pElement->currentNote << 8) + pElement->detune + pElement->toneTune) << 16;
                                pElement->noteStep = delta / pElement->slideFrames;
                            }
                        }

                        pElement->currentNote = pElement->nextNote;

                        if (pElement->rampFlags & 0x100) {
                            pElement->elementVolumeFrames = pElement->ramp.counter;
                            pElement->elementVolumeStep = pElement->ramp.step;
                            pElement->elementVolume = pElement->ramp.target << 16;
                            pElement->rampFlags |= 0x8;
                        }

                        pEnvelope = pElement->envelopes;
                        for (i = NUM_VOICE_ENVELOPES; i != 0; i--) {
                            envelopeFlags = pEnvelope->flags;
                            if ((envelopeFlags & 3) == 3) {
                                pEnvelope->value = 0;
                                pEnvelope->count = 1;
                                pEnvelope->delayCount = pEnvelope->delayReload;
                                pEnvelope->rampLevel = pEnvelope->rampStep;
                                pElement->status_flags |= SOUND_STATUS_VOLUME_CHANGE;
                                pEnvelope->flags = envelopeFlags & ~0xC;
                            }
                            pEnvelope++;
                        }
                    }
                }
            }
        }

        pElement++;
        next = count - 1;
        count = next;
    } while ((s16)next != 0);
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/sound", func_8003C6E8);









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

    if (value == pAudioManager->unk_0x1b) {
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

u8* SoundScriptSetManagerUnk32And34(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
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
    u8* pResult = pScript;

    if (pLoop->count == 0) {
        pResult = pLoop->end;
        pAudioElements->octave = pLoop->endOctave;
        pAudioElements->loopIndex--;
    }

    return pResult;
}

u8* SoundScriptSendCommandByIdWithLevels(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    // the callee shifts both up by 8, i.e. SOUND_MANAGER_VOLUME_MAX and SOUND_PAN_CENTER
    SoundSendCommandByIdWithLevels(pScript[0] | (pScript[1] << 8), SOUND_MANAGER_VOLUME_MAX >> 8, SOUND_PAN_CENTER >> 8);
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
    unk_SoundSetFlagsOnActiveVoices(SOUND_STATUS_VOLUME_CHANGE, pAudioManager);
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

u8* SoundScriptSetUnk62(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->gateRatio = *pScript;
    return pScript + 1;
}

u8* SoundScriptSetVoice(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 note;

    note = *pScript++;

    if (note < 25) {
        SoundReleaseVoiceFromChannel(&pAudioElements->voice_data, pAudioElements->voice_number);
        SoundAssignVoiceToChannelAndStop(&pAudioElements->voice_data, pAudioElements->voice_number = note);
    }

    return pScript;
}

u8* SoundScriptSetTone(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    SoundApplyToneToElement(*pScript++, pAudioElements);
    return pScript;
}

u8* SoundScriptAddUnk60(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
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
    pAudioElements->active_flag |= 0x800;
    return pScript;
}

u8* SoundScriptClearActiveFlag800(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->active_flag &= ~0x800;
    return pScript;
}

u8* SoundScriptSetVoiceFlags1000AndMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    if (pAudioElements->voice_number & 0x1) {
        pAudioElements->voice_data.flags |= 0x1000;
        pAudioElements->voice_data.modeFlags |= SOUND_VOICE_MODE_PITCH_MODULATION;
    }

    return pScript;
}

u8* SoundScriptSetVoiceFlags1000ClearMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    if (pAudioElements->voice_number & 0x1) {
        pAudioElements->voice_data.flags |= 0x1000;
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
    if (pAudioManager->flags & 0x6) {
        if ((g_SoundControlFlags & 0x2000) == 0) {
            return pScript;
        }
        if (pAudioElements->active_flag & 0x2) {
            // redundant test: the two returns are what puts the return value in this branch's delay slot
            if (pAudioManager != NULL) {
                return pScript;
            }
            return pScript;
        }
    }

    pAudioElements->voice_data.flags |= 0x4000;
    pAudioElements->voice_data.modeFlags |= SOUND_VOICE_MODE_REVERB;
    return pScript;
}

u8* SoundScriptSetVoiceFlags4000ClearMode(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->voice_data.flags |= 0x4000;
    pAudioElements->voice_data.modeFlags &= ~SOUND_VOICE_MODE_REVERB;
    return pScript;
}

int SoundScriptSkip3(int arg0) {
    return arg0 + 3;
}

s32 SoundScriptNop(s32 arg0) {
    return arg0;
}

s32 SoundScriptNop2(s32 arg0) {
    return arg0;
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

u8* SoundScriptSetUnk6E(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s16 temp = (s8)*pScript << 5;
    pAudioElements->detune = temp;
    pAudioElements->status_flags |= SOUND_STATUS_PLAYING_NTOE;
    return pScript + 1;
}

u8* SoundScriptAddUnk6E(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->detune += (s8)*pScript << 5;
    pAudioElements->status_flags |= SOUND_STATUS_PLAYING_NTOE;
    return pScript + 1;
}

u8* SoundScriptAddUnk6EFine(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->detune += (s8)*pScript << 3;
    pAudioElements->status_flags |= SOUND_STATUS_PLAYING_NTOE;
    return pScript + 1;
}

u8* SoundScriptAddUnk6EWord(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->detune += pScript[1] + ((s8)pScript[0] << 8);
    pAudioElements->status_flags |= SOUND_STATUS_PLAYING_NTOE;
    return pScript + 2;
}

u8* SoundScriptSetUnk84Ramp(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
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
    pAudioElements->rampFlags ^= 0x2;
    return pScript;
}

u8* SoundScriptClearUnk04Bit1(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->rampFlags &= ~SOUND_RAMP_FLAG_NOTE;
    return pScript;
}

u8* SoundScriptSetUnk70(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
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
    s32 note = (s8)pScript[1];
    s16 velocity = pScript[0];
    s32 unk16;

    if (note != 0) {
        if (velocity != 0) {
            // the note offset squared with its sign kept: the pitch curve
            if (note < 0) {
                note = note * -note;
            } else {
                note = note * note;
            }
            velocity = velocity + ((s16)velocity * (s16)velocity) / 64;
            pAudioElements->envelopes[0].delta = SoundCalculateEnvelopeDelta(note << 14, velocity, 3);
            pAudioElements->envelopes[0].reload = velocity;
            unk16 = pScript[2] << 2;
            pAudioElements->envelopes[0].rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pAudioElements->envelopes[0].pStepHandler = (undefined32)SoundEnvelopeStepTriangleHalfRate;
            pAudioElements->envelopes[0].handlerIndex = 3;
            pAudioElements->envelopes[0].flags = 3;
            pAudioElements->envelopes[0].target = 0;
            pAudioElements->envelopes[0].delayReload = unk16;
            pAudioElements->activeEnvelopeMask |= 0x1;
            SoundResetEnvelope(&pAudioElements->envelopes[0]);
        }
    }

    return pScript + 3;
}

// Round 478: re-measured 91.13% (268 bytes = retail's size, 67 insns both) -- twin port of
// SoundScriptSetTriangleEnvelope0 unchanged; the whole body including every store order and the
// sll/sra mult chain is retail's. Residual = ONE allocator decision: retail holds element in s1 /
// velocity s2 / index s3 (its ndi writes a2 and a 'move s3,a2' relocates index), this body gets
// index s1 / element s2 / velocity s3, which also pushes the arg copy into the jal delay slot
// (retail's slot holds the sra). -dl/-dg on the compiled unit: pScript 71 used 5/48, element 73
// 12/46, velocity 74 6/34 (2 bytes), mode 78 3/22 (1 byte), index 79 4/17, flags 97 2/2; local-alloc
// hands index s1 in this body and s3 in retail's. Tried this round, all 67 insns / 268 bytes:
// u8 index 87.51 (the andi wanders), flags-before-index 88.40 (confirmed the old measurement).
// Below 99, so no permuter run.
// Round 491: re-measured 91.13% (268 bytes = retail's size, 67 insns both) -- the twin port of
// SoundScriptSetTriangleEnvelope0 below; the whole body including every store order and the
// sll/sra mult chain is retail's. Residual = an allocator ROTATION of the five callee-saved values.
// Retail: pScript s4, flags s0, element s1, velocity s2, mode s3 (index reuses s3 after mode dies).
// This body: pScript s4, mode s0, index s1, element s2, velocity s3. -dl on it: 73 element 12 refs/46
// insns (3.13), 74 velocity 6/34 2 bytes (0.70), 78 mode 3/22 1 byte (0.27), 79 index 4/17 BLOCK-LOCAL
// (so local-alloc, not global-alloc, hands it s1); -dg order 90 75 73 74 71 78 with dispositions
// 71 in 20, 73 in 18, 74 in 19, 78 in 16, 79 in 17. Retail's map needs flags (2 refs in 2 insns,
// quotient ~4) to be the first callee-saved candidate and index NOT to be a pseudo of its own.
// Measured this round, all 268 bytes / 67 insns: masking mode IN PLACE ('mode &= 0xF;' at the index
// site, no index variable) gives 90.52% with retail's EXACT prologue save order and element in s1 --
// residual is then velocity/mode swapped (s3/s2), the flags 'andi' scheduled one step earlier and
// 'move a2,s2' still in the jal slot where retail has the sra; 'flags' computed before a separate
// index re-confirmed at 88.40 (50 diff lines). So the next round should start from the in-place
// 'mode &= 0xF' body and attack the last mirrored pair, not from this one. Below 99, no permuter run.
// Round 512: the in-place 'mode &= 0xF' body (flags computed before the mask) measures 90.52% at
// retail's exact 268 bytes / 67 instructions with 30 differing lines and retail's EXACT prologue
// save order (sw s4, sw s1, sw ra, sw s3, sw s2, sw s0), element in s1, flags in s0 and pScript in
// s4 all retail's. Judge this family by the differing-line count, not the percentage: the older
// 's32 index = mode & 0xF' body reads 91.13% with 50 differing lines and element in s2.
// Residual = ONE adjacent pair in the global-alloc priority list. Retail keeps velocity in s2 and
// mode in s3; this body mirrors them (velocity s3, mode s2), and that also pushes the flags 'andi'
// one slot early (retail's bgez-a1 slot holds 'sll a0,a0,0xe') and puts the call-arg copy in the
// jal slot where retail has the sra. Retail's 'andi a2,s3,0xf' + 'move s3,a2' is index's own copy
// into mode's dead register, i.e. retail keeps index a SEPARATE pseudo (what the 91.13% body does,
// and that body then coalesces the two back into one register), so no single body is both.
// cc1 -da -dl -dg on this body: '6 regs to allocate: 89 77 73 75 76 71', dispositions
// 71 in 20 (s4), 73 in 17 (s1), 75 in 18 (s2), 76 in 19 (s3), and 94/113/119/122 all in 16 -- s0 is
// taken by LOCAL-alloc (the flags chain) exactly as in retail, so only the callee-saved hand-out
// matters. Pseudos: 73 element 12 refs / 46 insns, 76 velocity 6 / 33 (2 bytes), 75 masked mode
// 7 / 25 (1 byte). The hand-out follows the printed list order (73->17, 75->18, 76->19, 71->20), so
// the fix is velocity ahead of masked mode, i.e. velocity's allocno quotient above mode's.
// Measured this round, all 268 bytes / 67 insns: 's32 mode' byte-identical, 'velocity += ...'
// byte-identical, mode declared first and assigned late 87.66% / 32 lines. Below 99, no permuter run.
// Round 587 re-measured the in-place 'mode &= 0xF' body at 90.52% / 268 bytes / 67 insns / 30
// differing lines (retail's exact size). Residual unchanged and single: velocity and masked mode
// are MIRRORED (retail velocity $s2 / mode $s3; this body velocity $s3 / mode $s2), with element
// $s1, flags $s0 and pScript $s4 all retail's. Read as a -dl quotient, velocity is 6 refs / 33
// insns against masked mode 7 refs / 25: velocity needs a live range of 21 insns or fewer (its lbu
// def and the 'sh s2,234(s1)' reload pin 33) or an eighth reference (one instruction retail does
// not have), so the pair closes on the arithmetic. Newly measured this round, all 268 bytes / 67
// insns: 's32 rateMask = mode & 0x10; mode &= 0xF; flags = (rateMask == 0) * 2;' is byte-identical
// to the in-place flags line, and the separate-'index' body ('index = mode & 0xF;' used at the
// call and at both post-call sites) re-measures 88.40% / 50 differing lines with element pushed to
// $s2 and index to $s1 - i.e. the body that does emit retail's 'andi a2,s3,0xf' + 'move s3,a2'
// triple pays element's register for it. Below 99, no permuter run.
// Round 629 re-measured the un-parked body: 90.52% / 268 bytes (retail's exact size) / 67 insns / 30 differing lines, the volume-$s3 / mode-$s2 mirror of the E04C body. Same family, same named residual, and round 629's own -da -dl -dg read on func_8003E04C pins it: volume's quotient (3846) is under mode's (4666) and retail's stream fixes both ref and live-length counts, so no spelling moves the pair; below 99%, no permuter run.
// Round 648 re-measured the un-parked body: 90.52% / retail's exact 268 bytes / 67 insns / 30
// differing lines, i.e. rounds 512/587/629 exactly. Residual is still ONE mirrored pair in the
// callee-saved hand-out (retail velocity $s2 / masked mode $s3; this body velocity $s3 / mode $s2)
// with element $s1, flags $s0 and pScript $s4 all retail's. Newly measured this round on THIS
// function: the DD24-style separate-index body ('rateMask = mode & 0x10; index = mode & 0xF;
// flags = (rateMask == 0) * 2;' with index at all three uses) = 91.24% / 268 bytes / 67 insns but
// 50 differing lines: it does emit retail's 'andi a2,s3,0xf' shape yet index takes $s1 by
// preference and pushes element to $s2, so the in-place body stays the closer one. The family's
// -da/-dl/-dg evidence (rounds 497/512/629) pins the mirror: the instruction stream fixes both the
// reference counts and the live lengths, and the separate-index spelling that fixes the quota order
// re-coalesces index onto mode's register. Below 99%, no permuter run.
// Round 668 re-measured the in-place body: 90.52% / retail exact 268 bytes / 67 insns / 30
// differing lines (rounds 512/587/629/648 again). Residual is still ONE mirrored callee-saved
// pair (retail velocity $s2 / masked mode $s3; this body velocity $s3 / mode $s2) with element
// $s1, flags $s0, pScript $s4 all retail's, plus the three ordering symptoms that follow it
// (retail's div delay slot holds sll a0,a0,0xe, this body's holds andi s0,s2,0x10; the
// addiu a0,s1,0xD8 and the jal-slot copy also move). ROUND-668 HINT TESTED, DOES NOT MOVE THIS
// ONE: hoisting the call argument shift to its own statement before the flags line (note <<= 14
// then SoundCalculateEnvelopeDelta(note, velocity, mode)) compiles BYTE-IDENTICAL to the inline
// form -- 90.52% / 30 lines -- so gcc 2.6.0 places that shift regardless of source order.
// Also re-measured: the s32-index separate-mask body 91.24% but 50 differing lines (element
// pushed to $s2), so the in-place body stays the closer one. gcc-2.7.2-cdk -O2 -G8 = 58.84, the
// preset is not the answer. Below 99%, no permuter run.
// Round 668 arithmetic on the lever's key (floor_log2(refs)*refs/live_length, lever
// a-global-allocno-priority-is): velocity 2*6/33 = 0.36 against masked mode 2*7/25 = 0.56, so the
// pair flips only if masked mode's live range reaches 39 insns (its def-to-last-use span is 20,
// both ends pinned by retail's own andi and sb) or velocity gains two references (two
// instructions retail does not have). QUOTIENT-CLOSED, do not spend a lane on spellings.
// Round 688 re-measured the un-parked in-place body: 90.52% / retail's exact 268 bytes / 67 insns /
// 30 differing lines (rounds 512/587/629/648/668 again), so the note is not stale. Three spellings
// measured this round, none better, all 268-or-more bytes: 's32 velocity' (the wider home that
// would explain retail's un-truncated 'move s2,a1') is 86.37% / 268 / 67 insns / 54 lines - the
// sll/sra mult chain survives but the write-back moves; dropping the raw-mode local and re-reading
// 'pScript[2] & 0xF' at the mask sites so the masked value is first formed in the CALL ARG register
// (which is what retail's 'andi a2,s3,0xf' + 'move s3,a2' looks like) is 81.82% / 280 bytes / 70
// insns - gcc 2.6.0's cse does NOT merge the three '& 0xF' across the call, so each use gets its own
// andi, and 'mode = pScript[2] & 0xF' with the 0x10 test re-reading pScript[2] is 81.84% / 276 / 69.
// So the masked value is a single source-level local in retail too; the residual stays the one
// mirrored pair above. Parked 90.52%.
// Round 716: NEW BEST 93.51% / 268 bytes (retail's exact size) / 67 insns / 28 differing lines - the DD24 family note's port (split rateMask + pEnvelope local + in-place mode mask) applied here replaces the old direct-store park (90.52 / 30 lines). Residual is the family's ONE mirrored callee-saved pair, unchanged: retail velocity $s2 / masked mode $s3, ours velocity $s3 / mode $s2, and the three symptoms that follow it (retail's bgez slot holds sll a0,a0,0xe, ours schedules andi s0,s2,0x10 there; retail forms the masked value in the call-arg register then copies it home, andi a2,s3,0xf + move s3,a2, ours masks in place and copies in the jal slot). No new axis attempted: rounds 512/587/629/648/668/688 measured the quotient closure on this exact body (mode 7 refs / 30 insns = 0.467 against velocity 5 / 26 = 0.385, both pinned by retail's own 67-instruction stream), and the split-index body that fixes the quota order re-coalesces the index onto mode's register (91.24 / 50 lines here). Parked 93.51%. 
// Round 725 re-measured the un-parked in-place body: 93.51% / 268 bytes / 67 insns / 28 differing lines (round 716's
// number, so the note is not stale). Two NEW spellings measured, neither better: (1) a QI split index ('u8 index;'
// assigned 'index = mode & 0xF;' and used at all three sites, i.e. round 716's s32 split rendered narrow so the dead
// raw mode lets index reuse its register) is 90.42% / 268 bytes / 67 insns / 52 lines - it DOES emit retail's
// andi a2,s3,0xf shape, but index takes $s1 and pushes element to $s2, exactly as the s32 split does; (2) 's32 mode'
// instead of 'u8 mode' is BYTE-IDENTICAL to the QI body (93.51 / 268 / 67 / 28, same stream including the in-place
// andi s2,s2,0xf plus the jal-slot 'move a2,s2'), so the QI pseudo is not what decides how the masked value is formed.
// Residual stays the family's ONE mirrored callee-saved pair (retail velocity $s2 / masked mode $s3, ours the mirror)
// with element $s1, flags $s0 and pScript $s4 already retail's; quotient-closed, no permuter below 99%. PARKED 93.51%.
// Round 745: re-measured 93.51% / 268 bytes (retail's exact size) / 67 insns / 28 differing lines, so round 716's park is not stale. ONE new axis measured and dead: the split-copy spelling ('maskedMode = mode & 0xF; mode = maskedMode;' with maskedMode as the call arg and mode at the two post-call sites) is BYTE-IDENTICAL (93.51 / 268 / 67 / 28) because cse copy-propagates the copy, so cc1 sees one in-place pseudo again. That measurement also pins WHY the pair mirrors: retail's mode HOME carries 5 refs (lbu def, andi read, copy def, sll read, sb read) with the masked value as a 2-ref block-local temp that local-alloc puts in a2 and copies home BEFORE the jal (andi a2,s3,0xf + addu s3,a2), so with 5 = 5 refs the tie goes to velocity's lower allocno number and velocity takes s2; our in-place andi makes mode one 7-ref pseudo and mode wins s2 instead. Any two-variable spelling that keeps the masked value a separate pseudo keeps it live across the call, so it needs a third saved register and rotates element (the round-648/725 split-index bodies) - so the 5-ref mode home is unreachable from C on this compiler. PARKED 93.51%.
/*
// PARK_LIVE: 93.51% 268 bytes / 67 insns, retail 268/67
u8* func_8003D9A4(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s16 velocity = pScript[0];
    s32 note = (s8)pScript[1];
    u8 mode = pScript[2];
    AudioEnvelope* pEnvelope;
    s32 flags;
    s32 rateMask;

    if (note != 0) {
        if (velocity != 0) {
            if (note < 0) {
                note = note * -note;
            } else {
                note = note * note;
            }
            velocity += ((s16)velocity * (s16)velocity) / 64;
            rateMask = mode & 0x10;
            mode &= 0xF;
            flags = (rateMask == 0) * 2;
            pEnvelope = &pAudioElements->envelopes[0];
            pEnvelope->delta = SoundCalculateEnvelopeDelta(note << 14, (s16)velocity, mode);
            pEnvelope->rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pEnvelope->reload = velocity;
            pEnvelope->delayReload = 0;
            pEnvelope->pStepHandler = g_SoundEnvelopeStepHandlers[mode];
            pEnvelope->handlerIndex = mode;
            pEnvelope->target = 0;
            pEnvelope->flags = flags + 1;
            pAudioElements->activeEnvelopeMask |= 0x1;
            SoundResetEnvelope(pEnvelope);
        }
    }

    return pScript + 3;
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/sound", func_8003D9A4);













u8* SoundScriptSetEnvelope0Rate(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 divisor = (u8)(*pScript + 1);
    s16 step;

    pScript++;
    if (divisor) {
        divisor *= 4;
        step = SOUND_ENVELOPE_RAMP_SCALE / divisor;
        pAudioElements->envelopes[0].rampStep = step;
        pAudioElements->envelopes[0].rampLevel = step;
    }

    return pScript;
}

u8* SoundScriptSetUnkCEAndF6(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask |= 0x1;
    pAudioElements->envelopes[0].flags |= SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

u8* SoundScriptClearUnkCEAndF6(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask &= ~0x1;
    pAudioElements->envelopes[0].flags &= ~SOUND_ENVELOPE_FLAG_ENABLED;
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
            pAudioElements->envelopes[1].delta = SoundCalculateEnvelopeDelta(note << 24, (s16)velocity, 2);
            pAudioElements->envelopes[1].reload = velocity;
            delayReload = pScript[2] << 2;
            pAudioElements->envelopes[1].rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pAudioElements->envelopes[1].pStepHandler = (undefined32)SoundEnvelopeStepTriangle;
            pAudioElements->envelopes[1].handlerIndex = 2;
            pAudioElements->envelopes[1].target = 1;
            pAudioElements->envelopes[1].flags = 3;
            pAudioElements->envelopes[1].delayReload = delayReload;
            pAudioElements->activeEnvelopeMask |= 0x2;
            SoundResetEnvelope(&pAudioElements->envelopes[1]);
        }
    }

    return pScript + 3;
}


// Round 496: 93.66% (244 bytes / 61 insns = retail's exact size), big jump from the 84.75 park by
// PORTING the twin func_8003E04C body (that function is instruction-identical apart from envelope
// index 1 vs 2, target 1 vs 2, mask 0x2 vs 0x4) - the short volume, the split rateMask (test emitted
// before the index) and the pEnvelope pointer local are what the shape needs. Residual is the same
// one func_8003E04C has been stuck on since round 411: callee-saved identity. Retail s1=pAudioElements
// s2=volume s3=mode/index with the index made into the call-arg register then copied to its home
// (`andi a2,s3,0xf; move s3,a2`) so the jal slot holds `sra a1,a1,0x10`; here s1=mode/index,
// s2=pAudioElements, s3=volume, `andi s1,s1,0xf` in place and `move a2,s1` in the jal slot - same
// instruction COUNT, 48 differing lines, all register names. Also tried here: `s32 index = mode & 0xF;`
// as an initialiser inside a bare block after the rateMask statement (the round-485 lead, scoped so it
// cannot hoist) - byte-identical 93.66/61, so the tie is not about where index is born.
// Round 506: 92.95% (244 bytes / 61 insns = retail's exact size), 26 differing lines, and retail's
// EXACT prologue save order (`sw s1 / sw ra / sw s3 / sw s2 / sw s0`) - the in-place masked form
// (lever an-in-place-mask-moves-the-hand-out-and-the-prologue-save-order). The rival body, the twin
// func_8003E04C shape with a separate `s32 index = mode & 0xF;` and the split rateMask, measures
// 93.66% but at 48 differing lines and rotates the whole callee-saved triple (element s2, volume s3,
// masked s1, saves s2 before s1). Judge by lines/prologue: lever round 497 measured both on E04C and
// round 512 re-measured them on D9A4.
// NAMED RESIDUAL: `volume` and `mode` mirrored - retail lbu s2 (volume) / lbu s3 (mode), ours s3/s2 -
// and everything downstream of it (addu 266-sh base, `sb s3,277` handlerIndex, the bgez slot: retail
// keeps `sll a0,a0,0x18` there, ours schedules `andi s0,s2,0x10` and loses retail's
// `andi a2,s3,0xf` + `move s3,a2` index copy). Round 512's -dl/-dg read on D9A4 (the envelopes[0]
// copy) shows `mode` and `volume` as an ADJACENT pair in the printed hand-out list (`6 regs to
// allocate: 89 77 73 75 76 71`, 75 in 18 / 76 in 19), which is why no spelling of either moves it;
// retail needs volume's quotient ABOVE mode's, and round 497 already measured dead on these bodies:
// every declaration order, both store orders (reload before rampStep), an empty do{}while(0), and
// `s32 volume` (60 insns, loses the write-back `move`). Below 99%, so no permuter run.
// Round 526 read this body's OWN -da -dl -dg (gcc-2.6.0, `7 regs to allocate: 82 90 73 78 74 71 75`,
// dispositions 71 in 20 / 73 in 17 / 74 in 19 / 75 in 4 / 78 in 18) and the sort key is
// `floor_log2(n_refs) * n_refs / live_length`, with NO size term: 2.67, 2.50, 0.900 (element 12 refs
// across 40), 0.467 (mode 7 / 30), 0.385 (volume 5 / 26), 0.238 (pScript 5 / 42), 0.200 - monotone,
// so the earlier "volume's quotient exceeds mode's" reading came from a size factor the sort does not
// use. `mode` here is ONE merged pseudo carrying 7 references across the mask and the call, so it
// outranks volume and holds s2 where retail holds s3. Volume can only clear 0.467 with 7 references
// (0.538) or a live range of 21 insns (it is 26), and retail's own 244-byte stream pins both: its
// five mentions ARE lbu / move v0 / addu / move back / sh 266, and the reload store sits after the
// call by retail's own order. Measured dead this round, all byte-identical at 92.95 / 244 / 61: the
// statement order rateMask, mode mask, flags (identical to rateMask, flags, mode mask), a
// one-iteration do{}while(0) around the post-call store cluster, and splitting the ramp into
// `s32 square = volume * volume;` plus `volume += square / 64;` (cse adds no reference to volume).
// A separate masked value (`s32 index = mode & 0xF;`) buys the RIGHT quota order - its -da list is
// `83 91 73 74 71 75 78`, element 0.900 then volume 0.385 then raw mode 0.214, which is retail's
// order - but pseudo 78 then prints `preferences: 17`, so mode takes s1 BY PREFERENCE (from its
// coalescing with index) and pushes element to s2: 93.66% / 244 bytes / 61 insns but 48 differing
// lines and a mirrored prologue. That preference, not the quota, is the remaining lead. `u8 index`
// instead of `s32 index` moves mode to s0 (worse).
// Round 585 re-measured 92.95% / 244 bytes / 61 insns / 26 differing lines (retail's exact size) and closed three more axes, all byte-identical: naming the shifted note ('s32 pitch = note << 24;' ahead of the rateMask statement), an empty do{ }while(0) between the volume sum and the rateMask statement (so a block boundary cannot steer the bgez delay slot into retail's 'sll a0,a0,0x18'), and both at once. try_flags on this body: gcc-2.7.2 94.18, gcc-2.7.2-cdk 42.0, but the unit is 2.6.0-pinned (under 2.7.2 SoundScriptSetTriangleEnvelope1 falls to 96.32 and SoundScriptSetCurrentEnvelopeDelta to 84.61), so there is no preset lead.
// Round 627 re-measured the un-parked in-place body: 92.95% / retail's exact 244 bytes / 61 insns / 26 differing
// lines, the volume-s2/mode-s3 mirror, i.e. round 585's number exactly. No new axis attempted: lever
// a-three-way-rotation-is-closed-when-the-loser-needs-a-floor-log2-step (read on this family in rounds
// 497/512/526) pins it - volume needs a floor_log2 step (7 refs) and retail's own five mentions fix it at 5,
// while mode's 7 refs / 30 insns outrank it; the split 'index' body that fixes the quota order coalesces index
// back onto mode's register.
// Round 663 re-measured the in-place body un-parked: 92.95% / retail's exact 244 bytes / 61 insns / 26 differing lines (round 585/627's number exactly). NEW axis measured and dead: making the SUM its own local so volume dies at it (retail's move s2,a1 write-back read as a separate pseudo) - 's16 level = volume + volume*volume/64' is 84.11% / 236 bytes / 59 insns (loses the write-back copy AND retail's sll/sra arg pair, element pushed to $s2, level to $s1) and 's32 level' with (s16)level at the call is 83.13% / 236 / 59; both keep 52 differing lines, so the split costs 2 instructions and cannot be the shape. No new best, quotient-closed per lever a-three-way-rotation-is-closed-when-the-loser-needs-a-floor-log2-step (volume pinned at 5 mentions, mode at 7). PARKED 92.95%.
// Round 683 re-measured the in-place body: 92.95% / retail's exact 244 bytes / 61 insns / 26 differing
// lines (rounds 585/627/629/650/663's number exactly), volume-s3/mode-s2 mirror and the delay-slot chain it
// implies. No new axis attempted: the park's own -da/-dl/-dg read (round 629) and lever
// a-three-way-rotation-is-closed-when-the-loser-needs-a-floor-log2-step pin it - volume's five stream mentions
// give quotient 3846 against mode's 4666, and retail's own stream fixes both counts. PARKED 92.95%.
// Round 716 re-measured the in-place body: 92.95% / retail's exact 244 bytes / 61 insns / 26 differing lines (rounds 585/627/629/650/663/683 again, so the note is not stale). Residual unchanged and identical to func_8003D9A4's: volume $s3 / mode $s2 against retail's volume $s2 / mode $s3, plus the masked-value formation (retail andi a2,s3,0xf + move s3,a2 before the jal, ours andi s2,s2,0xf and move a2,s2 in the slot). Quotient-closed (mode 7 refs / 30 insns outranks volume 5 / 26; the split-index body fixes that order but its index allocno carries preferences: 17 and takes element's register). Below 99%, no permuter run. PARKED 92.95%. 
// Round 736 re-measured both bodies un-parked: the in-place body 92.95% / retail's exact 244 bytes / 61 insns
// / 26 differing lines (identical to rounds 585/627/629/650/663/683/716) and the split-index body (index =
// mode & 0xF, arg + sll + sb off it) 93.66% / 244 / 61 / 48 differing lines, so no new best and no new axis:
// the split body still SHARES mode's register with the masked value (lbu s1,2(s4) then andi s1,s1,0xf) and
// pushes element to $s2, whereas retail's andi a2,s3,0xf + move s3,a2 needs the masked value to be its own
// pseudo that survives in $s3 - not reachable from this stream. Keep the in-place body (fewer differing
// lines + retail's prologue save order), quotient-closed per lever
// a-three-way-rotation-is-closed-when-the-loser-needs-a-floor-log2-step. PARKED 92.95%.
/*
// PARK_LIVE: 92.95% 244 bytes / 61 insns, retail 244/61
u8* func_8003DD24(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    short volume = pScript[0];
    s32 note = (s8)pScript[1];
    u8 mode = pScript[2];
    AudioEnvelope* pEnvelope;
    s32 flags;
    s32 rateMask;

    if (note != 0) {
        if (volume != 0) {
            volume += (volume * volume) / 64;
            rateMask = mode & 0x10;
            mode &= 0xF;
            flags = (rateMask == 0) * 2;
            pEnvelope = &pAudioElements->envelopes[1];
            pEnvelope->delta = SoundCalculateEnvelopeDelta(note << 24, (s16)volume, mode);
            pEnvelope->rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pEnvelope->reload = volume;
            pEnvelope->delayReload = 0;
            pEnvelope->pStepHandler = g_SoundEnvelopeStepHandlers[mode];
            pEnvelope->handlerIndex = mode;
            pEnvelope->target = 1;
            pEnvelope->flags = flags + 1;
            pAudioElements->activeEnvelopeMask |= 0x2;
            SoundResetEnvelope(pEnvelope);
        }
    }

    return pScript + 3;
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/sound", func_8003DD24);











u8* SoundScriptSetEnvelope1Rate(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    s32 divisor = (u8)(*pScript + 1);
    s16 step;

    pScript++;
    if (divisor) {
        divisor *= 4;
        step = SOUND_ENVELOPE_RAMP_SCALE / divisor;
        pAudioElements->envelopes[1].rampStep = step;
        pAudioElements->envelopes[1].rampLevel = step;
    }

    return pScript;
}

u8* SoundScriptSetUnkCEAndUnk116(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask |= 0x2;
    pAudioElements->envelopes[1].flags |= SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

u8* SoundScriptClearUnkCEAndUnk116(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask &= ~0x2;
    pAudioElements->envelopes[1].flags &= ~SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

// Pan / Balance handler?
u8* SoundScriptSetUnk74(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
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
        pAudioElements->envelopes[2].rampStep = step;
        pAudioElements->envelopes[2].rampLevel = step;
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
            pAudioElements->envelopes[2].delta = SoundCalculateEnvelopeDelta(note << 24, (s16)velocity, 3);
            pAudioElements->envelopes[2].reload = velocity;
            unk16 = pScript[2] << 2;
            pAudioElements->envelopes[2].rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pAudioElements->envelopes[2].pStepHandler = (undefined32)SoundEnvelopeStepTriangleHalfRate;
            pAudioElements->envelopes[2].handlerIndex = 3;
            pAudioElements->envelopes[2].target = 2;
            pAudioElements->envelopes[2].flags = 3;
            pAudioElements->envelopes[2].delayReload = unk16;
            pAudioElements->activeEnvelopeMask |= 0x4;
            SoundResetEnvelope(&pAudioElements->envelopes[2]);
        }
    }

    return pScript + 3;
}

// Round 411: 92.30% (244 bytes = retail's size, 61 insns = retail's, 12 differing lines,
// two hunks). Body is the parked one: envelope pointer local used for every store and the
// reset, and `short volume` - that type flip alone took the park from 84.75 to 90.34 and is
// what produces retail's `move v0,s2` volume copy and the callee-saved assignment element s1
// / volume s2 / index s3. Hoisting `index = mode & 0xF` into the outer if block before the
// volume test scored 89.02 with only 14 differing lines (the best instruction distance seen).
// Residual: (1) retail keeps `mode` in s3 from the lbu and forms the index in the call's a2,
// copying it back (`andi a2,s3,0xf; move s3,a2`), while here mode lands in s0 and the index is
// computed early into s3, so the jal delay slot holds `move a2,s3` instead of retail's
// `sra a1,a1,0x10`; (2) the bgez target is 4 bytes later because of that.
// Also measured: index first inside the inner if (90.34, 48 lines), flags before index inside
// the inner if (87.34), `mode & 0xF` inline in all three uses with flags first (80.20, 256
// bytes) and with the index assigned just after the call (90.54), s32 volume for each (67-84).
// Three permuter runs: 798 -> 595 -> 531 -> 471 (the last found the envelope pointer local).
// Next lead: retail's `move s3,a2` only appears when `mode` keeps s3 and dies at the index, so
// the source needs the `& 0x10` test emitted before the index and the `== 0` after it.
// Round 472: 93.66% (244 bytes = retail's size, 61 insns = retail's, 48 differing lines) with the body below - new best, up from the 92.30 park. The instruction STREAM is now identical instruction-for-instruction to retail; every remaining difference is a callee-saved REGISTER IDENTITY. Retail: s1=pAudioElements s2=volume s3=mode/index, and the index is made by 'andi a2,s3,0xf' + a hoisted copy 'move s3,a2' (the index home) before the call, so the jal delay slot holds 'sra a1,a1,0x10'. Ours: s1=mode/index s2=pAudioElements s3=volume, 'andi s1,s1,0xf' in place and the arg copy deferred to the delay slot ('move a2,s1') - same 61 insns, both spend 2 insns on the index.
// What got here: the flags test must be emitted BEFORE the index ('rateMask = mode & 0x10;' then 'index = mode & 0xF;' then 'flags = (rateMask == 0) * 2;' - that split alone is 93.66 from 92.30, and it is the round-471 note's next lead, now measured). What did not move the register order (all measured this round, all worse or equal): the direct 'pAudioElements->envelopes[2].field' spelling for every store and '&pAudioElements->envelopes[2]' at the reset (90.46 - a sub-word index makes all stores 'sw rt,0x124(s1)' but the allocno order is unchanged, so the pEnvelope local is kept), 'mode & 0xF' inline at the call with 'index = mode & 0xF;' after it (90.54 - cse2 merges to ONE andi that lands just before the jal instead of after the flags test), and 's32 mode' instead of 'u8 mode' (93.66, byte-identical). Parked because the residual is the global allocator's ORDER of the four callee-saved allocnos (ours mode-first, retail pAudioElements-first), not a spelling: reference counts and live ranges of the same three pseudos differ nowhere, so no source edit that keeps the instruction stream intact has shifted it yet.
// Round 485: 93.66% re-measured (244 bytes / 61 insns = retail's, 48 differing lines), still the
// best. 15 more spellings, none above it: all six declaration orders of volume/note/mode, s16 vs
// short volume, u32 vs s32 rateMask, index-then-rateMask, the one-line flags form (93.54), the sum
// split into `quotient` + `volume + quotient` (byte-identical), and an alias for pAudioElements -
// declaration order is not the handle here (the round-419 lever: a hand-out is insensitive to it
// once the machine code is fixed). The one shape that DOES move the hand-out is
// `s32 index = mode & 0xF;` as an initialiser next to the other locals: it gives retail's
// element s1 / volume s2 / index s3 (19 differing lines, the closest yet) but hoists the andi out
// of the `if`, so the body is 62 insns / 248 bytes (88.77) - i.e. only mode's home (theirs s3,
// that shape's s0) is still wrong, and the hoist is what costs the byte. Give the index an
// initialiser that stays inside the block and it collapses back to s1=mode/index.
// SoundScriptSetCurrentEnvelopeDelta, the same script family, DID reach 100% this round with a u8 copy of pScript[0] +
// a separate quotient statement + s16 volume; that trick does not transfer - retail keeps a single
// pScript[0] load here (`addu a1,s2,a1`), so there is no second load to force.
// SAME RETAIL BODY: func_8003DD24 is instruction-for-instruction identical apart from envelopes[0]/target 1/mask 0x2, so this body should be ported there (its park is 84.75).
// Round 497: 92.95% (244 bytes = retail's exact size, 61 insns = retail's, 26 differing
// lines - the closest body this family has had; the previous best was Round 472's 93.66% at
// 48 differing lines, which is a WORSE instruction diff, so this body is the one to keep).
// NEW and the reason to keep it: masking mode IN PLACE (`mode &= 0xF;`, no `index` variable)
// gives retail's EXACT prologue save order (sw s1,20 / sw ra,36 / sw s3,28 / sw s2,24 /
// sw s0,16) and puts the element base in $s1, both retail's - the 93.66% body saved s2 before
// s1 and had element $s2 / volume $s3 / index $s1.
// Residual, two connected shapes: (1) volume and mode are MIRRORED (this body volume $s3 /
// mode $s2; retail volume $s2 / mode $s3); (2) retail forms the masked value in the CALL ARG
// register and copies it to its home ('andi a2,s3,0xf' then 'move s3,a2' before the jal, so the
// jal slot holds 'sra a1,a1,0x10'), where this body masks in place and copies into a2 in the
// slot ('andi s2,s2,0xf', 'sra a1,a1,0x10' before the jal, 'move a2,s2' in the slot). Same 61
// insns / 244 bytes either way, so retail's shape needs the masked value to be a SEPARATE pseudo
// from mode (mode dying at the mask, the masked value live across the call), which is what the
// `index = mode & 0xF;` body does - and it collapses back to one register ($s1) instead.
// -da/-dl/-dg, gcc-2.6.0-psx -O2 -G8: "7 regs to allocate: 82 90 73 75 76 71 74", dispositions
// 71 in 20 (pScript $s4), 73 in 17 (element $s1), 78 in 16 (rateMask/flags $s0), 75 in 18
// (mode $s2), 76 in 19 (volume $s3); lreg 73 element 12 refs / 40 insns pointer, 71 pScript
// 5/42, 75 mode 7/30 "1 bytes", 76 volume 5/26 "2 bytes; dies in 2 places", 78 2/19. Note mode
// is processed BEFORE volume although volume's quotient (2*5*10000*2/26 = 7692) exceeds mode's
// (2*7*10000/30 = 4666), so this pair is not the plain descending-quotient order - before calling
// it closed, find which allocno between them takes the register first.
// Tried this round, all semantics-preserving, none better: s32 volume (60 insns / 240 bytes /
// 86.51, loses the 'move' that writes the sum back); declaration order with separate assignments
// (byte-identical to the initialised form - the pair does not move with declaration order);
// an empty `do { } while (0);` before the pEnvelope store group (optimised away, byte-identical);
// the reload store written before rampStep (byte-identical, sched2 restores retail's order);
// the early-return duplicate-tail form of the two tests (62 insns / 248 bytes / 90.41, gcc did
// not cross-jump the two 'addiu v0,s4,3' tails).
// FAMILY: func_8003D9A4 (envelopes[0], mask 0x1, target 0) and func_8003DD24 (envelopes[1], mask
// 0x2, target 1) are the same retail body; both parks predate this in-place-mask form, so port
// this one to them first - it is byte-identical in shape apart from the index/target/mask.
// Round 585 re-measured 92.95% / 244 bytes / 61 insns / 26 differing lines (retail's exact size) and re-measured the rival split body with a 'u32 index' instead of 's32 index': byte-identical to the recorded s32 split (93.66% / 61 insns / 48 differing lines, element $s2), so the index's width is not the handle on the 'preferences: 17' that pushes the element pointer off $s1. try_flags on this body: gcc-2.7.2 94.18 but two already-matched neighbours in this unit fall to 96.32 / 84.61 under it, so the unit stays 2.6.0-pinned.
// Round 629 measured both bodies again and read THIS body's own -da -dl -dg (gcc-2.6.0, -O2 -G8):
// in-place 92.95% / 244 bytes / 61 insns / 26 differing lines (retail's exact size, retail's prologue
// save order, element $s1); the split 'index' body 93.66% / 61 insns at 48 differing lines with the
// element pointer pushed to $s2 (worse instruction diff, so the in-place body stays the park).
// Quotients (floor_log2(refs)*refs/live_length), the hand-out order `83 91 73 74 71 75 78`:
// element 73 3*12/40 = 9000 -> $s1, mode 78 2*7/30 = 4666 -> $s2, volume 74 2*5/26 = 3846 -> $s3,
// pScript 71 2*5/42 = 2380 -> $s4. Retail wants volume $s2 / mode $s3, i.e. volume's quotient above
// 4666 (7 refs at 26 insns = 5384, or a live range of 21 insns) or mode's below 3846 (5 refs =
// 3333, or 37 insns). Retail's own stream pins BOTH: volume's five mentions are lbu / move v0 /
// addu / move back / sh 298 and mode's seven are the lbu plus the in-place mask, the call arg and
// two post-call reads, so neither count is reachable and no spelling adds one.
// NEW cause for the split body (round 629): its 'index' pseudo is LOCAL-alloc'd into $s1 - the first
// free callee-saved once the flags chain takes $s0 - which is why $s1 appears in element's conflict
// list and the highest-quotient allocno lands in $s2. Round 526 read the same fact from the other
// side ('78 preferences: 17'); it is a local-alloc claim on $s1, not a global-alloc preference, so
// the split body cannot reach retail's map either. try_flags on this body (round 585): 2.7.2 94.18,
// cdk 42.0, but this unit is 2.6.0-pinned (SoundScriptSetTriangleEnvelope1 96.32 and
// SoundScriptSetCurrentEnvelopeDelta 84.61 under 2.7.2). Parked: 92.95%.
// Round 650 re-measured both bodies at retail's exact 244 bytes / 61 insns: in-place 92.95% / 26
// differing lines (retail's exact prologue save order, element $s1); split 93.66% / 48 lines (retail's
// `sll a0,a0,0x18` in the bgez slot, but element pushed to $s2 and s2 saved before s1). NEW this round:
// a `do { } while (0);` between the rateMask and the in-place mask scores 92.95 / 26 lines, BYTE-IDENTICAL
// to the plain in-place body, and the same barrier after the mask scores 93.66 / 48, byte-identical to the
// plain split body - in gcc 2.6.0 an empty do-while between two statements of one block is optimised away
// here, so the block-boundary lever (rounds 487/640) has no purchase on this pair. Cause of the split
// body's map, read off its stream: the masked value COMBINES with raw mode into one allocno (`lbu s1,2(s4)`
// ... `andi s1,s1,0xf`), so it is processed ahead of element and takes the first free callee-saved; retail's
// `andi a2,s3,0xf` + `move s3,a2` needs the two NOT combined while still landing in one register, which no
// spelling of this instruction stream produces. Parked.
// Round 671 re-measured the un-parked in-place body: 92.95% / 244 bytes = retail's exact size / 61
// insns = retail's / 26 differing lines (rounds 497/512/587/629/648/650/668 again). Residual is ONE
// mirrored callee-saved pair with everything else retail's (element $s1, flags $s0, pScript $s4,
// retail's exact prologue save order): retail volume $s2 / masked mode $s3, this body volume $s3 /
// masked mode $s2, which drags the three ordering symptoms (retail's bgez slot holds sll a0,a0,0x18 and
// its jal slot sra a1,a1,0x10, this body's hold andi s0,s2,0x10 and move a2,s2 - consequences of the
// same hand-out, not separate knobs).
// Round 671 measured, all no better than 92.95%: 'volume = volume + volume * volume / 64;' is
// BYTE-IDENTICAL to the '+=' form; masking at the CALL and in place after it
// ('...(s16)volume, mode & 0xF)' then 'mode &= 0xF;') is 80.00% / 256 bytes / 64 insns / 75 lines (a
// second andi, as expected - the call's mask and mode die separately). lever.py 'regalloc callee-saved
// swapped tie' returns this family's own entries (497/512/629/650/663), which already own the residual:
// the sum's identity (663: s16/s32 'level' costs 2 insns, 83-84%), the block barrier (650: optimised
// away), declaration and store order (byte-identical). lever 'an-in-place-division-...retails-order'
// CONFIRMS this body: retail's mult dividend is a copy (move v0,s2 .. mflo a1) and the sum is written
// back in place (move s2,a1), exactly this shape. Below 99%, so no permuter run.
// Round 690 re-measured the un-parked in-place body: 92.95% / 244 bytes = retail's exact size / 61
// insns = retail's / 26 differing lines, i.e. rounds 497/587/629/648/650/668/671 again, so the park
// is not stale. NEW axis measured this round and now closed: the pair is not reachable by moving
// VOLUME's last use (the reload store, `sh s2,298`) earlier in the RTL. Hoisting the call into its
// own `s32 delta` local and writing the store group reload / delayReload / delta / rampStep first
// (`delta = SoundCalculateEnvelopeDelta(...); pEnvelope->reload = volume; pEnvelope->delayReload
// = 0; pEnvelope->delta = delta; pEnvelope->rampStep = ...;`) re-measures 92.95% / 244 / 61 / 26
// lines - BYTE-IDENTICAL to this body, with sched2 emitting retail's store order and the clone pairs
// unmoved. So the hand-out is not global-alloc's live-length contest at all here: the whole body is
// ONE basic block, so local_alloc allocates volume and mode before global_alloc runs and it orders
// them by refs then death (mode 7 refs and dies last at `sb s3,0x135` vs volume 5 refs dying at
// `sh s2,0x12a`), both ends pinned by retail's own stream - same conclusion as round 526's
// "preferences: 17" / round 629's split-body local-alloc claim, now from the store side. Below 99%,
// no permuter run.
// Round 722: 92.95% / 244 bytes = retail's exact size / 61 insns / 26 differing lines re-measured un-parked (rounds 497/506/585/627/629/650/663/683/716 again), so the note is not stale. Residual unchanged: the family's ONE mirrored callee-saved pair (retail volume $s2 / masked mode $s3, this body volume $s3 / masked mode $s2) plus its two symptoms (retail's jal slot holds sra a1,a1,0x10 after an pre-jal andi a2,s3,0xf + copy; ours masks in place and copies into a2 in the slot). Two new axes measured this round, both dead: writing the mask INLINE at the three sites ('mode & 0xF' at the call, the handler table and handlerIndex, with mode left unmasked) is 80.00% / 256 bytes / 64 insns / 75 lines - gcc 2.6.0's cse does NOT hold 'mode & 0xF' across the call even when mode is a local pseudo (not just the pScript[2] re-read of round 688), so three andi's appear; and the sibling func_8003D9A4's explicit-cast multiply ('((s16)volume * (s16)volume) / 64') is BYTE-IDENTICAL to the plain form at 92.95 / 61 / 26 lines (the casts are no-ops in RTL), so the round-716 D9A4 win does not transfer here. Quotient-closed per lever a-pair-flip-needs-two-more-refs-on-the-losing-side and a-three-way-rotation-is-closed-when-the-loser-needs-a-floor-log2-step: mode 7 refs / 30 insns = 0.467 outranks volume 5 / 26 = 0.385, and retail's own five volume mentions are lbu / move v0 / addu / move back / sh 0x12A. Below 99%, no permuter run. PARKED 92.95%.
// Round 742 re-measured the in-place body un-parked: 92.95% / retail's exact 244 bytes / 61 insns / 26 differing lines (rounds 497/585/627/629/650/663/683/716/722 again), so the park is not stale. NEW spelling measured this round and dead: 's8 note = pScript[1];' instead of the s32 copy with a cast is BYTE-IDENTICAL (92.95 / 244 / 61 / 26 lines), so note's width does not move the pair. Residual unchanged and now explained from the other side: our map (element $s1, mode $s2, volume $s3, pScript $s4) is exactly global_alloc's DESCENDING quotient over the allocnos that span blocks (element 0.900, mode 0.467, volume 0.385, pScript 0.238), while retail's (element $s1, volume $s2, mode $s3) needs mode's quotient under volume's, i.e. 5 refs instead of the 7 retail's own stream shows (andi read+write, call arg, table sll, sb) or volume at 7 refs - both unreachable without instructions retail does not have. Retail's 'andi a2,s3,0xf' + 'move s3,a2' is a cse temp in the arg register copied home, and rounds 671/688/722 measured that cse will not hold 'mode & 0xF' across the call in 2.6.0 (three andi's, 80%). Quotient-closed; below 99%, no permuter run. PARKED 92.95%.
/*
// PARK_LIVE: 92.95% 244 bytes / 61 insns, retail 244/61
u8* func_8003E04C(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    short volume = pScript[0];
    s32 note = (s8)pScript[1];
    u8 mode = pScript[2];
    AudioEnvelope* pEnvelope;
    s32 flags;
    s32 rateMask;

    if (note != 0) {
        if (volume != 0) {
            volume += (volume * volume) / 64;
            rateMask = mode & 0x10;
            mode &= 0xF;
            flags = (rateMask == 0) * 2;
            pEnvelope = &pAudioElements->envelopes[2];
            pEnvelope->delta = SoundCalculateEnvelopeDelta(note << 24, (s16)volume, mode);
            pEnvelope->rampStep = SOUND_ENVELOPE_RAMP_SCALE;
            pEnvelope->reload = volume;
            pEnvelope->delayReload = 0;
            pEnvelope->pStepHandler = g_SoundEnvelopeStepHandlers[mode];
            pEnvelope->handlerIndex = mode;
            pEnvelope->target = 2;
            pEnvelope->flags = flags + 1;
            pAudioElements->activeEnvelopeMask |= 0x4;
            SoundResetEnvelope(pEnvelope);
        }
    }

    return pScript + 3;
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/sound", func_8003E04C);






u8* SoundScriptSetUnkCEAndUnk136(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask |= 0x4;
    pAudioElements->envelopes[2].flags |= SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

u8* SoundScriptClearUnkCEAndUnk136(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    pAudioElements->activeEnvelopeMask &= ~0x4;
    pAudioElements->envelopes[2].flags &= ~SOUND_ENVELOPE_FLAG_ENABLED;
    return pScript;
}

u8* SoundScriptSelectEnvelope(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    AudioEnvelope* pEnvelope;
    u8 value;
    u8 last;

    pAudioElements->envelopeIndex = pScript[0];
    pEnvelope = &pAudioElements->envelopes[pAudioElements->envelopeIndex];
    value = pScript[1];
    pEnvelope->handlerIndex = value & 0xF;
    pEnvelope->pStepHandler = g_SoundEnvelopeStepHandlers[pEnvelope->handlerIndex];

    if ((value & 0x10) == 0) {
        pEnvelope->flags = 2;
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
    s32 pitch = level * level;
    AudioEnvelope* pEnvelope = &pAudioElements->envelopes[pAudioElements->envelopeIndex];
    s32 quotient = pitch / 64;
    s16 volume = pScript[0] + quotient;

    pEnvelope->delta = SoundCalculateEnvelopeDelta(((s8)pScript[1] << 24) | (pScript[2] << 16), volume, pEnvelope->handlerIndex);
    pEnvelope->reload = volume;
    return pScript + 3;
}


s32 SoundCalculateEnvelopeDelta(s32 value, s16 divisor, s16 mode) {
    if (value != 0 && divisor != 0) {
        switch (mode) {
            case 2:
            case 3:
                value /= divisor;
                break;
            case 4:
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

// Round 437 re-measure: 95.31% (124 bytes = the original's size, but MINE IS 31 INSN AND RETAIL 32 - one short, so this body cannot link yet). Everything in the old note still holds: prologue, s-register block (pScript s1, pAudioElements s2, envelope s0, index s3) and statement order are retail's. The residual is exactly retail's addiu s1,s1,1 (in place, scheduled in the 0x1E load-delay slot) followed by addu v0,s1,zero against mine's single addiu v0,s1,1; the flags temp roles (retail v0, mine v1) are downstream of that missing copy. Measured dead this round, all 95.31% / 31 insns, i.e. flow copy-propagates every one of them: bare pScript++; return pScript; (in and out of the do-while wrapper), return ++pScript;, pScript += 1; return pScript;, return pScript += 1;. The one spelling that DOES keep two instructions is moving the increment up so its OLD value is needed - index = *pScript++;, the trick SoundScriptSetVolume in this file uses for the same tail - but here it then lives across the SoundResetEnvelope call and costs 33 insns / 132 bytes / 84.16%, rotating the whole s-block (envelope s3, elements s2). So the open question is a use of pScript's pre-increment value that costs nothing; retail's 32 instructions contain none. Structurally stuck: two permuter runs already found nothing (best 150), do not re-permute.
/* Round 450: 95.31%, 31 insns vs retail 32 (124 bytes, so it cannot link).
   Residual is one shape only: retail keeps the increment in place (addiu s1,s1,1,
   reorg'd into the lhu delay slot) and copies it out at the end (move v0,s1);
   every spelling here gives a single addiu v0,s1,1 and the flags temp moves to
   v1.  New this round: the increment statement placed between the flags write and
   the mask (pScript += 1; mask = ...; return pScript;) is 31 insns, same 95.31.
   Round 437 already measured dead: pScript++/return pScript (bare and in a
   do-while), return ++pScript, pScript += 1; return pScript, return pScript += 1,
   and index = *pScript++ (33 insns, rotates the s-block).  Two permuter runs
   found nothing; the source shape is not reachable with 2.6.0 here.
   Round 463 new axes, all dead: a distinct local returned at the end
   (pReturn = pScript + 1; ... return pReturn;) is 93.38% / 31 insns - gcc folds the
   local into v0 as well - and presets are ruled out too (2.7.2 94.84, cdk 94.84,
   2.6.0 -O3 rejects the file).  Cause named: with one use of the incremented
   pointer, 2.6.0's allocator always coalesces the add into $v0. */
// Round 561 re-measure (fresh object, un-parked): 95.31% / 124 bytes / 31 insns vs retail 32, exactly the shape the round-450 note names - no new axes found, cause unchanged (one use of the incremented pointer, so 2.6.0 coalesces the add into v0).
// Round 612 re-measure (fresh object, un-parked): 95.31% / 124 bytes / 31 insns vs retail 32 - the round-450 residual exactly, no drift. One new spelling measured dead this round: 'return pScript++ + 1;' with mask/store on their own lines (semantically identical to pScript += 1; return pScript) = 93.84% / 31 insns, it also rotates the s-block (pScript s2, elements s1). Remaining cause unchanged and confirmed: the incremented pointer has one use, so 2.6.0's flow pass coalesces the add into v0, and retail's 'addiu s1,s1,1 ... move v0,s1' needs a second use of s1 that retail's 32 instructions do not contain. Do not re-permute (two runs, best 150).
// Round 644 re-measure (fresh object, un-parked): 95.31% / 124 bytes / 31 insns vs retail 32, the round-450 residual unchanged.
// Two axes the earlier rounds did not cover, both dead: (1) the increment moved ABOVE the flags store (immediately after
// SoundResetEnvelope) is byte-identical to the park (95.31 / 31); (2) the mask local dropped for an inline
// 'activeEnvelopeMask |= 1 << index;' with 'return pScript + 1' is 93.38 / 31 and rotates the saved block (pScript s2,
// pAudioElements s1). The cause is now the lever 'a-parameter-home-register-is-abandoned-when-its-block-sets-it': retail
// keeps ONE pseudo for the cursor (addiu s1,s1,1 in place, copy out to $v0), while cc1 2.6.0 gives the sum a fresh pseudo
// that local-alloc ties to the return register (copy suggestion), so the add lands in $v0 and $v0 is then unavailable to
// the flags/mask temps (retail's are $v0/$v1, ours $v1/$a0). That lever parks the class. Do not re-permute (two runs, best 150).
// Park-lane re-measure (fresh object, un-parked): 95.31% / 124 bytes / 31 insns against retail's 32 - the round-450/644
// residual unchanged (retail keeps the cursor increment in place, `addiu s1,s1,1` in the load-delay slot, and copies it
// out; every body gives a single `addiu v0,s1,1` and pushes the flags/mask temps to $v1/$a0). Two new spellings measured
// dead this round: the increment as the LAST statement, after the mask store, is byte-identical (95.31 / 31); hoisting the
// increment ABOVE the SoundResetEnvelope call is 88.03% / 128 bytes / 32 insns and DOES produce retail's `addiu s1,s1,1` +
// `addu v0,s1,zero` pair, because the sum then has a use across the call. That confirms round 644's cause: the pair needs
// the incremented pseudo to survive a call, and retail's post-call increment has no such use, so the source shape is not
// reachable with 2.6.0 (lever 'a-parameter-home-register-is-abandoned-when-its-block-sets-it'). Do not re-permute.
// Park-lane re-measure: 95.31% / 124 bytes / 31 insns vs retail 32 - residual unchanged (retail keeps the cursor add in place, 'addiu s1,s1,1' in the lhu load-delay slot, and copies it out; ours coalesces into 'addiu v0,s1,1' and pushes the flags/mask temps to v1/a0). Three new spellings this round, all <= 95.31: a copy local 'u8* pCursor = pScript' incremented at the end (93.84 / 31, rotates the s-block), '(u8*)((u32)pScript + 1)' (folds, 95.31 / 31), and the copy-out confirmed by the matched neighbour SoundScriptSetNoiseClock: that pair exists there only because its incremented cursor is live ACROSS the jal (so it must sit in a callee-saved reg), which retail's post-call add here is not. Do not re-permute (two runs, best 150).
// Round 747 re-measure (fresh object, un-parked): 95.31% / 124 bytes / 31 insns vs retail's 32 - the round-450/644/746 residual exactly (retail keeps the cursor add in place, addiu s1,s1,1 in the lhu load-delay slot, then move v0,s1; every body coalesces to addiu v0,s1,1 and pushes the flags/mask temps to v1/a0). No new axis found this round; cause unchanged and named: lever 'a-parameter-home-register-is-abandoned-when-its-block-sets-it' - the copy-out pair needs the incremented pseudo live ACROSS a call and retail's post-call increment has no such use. Do not re-permute (two runs, best 150).
// Round 747 new axis measured dead: the mask local declared u32 instead of u16 is 94.84% / 124 bytes / 31 insns (19 differing lines against 17) - widening it keeps the same addiu v0,s1,1 and costs two more mirrored rows, so the mask pseudo's type is not the knob either. Residual and cause unchanged: lever 'a-parameter-home-register-is-abandoned-when-its-block-sets-it' (the copy-out pair needs the incremented pseudo live ACROSS a call, which retail's post-call increment is not). Do not re-permute (two runs, best 150).
/*
// PARK_LIVE: 95.31% 124 bytes / 31 insns, retail 128/32
u8* func_8003E360(u8* pScript, AudioManager* pAudioManager, AudioElement* pAudioElements) {
    u8 index = *pScript;
    AudioEnvelope* pEnvelope = &pAudioElements->envelopes[index];
    u16 mask;

    SoundResetEnvelope(pEnvelope);
    pEnvelope->flags |= 0x1;
    pScript++;
    mask = 1 << index;
    pAudioElements->activeEnvelopeMask |= mask;
    return pScript;
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/sound", func_8003E360);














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
void unk_SoundSetFlagsOnActiveVoices(u16 flags, AudioManager* manager) {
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
            // I know that SoundVoiceData::volume is 16-bits from SoundVoiceData::flags from func_8003E900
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
            g_unk_VoicesNeedingProcessing = (1 << channelIndex) | g_unk_VoicesNeedingProcessing;
            return;
        }

        // Do not steal a higher priority voices
        if (currentVoice && currentVoice->priority > voiceData->priority) {
            return;
        }

        // Assign voice to channel
        voiceData->flags = 0xFFFF;
        voiceData->assignedVoice = channelIndex;
        g_SoundChannels[channelIndex] = voiceData;

        // Mark for voice processing
        g_unk_VoicesNeedingProcessing = (1 << channelIndex) | g_unk_VoicesNeedingProcessing;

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
            g_unk_VoicesNeedingProcessing = channelBitMask | g_unk_VoicesNeedingProcessing;

            // Clear key-on flag to prevent playback
            g_SoundKeyOnFlags = ~channelBitMask & g_SoundKeyOnFlags;
        }
    }
}

//----------------------------------------------------------------------------------------------------------------------
void SoundAbortVoiceOnChannel(SoundVoiceData* voiceData, u32 channelIndex) {

    if ((channelIndex < NUM_VOICES) && (g_SoundChannels[channelIndex] == voiceData)) {
        g_unk_VoicesNeedingProcessing = (1 << channelIndex) | g_unk_VoicesNeedingProcessing;
        g_SoundKeyOnFlags = ~(1 << channelIndex) & g_SoundKeyOnFlags;
    }
}

/* Attempt (98.51%, retail's exact 604 bytes / 151 insns; the instruction multiset, the order of every
instruction, the frame and the saved set all agree): ONE register pair is mirrored. Retail keeps the
SPU voice base in t0 (so the post-loop pSpu pseudo reuses t0) and the loop counter in t1; gcc 2.6.0
gives t0 to the counter and t1 to the base, which also costs the post-loop base its t0 (it lands in
v1) and turns every adsr temp from a0 into v1 - so all 72 differing lines are this one cause.
Tried: for(;;) vs do/while, both pointer increments in every position, local declaration order,
initialisation statement order (fixed the prologue and the loop latch exactly), a modeFlags local,
and a 4-minute permuter run (base=225 best=225, 1172 iterations). Measured this round: the explicit
derived adsr pointer (`u16* pAdsr = (u16*)pVoice + 4; ... pAdsr += 8;`) makes the biv set gcc's own
and scores 93.75% / 620 bytes (155 insns, worse); gcc-2.7.2 is 98.51 and gcc-2.7.2-cdk 98.31, so the
preset is not the answer. This is a local-alloc qty tie: the counter has 5 refs against the base's
4 over the same live range, and no spelling moves either count without changing an instruction.
Re-measured (round 420): the live body still reads 98.51% at retail's 604 bytes / 151 insns, 72
differing lines, that one mirror and nothing else. New spellings tried this round: a u_char counter
(QI's allocno size of 1 cuts its priority 4x, the one term that WOULD flip the pair) - gcc pays an
andi to widen it back for the shift and the compare, 96.36% / 608 bytes / 152 insns, rejected;
-G0 measures the same 98.51 and gcc-2.6.0 -O3 refuses the file. Note retail's t0=base / t1=counter
contradicts the -dg priority formula (base 4 refs, counter 5) rather than just losing a tie, so the
mirror came from a body this C cannot spell: do not re-enter without a new allocator axis.
Round 433 read the dumps instead of guessing (cc1 -dl -dg on build/src/slus_006.64/system/sound.c.i):
both values are GLOBAL allocnos, so global-alloc's refs/live quotient decides them, not -dl's insn
counts - 'Register dispositions: 71 in 3 72 in 9 73 in 5 74 in 11 75 in 7 81 in 8 ...' gives pVoice
= 72 -> t1 and the counter = 81 -> t0, and the allocation order is '73 80 203 75 71 81 72 79 74 78 77
76'. Their numbers: pVoice 8 refs over 96 insns (0.083), counter 13 over 95 (0.137). Both counts are
PINNED by the instruction stream, which is already retail's: pVoice appears only in the preheader
def, the a2 giv, the single 'sh 0(t0)' and its own 'addiu' increment, the counter in the three
sllv, its addiu and the slti. Flipping the pair needs pVoice at 14 refs or the counter at 8, i.e.
two instructions retail does not have, so this is a proof and not a tie - do not re-enter it.
*/
// Round 446 re-measured the un-parked body: 98.51% at retail's exact 604 bytes / 151 insns, 72 differing lines, unchanged. Nothing new attempted: round 433's -dg/-dl dumps prove the t0/t1 mirror is not a local-alloc tie but a global-alloc refs/live quotient with both counts pinned by the instruction stream (pVoice 8 refs/96 insns, counter 13/95; flipping needs 14 or 8, i.e. two instructions retail does not have). Do not re-enter without a new allocator axis.
// Round 459: re-measured 98.51% / retail's exact 604 bytes / 151 insns (72 differing lines, unchanged). Two NEW axes measured, both worse: (1) the counter declared u16 instead of s32 does NOT shrink its allocno mode size, because i is only ever used in promoted SI contexts, so the pseudo stays SI and pays an extra extension insn: 96.36% / 608 bytes / 152 insns, same t0/t1 mirror - this is the exception to a-qiparam-size-one-pins-the-saved-pair, a promoted local cannot be given a smaller allocno_size. (2) sharing one pSpu variable pre- and post-loop (pSpu = g_pSoundSpuRegisters; pVoice = pSpu->_rxx.voice; ... pSpu = g_pSoundSpuRegisters;) costs the coalesce: 97.85% / 608 bytes / 152 insns. So round 446's arithmetic stands: pVoice needs 14 refs (or the counter <= 7) with both pinned by the instruction stream.
// Round 596: re-measured 98.51% / retail's exact 604 bytes / 151 insns, 72 differing lines, and read all 72 instead of trusting the earlier "single mirror" summary: they are TWO causes. (a) the documented t0/t1 base/counter mirror, about 40 of them. (b) about 30 that no note had named: the adsr read-modify-write temp in the 0x20, 0x40 and 0x100 arms. Retail emits lhu a0,off(a2) then andi v1,a0,mask then addu a0,v1,v0 then sh a0,off(a2), i.e. the loaded word keeps a0 and the AND result is a distinct register; the body emits lhu v1 then andi v1,v1,mask then addu v1,v1,v0 then sh v1, one register for the whole chain. The 0x10 and 0x80 arms already agree with retail because with three terms the sum needs a second temp and the load's register survives, so only the ONE-operand arms lose it. Consequence to record: closing the mirror alone would leave the body at roughly 99.2, so the mirror is not the only barrier and a later round must not read the 72 lines as one cause again. Measured and reverted this round: naming the masked word into a shared u16 adsrWord local across the three arms (adsrWord = pVoice->adsr[0] & mask; pVoice->adsr[0] = adsrWord + operand;) is 98.44% / 604 bytes / 151 insns with the same 72 lines - copy propagation folds the local back and the hand-out does not move. Read as allocator: 2.6.0's REG_ALLOC_ORDER hands the first free block-local temp a0 (which is why retail has a0 for the load and v1 for the AND result), and the body's one-register chain is the block_alloc qty order landing differently, not a source shape.
// Round 552 re-measure: 98.51% at retail's exact 604 bytes / 151 insns, the same single t0/t1 mirror. One NEW axis measured and worse: writing every voice access off the loop-invariant global (pSpu->_rxx.voice[i], no pVoice local, no pointer increment) is 95.23% / 592 bytes / 148 insns, three instructions short - the indexed form loses the a2 giv and a mask arm. Park stands.
// Round 636 re-measured the un-parked body: 98.51% / retail exactly 604 bytes / 151 insns / 72 differing lines,
// unchanged. NEW diagnostic that refines round 596: the two causes are per-ARM temp orders, not one global hand-out.
// The 0x10 arm already agrees with retail (accumulator in a0, temps v0/v1) because BOTH other loads are live when the
// adsr word is loaded, so the pool [v0,v1,a0] forces the accumulator to a0. In the ONE-operand arms (0x20, 0x40, 0x100)
// only one other temp is in flight, so the AND source/destination pair is an equal-quotient tie: this cc1 processes the
// source first and coalesces the andi into it (lhu v1 / andi v1,v1,m), retail processed the destination first
// (lhu a0 / andi v1,a0,m) because v1 was still free and a0 was next. Same for the base/counter t0/t1 mirror (round 433).
// lever.py read this round: round 587s tail-pointer lever (name the tail a distinct local) does not apply - the pre-loop
// base and the post-loop reload are already distinct pseudos, and sharing them was measured at 97.85 / 608 (round 459);
// the refs-live levers (a-near-miss-allocno-quotient / a-three-way-rotation-is-closed) put the accumulator pair at EQUAL
// refs, so the residual is the allocno processing order inside a block, which no source spelling here moves.
// No new best, no permuter run (below 99%).
// Round 658 re-measured: 98.51% / retail's exact 604 bytes / 151 insns / 72 differing lines, unchanged. Round 658 closed the PRESET question for this body with try_flags.sh: gcc-2.7.2 -O2 -G8 = 98.51, gcc-2.7.2 -O2 -G0 = 98.51, 2.6.0 -O2 -G0 compile-failed, 2.7.2-cdk compile-failed - so no preset gives retail's hand-out and the pair is not a compiler-version artefact. Round 658 also read all 72 differing lines off the FULL diff (DIFF_FULL=1) and they are THREE residuals, not two: (a) the documented t0/t1 voice-pointer/counter mirror (~66 lines: the loop's 'addiu t0,t0,0x10' / 'move t1,zero' / three 'sllv v1,v1,t1' / 'slti v0,t1,24'); (b) the adsr read-modify-write temps in the 0x20, 0x40 and 0x100 arms (~24 lines, retail keeps the loaded word in a0 and the AND result in a fresh v1, the body coalesces the sum into the AND's register); (c) a NEW one no earlier note named: the loop's a2 giv is t0+8 in retail and t1+8 in the body, and the post-loop reload of g_pSoundSpuRegisters lands in t0 in retail (the register the dying voice pointer frees) against v1 in the body (~10 lines) - a consequence of (a), so it closes with it. Fixing (b) alone lands about 99.2, so this function needs (a) to match and (a) is round 433's proof; do not re-enter on the arms alone.
// Round 678: re-measured un-parked at 98.51% / retail's exact 604 bytes / 151 insns / 72 differing lines = round 658's reading, the three residuals (a) t0/t1 base-vs-counter mirror, (b) the one-operand adsr arm temp order, (c) the giv and post-loop reload that follow (a).
// NEW axis measured this round, on the round 612/637 block-barrier lever (a do-while(0) around a group that CONTAINS A BRANCH; the earlier barrier attempts on this body were never logged): the whole if (flags != 0) arm group wrapped in one do-while(0) is WORSE - 97.68% / 604 / 151 with 102 differing lines against 72, i.e. the barrier does move the map but rotates the arms' a-registers further from retail. Reverted. Combined with round 433's -dg arithmetic (pVoice 8 refs/96 insns, counter 13/95; the flip needs 14 or 8 refs) the t0/t1 mirror stays closed.
// Reading aid for the next lane: the neighbour SoundSpuMemoryAllocateBlock and SoundApplyPendingKeyOff in this unit are matched 2.6.0 bodies with the same loop shape, so the arm temp order is about the ONE-operand adsr arms only (rounds 596/636): fix (b) alone lands about 99.2 and (a) is the wall.
// Round 747 re-measure: 98.51% / retail's exact 604 bytes / 151 insns / 72 differing lines, round 658's three residuals unchanged ((a) t0 voice-base vs t1 counter mirror, (b) the one-operand adsr arms keep one register for the load-AND-sum chain where retail keeps the word in a0 and the AND in a fresh v1, (c) the a2 giv and post-loop reload that follow (a)). No new axis attempted this round and none available: round 433's -dg arithmetic (pVoice 8 refs/96 insns, counter 13/95; the flip needs 14 or 8) is a proof, round 678's do-while(0) barrier on the whole arm group measured 97.68, and (b) alone lands about 99.2 so it cannot close the function. No permuter run (98.51 < 99, and one 4-minute run on this body was base=225 best=225).
/*
// PARK_LIVE: 98.51% 604 bytes / 151 insns, retail 604/151
void func_8003E900(void) {
    SpuUnion* pSpu;
    SPU_VOICE_REG* pVoice;
    SoundVoiceData* pChannel;
    SoundVoiceData** pChannels;
    u16 flags;
    u32 revModeMask;
    u32 noiseModeMask;
    u32 chanFmMask;
    u32 updateMask;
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
                if (flags & 0x1) {
                    pVoice->volume.left = pChannel->volume.left;
                    pVoice->volume.right = pChannel->volume.right;
                }
                if (flags & 0x4) {
                    pVoice->pitch = pChannel->pitch;
                }
                if (flags & 0x8) {
                    pVoice->addr = pChannel->startAddress >> 3;
                    pVoice->loop_addr = pChannel->loopAddress >> 3;
                }
                if (flags & 0x10) {
                    pVoice->adsr[0] = (pVoice->adsr[0] & 0xFF) + (pChannel->attackRate << 8) +
                        ((pChannel->attackMode >> 2) << 15);
                }
                if (flags & 0x20) {
                    pVoice->adsr[0] = (pVoice->adsr[0] & 0xFF0F) + (pChannel->adsrDR << 4);
                }
                if (flags & 0x40) {
                    pVoice->adsr[1] = (pVoice->adsr[1] & 0x3F) + (pChannel->sustainRate << 6) +
                        ((pChannel->sustainMode >> 1) << 14);
                }
                if (flags & 0x80) {
                    pVoice->adsr[1] = (pVoice->adsr[1] & 0xFFC0) +
                        (pChannel->releaseRate + ((pChannel->releaseMode >> 2) << 5));
                }
                if (flags & 0x100) {
                    pVoice->adsr[0] = (pVoice->adsr[0] & 0xFFF0) + pChannel->adsrSR;
                }
                updateMask |= flags & 0x7000;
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

    pSpu = g_pSoundSpuRegisters;
    if (updateMask & 0xFFFF) {
        if (updateMask & 0x1000) {
            pSpu->_rxx.chan_fm[0] = chanFmMask;
            pSpu->_rxx.chan_fm[1] = chanFmMask >> 16;
        }
        if (updateMask & 0x2000) {
            pSpu->_rxx.noise_mode[0] = noiseModeMask;
            pSpu->_rxx.noise_mode[1] = noiseModeMask >> 16;
        }
        if (updateMask & 0x4000) {
            pSpu->_rxx.rev_mode[0] = revModeMask;
            pSpu->_rxx.rev_mode[1] = revModeMask >> 16;
        }
    }

    keyOnFlags = g_SoundKeyOnFlags;
    if (keyOnFlags != 0) {
        pSpu->_rxx.key_on[0] = keyOnFlags;
        pSpu->_rxx.key_on[1] = keyOnFlags >> 16;
        g_SoundKeyOnFlags = 0;
    }
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/sound", func_8003E900);









void SoundApplyPendingKeyOff(void) {
    u32 flags = g_unk_VoicesNeedingProcessing;
    SpuUnion* pSpu = g_pSoundSpuRegisters;
    SPU_VOICE_REG* pVoice = pSpu->_rxx.voice;
    u32 keyOffHi;
    s32 i;

    if (flags != 0) {
        i = 0;
        do {
            if (flags & (1 << i)) {
                pVoice->adsr[1] = (pVoice->adsr[1] & 0xFFC0) | 6;
            }
            i++;
            pVoice++;
        } while (i < NUM_VOICES);
    }

    flags = g_SoundKeyOffFlags | g_unk_VoicesNeedingProcessing;
    if (flags != 0) {
        keyOffHi = flags >> 0x10;
        pSpu->_rxx.key_off[0] = flags;
        pSpu->_rxx.key_off[1] = keyOffHi;
        g_unk_VoicesNeedingProcessing = 0;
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

    if (pManager->flags & SOUND_MANAGER_FLAG_STOP_PENDING) {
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

                if (g_SoundControlFlags & 0x100) {
                    if (pan < SOUND_PAN_CENTER) {
                        right = (pan * 0x5A00) >> 14;
                        left = SOUND_PAN_MAX - ((pan * 0x2500) >> 14);
                    } else {
                        pan = 0x8000 - pan;
                        left = (pan * 0x5A00) >> 14;
                        right = SOUND_PAN_MAX - ((pan * 0x2500) >> 14);
                    }
                    left = (left * scale) >> 15;
                    right = (right * scale) >> 15;
                } else {
                    left = right = (scale * 0x5A00) >> 15;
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
            voiceData->flags = 0xFFFF;
            voiceData->assignedVoice = channelIndex;
            g_SoundChannels[channelIndex] = voiceData;

            // Mark for voice processing
            g_unk_VoicesNeedingProcessing = (1 << channelIndex) | g_unk_VoicesNeedingProcessing;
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
    AudioElement* pElement = pElements;
    AudioEnvelope* pEnvelope;
    u16 statusFlags;
    s16 numElements = count;
    s32 value;
    s32 i;

    do {
        if (pElement->active_flag != 0) {
            pElement->panOffset = 0;
            pElement->volumeOffset = 0;
            pElement->noteOffset = 0;
            if (pElement->activeEnvelopeMask != 0) {
                i = NUM_VOICE_ENVELOPES;
                pEnvelope = pElement->envelopes;
                statusFlags = pElement->status_flags;
                for (; i != 0; i--) {
                    if ((pEnvelope->flags & SOUND_ENVELOPE_FLAG_ENABLED) != 0) {
                        if (pEnvelope->delayCount != 0) {
                            pEnvelope->delayCount--;
                        } else {
                            value = ((s32 (*)(AudioEnvelope*))pEnvelope->pStepHandler)(pEnvelope);
                            if ((s16)pEnvelope->rampLevel < SOUND_ENVELOPE_RAMP_SCALE) {
                                value = (value >> 10) * (s16)pEnvelope->rampLevel;
                                pEnvelope->rampLevel += pEnvelope->rampStep;
                            }
                            value >>= 16;
                            switch (pEnvelope->target) {
                            case 0:
                                pElement->noteOffset += value;
                                statusFlags |= SOUND_STATUS_PLAYING_NTOE;
                                break;
                            case 1:
                                pElement->volumeOffset += value;
                                statusFlags |= SOUND_STATUS_VOLUME_CHANGE;
                                break;
                            case 2:
                                pElement->panOffset += value;
                                statusFlags |= SOUND_STATUS_VOLUME_CHANGE;
                                break;
                            }
                        }
                    }
                    pEnvelope++;
                }
                pElement->status_flags = statusFlags;
            }
        }
        pElement++;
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
extern u16 D_80050924;
extern u8 g_SoundErrorWdsFile[];

void SoundHandleError(s16 errorId) {
    if (!(g_SoundControlFlags & (SOUND_CTL_FLAG_SKIP_DUPLICATE_CHECK | SOUND_CTL_FLAG_ERROR_REPORTED))) {
        g_SoundControlFlags |= SOUND_CTL_FLAG_ERROR_REPORTED;
        g_SoundSpuErrorId = errorId;
        SoundSpuMemoryFreeBlock(0x10000);
        SoundLoadWdsFile(g_SoundErrorWdsFile, NULL);
        SoundAddSedsEntry((SoundFile*)g_SoundErrorSedsFile);
        SoundGetPendingSpuCommandType(SOUND_CTL_FLAG_TRANSFER_BUSY);
        SoundPlaySoundEffectOnFreePair(((u32)D_80050924 << 16) | 1);
    }
}
