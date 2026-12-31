#ifndef SS_SYNTH_H
#define SS_SYNTH_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#if __has_include(<spessasynth_core/soundbank.h>)
#include <spessasynth_core/chorus.h>
#include <spessasynth_core/controller_matrix.h>
#include <spessasynth_core/delay.h>
#include <spessasynth_core/insertion.h>
#include <spessasynth_core/midi_enums.h>
#include <spessasynth_core/reverb.h>
#include <spessasynth_core/soundbank.h>
#include <spessasynth_core/xg_effect.h>
#include <spessasynth_core/gs_equalizer.h>
#else
#include "../midi/midi_enums.h"
#include "../soundbank/soundbank.h"
#include "controller_matrix.h"
#include "dsp/chorus.h"
#include "dsp/delay.h"
#include "dsp/gs_equalizer.h"
#include "dsp/insertion.h"
#include "dsp/reverb.h"
#include "dsp/xg_effect.h"
#endif

#define SS_XG_INSERTION_COUNT 4

#if defined(_MSC_VER) && __has_include("spessasynth_exports.h")
#include "spessasynth_exports.h"
#elif !defined(SPESSASYNTH_EXPORTS)
#define SPESSASYNTH_EXPORTS
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ── Interpolation type ──────────────────────────────────────────────────── */

typedef enum {
	SS_INTERP_LINEAR = 0,
	SS_INTERP_NEAREST = 1,
	SS_INTERP_HERMITE = 2,
	SS_INTERP_SINC = 3
} SS_InterpolationType;

/* ── Sample looping mode ─────────────────────────────────────────────────── */

typedef enum {
	SS_LOOP_NONE = 0,
	SS_LOOP_LOOP = 1,
	SS_LOOP_START_RELEASE = 2, /* unofficial polyphone 2.4 */
	SS_LOOP_LOOP_RELEASE = 3, /* loop, then play to end on release */
	SS_LOOP_ALTERNATING = 4 /* ping-pong loop: forward to the turn point and back */
} SS_SampleLoopingMode;

/* The turn point of an oscillator without an alternating loop, above any sample
 * index (upstream wavetable_oscillator.ts ALTERNATING_OFF). An alternating loop
 * is played as a forward loop twice as long (minus the two turn points); every
 * index above the turn reads its reflection, 2 * turn - index. */
#define SS_ALTERNATING_OFF 0x3fffffff

/* ── AudioSample (wavetable oscillator state) ────────────────────────────── */

typedef struct {
	const float *sample_data; /* non-owning ptr into SS_BasicSample.audio_data */
	size_t sample_data_len;
	double playback_step; /* base playback rate */
	double cursor; /* current read position (fractional) */
	int root_key;
	size_t loop_start;
	size_t loop_end;
	/* For mode 4, loop_end is virtual (doubled) and indices past turn (the
	 * physical loop end minus one) read their reflection. SS_ALTERNATING_OFF
	 * otherwise. */
	int turn;
	size_t end; /* last valid sample index */
	SS_SampleLoopingMode looping_mode;
	bool is_looping;
	bool has_looped;
} SS_AudioSample;

/* ── Timing constants ────────────────────────────────────────────────────── */

/* Shortest a note may sound before its release begins, and the same for a
 * voice cut short by an exclusive class.  Upstream keeps both in
 * synth_constants.ts; they live here rather than in one .c file so a caller in
 * another translation unit cannot quietly substitute its own number. */
#define SS_MIN_NOTE_LENGTH 0.03
#define SS_MIN_EXCLUSIVE_LENGTH 0.07

/* ── Lowpass filter ──────────────────────────────────────────────────────── */

typedef struct {
	int resonance_cb;
	int type; /* SFe filter type: 0 lowpass, 1 highpass, 2 bandpass, 3 peak, 4 notch */
	double current_initial_fc; /* current smoothed cutoff, abs cents */
	double last_target_cutoff;
	double a0, a1, a2, a3, a4; /* biquad coefficients */
	double x1, x2; /* input history */
	double y1, y2; /* output history */
	bool initialized;
	double max_cutoff; /* Hz: sample_rate * 0.45 */
	double smoothing_step; /* cents per block: 300 * 44100 / sample_rate */
	uint32_t sample_rate;
} SS_LowpassFilter;

void SPESSASYNTH_EXPORTS ss_lowpass_filter_init(SS_LowpassFilter *f, uint32_t sample_rate);
/* Gates the samples in buffer by the ramping gain and adds the gated audio to
 * accum, so a voice can be summed into a channel's mono voice-send group.
 * Upstream 4.4 keeps the whole voice chain in float64: the interpolated sample
 * is never rounded to float32 before the filter and gain. */
void SPESSASYNTH_EXPORTS ss_lowpass_filter_apply(SS_LowpassFilter *f,
                                                 const int16_t *modulated_generators,
                                                 const double *buffer, double *accum, int count,
                                                 double fc_excursion, double smoothing,
                                                 double gain, double gain_inc);

/* ── Volume envelope ─────────────────────────────────────────────────────── */

typedef enum {
	SS_VOLENV_DELAY = 0,
	SS_VOLENV_ATTACK = 1,
	SS_VOLENV_HOLD = 2,
	SS_VOLENV_DECAY = 3,
	SS_VOLENV_DECAY2 = 4, /* SFe second decay, between decay and sustain */
	SS_VOLENV_SUSTAIN = 5
} SS_VolumeEnvelopeState;

typedef struct {
	uint32_t sample_rate;
	uint32_t update_interval;
	double output_gain;
	double attenuation_cb;
	SS_VolumeEnvelopeState state;
	uint64_t sample_time;
	double release_start_cb;
	uint64_t release_start_time_samples;
	uint64_t attack_duration;
	uint64_t decay_duration;
	uint64_t decay2_duration;
	uint64_t release_duration;
	double sustain_cb;
	double sustain2_cb; /* SFe: level the second decay ends on (= sustain_cb without decay2) */
	uint64_t delay_end;
	uint64_t attack_end;
	uint64_t hold_end;
	uint64_t decay_end;
	uint64_t decay2_end;
	bool entered_release;
	bool can_end_on_silent_sustain;
	bool starts_at_peak; /* no delay/attack: first block starts at peak, not silence */
} SS_VolumeEnvelope;

/* ── Modulation envelope ─────────────────────────────────────────────────── */

typedef struct {
	double attack_duration;
	double decay_duration;
	double hold_duration;
	double release_duration;
	double sustain_level;
	double delay_end;
	double attack_end;
	double hold_end;
	double decay_end;
	double release_start_time;
	double release_start_level;
	double current_value;
	bool entered_release;
} SS_ModulationEnvelope;

/* The generator indices one modulation envelope reads. Upstream shares one
 * ModulationEnvelope class between the SF2 modEnv and the SFe modEnv2 via an
 * index table; this mirrors that design so the envelope code stays singular. */
typedef struct {
	uint8_t delay;
	uint8_t attack;
	uint8_t hold;
	uint8_t decay;
	uint8_t sustain;
	uint8_t release;
	uint8_t key_num_to_hold;
	uint8_t key_num_to_decay;
} SS_ModulationEnvelopeGens;

extern const SS_ModulationEnvelopeGens SPESSASYNTH_EXPORTS SS_MOD_ENV_GENERATORS;
extern const SS_ModulationEnvelopeGens SPESSASYNTH_EXPORTS SS_MOD_ENV_2_GENERATORS;

/* ── Per-key drum parameters (XG / GS) ───────────────────────────────────── */

typedef struct {
	double pitch; /* pitch offset in cents (default 0) */
	double gain; /* gain multiplier (default 1) */
	uint8_t exclusive_class; /* exclusive class override (default 0 = off) */
	uint8_t pan; /* pan 1-127 (64=center, 0=random), default 64 */
	int16_t filter_cutoff; /* GS drum filter cutoff NRPN 0x14; -1 = unset, use channel CC74 */
	int16_t filter_resonance; /* GS drum filter resonance NRPN 0x15; -1 = unset, use channel CC71 */
	double reverb_gain; /* reverb send multiplier (default 0) */
	double chorus_gain; /* chorus send multiplier (default 1) */
	double delay_gain; /* delay send multiplier (default 1) */
	bool rx_note_on; /* receive note on (default true) */
	bool rx_note_off; /* receive note off, fast-kill on off (default false) */
} SS_DrumParameters;

/* ── GS user drum sets (programs 64/65) ──────────────────────────────────── */

/* One key of a user drum set: a binding to a source kit/key plus drum params.
 * Port of upstream UserDrumSetParameter. Pitch coarse is in semitones relative
 * to 60 (SysEx data - 60); the program-change commit converts it to cents. */
typedef struct {
	uint8_t source_drum_set; /* source kit bank LSB (default 2 = SC-88 map) */
	uint8_t program; /* source kit program (default 0) */
	uint8_t source_note; /* source key within that kit (default = this key) */
	int pitch_coarse; /* semitones, data - 60 (default 0) */
	int pitch_fine; /* cents (default 0) */
	uint8_t level; /* 0-127 (default 120) */
	uint8_t assign_group; /* exclusive class (default 0) */
	uint8_t pan; /* 0-127 (default 64) */
	uint8_t reverb_send; /* 0-127 */
	uint8_t chorus_send; /* 0-127 (default 0) */
	uint8_t variation_send; /* 0-127 (default 0) */
	bool rx_note_on; /* default true */
	bool rx_note_off; /* default false */
} SS_UserDrumKey;

typedef struct {
	SS_UserDrumKey keys[128];
} SS_UserDrumSet;

#define SS_GS_USER_DRUM_1 64
#define SS_GS_USER_DRUM_2 65
#define SS_USER_DRUM_SET_COUNT 2

void ss_user_drum_set_reset(SS_UserDrumSet *s);

/* ── Voice ───────────────────────────────────────────────────────────────── */

struct SS_Processor; /* forward */

typedef struct SS_Voice {
	SS_AudioSample sample;
	SS_LowpassFilter filter;
	SS_VolumeEnvelope volume_env;
	SS_ModulationEnvelope modulation_env;
	SS_ModulationEnvelope mod_env2; /* SFe second modulation envelope */

	const SS_BasicPreset *preset; /* non-owning */

	double gain;
	int16_t generators[SS_GEN_COUNT];
	int16_t modulated_generators[SS_GEN_COUNT];

	SS_Modulator *modulators; /* owned copy */
	size_t modulator_count;
	size_t modulator_capacity; /* allocated slots; retained across pool reuse */

	double resonance_offset;
	bool is_active;
	bool is_in_release;
	bool has_rendered; /* set to true after the first render call */

	/* Which note-on on this channel's midi_note started this voice; a
	 * note-off only releases voices carrying the matching id. */
	uint32_t note_id;

	int velocity;
	int midi_note;
	int pressure;
	int target_key;
	int sound_bank_key;

	double start_time;
	double release_start_time; /* INFINITY = not yet released */

	int current_tuning_cents;
	double current_tuning_calculated;
	double current_pan;
	bool override_pan_active;
	double override_pan;

	int portamento_from_key; /* -1 = off */
	double portamento_duration;

	/* LFO phase accumulators [0,1), initialized to 0.25 */
	double vib_lfo_start_time;
	double mod_lfo_start_time;
	double vib_lfo_phase;
	double mod_lfo_phase;
	double vib_lfo_fade; /* depth fade-in seconds, 0 = none (SFe) */
	double mod_lfo_fade;

	int exclusive_class;

	double pitch_offset; /* per-voice pitch offset in cents (drum params) */
	double reverb_send; /* per-voice reverb send multiplier */
	double chorus_send; /* per-voice chorus send multiplier */
	double delay_send; /* per-voice delay send multiplier */

	/**
	 * In timecents, where zero means disabled (use the modulatedGenerators table).
	 * Used for exclusive notes and killing notes.
	 */
	int override_release_vol_env;
} SS_Voice;

/* ── Voice pool ──────────────────────────────────────────────────────────── */
/*
 * A global free-list of retired SS_Voice structures, owned by the processor.
 * Finished voices are returned here instead of being freed, so the next
 * note-on recycles the structure (and its modulator array) rather than
 * allocating from scratch.  Mirrors the voice reuse upstream introduced in
 * spessasynth_core 4.1.0.
 */
typedef struct {
	SS_Voice **free_list; /* owned: recycled, currently-unused voices */
	size_t free_count;
	size_t free_capacity;
} SS_VoicePool;

/*
 * Acquires a voice (recycled from the processor's pool when possible) and
 * initializes it for playback.  `proc` may be NULL, in which case the voice
 * is allocated directly and must be returned with ss_voice_free().
 */
SS_Voice SPESSASYNTH_EXPORTS *ss_voice_create(struct SS_Processor *proc,
                                              uint32_t sample_rate,
                                              const SS_BasicPreset *preset,
                                              const SS_AudioSample *audio_sample,
                                              int midi_note, int velocity,
                                              double current_time, int target_key, int sound_bank_key,
                                              const int16_t *generators,
                                              const SS_Modulator *modulators, size_t mod_count);
/*SS_Voice SPESSASYNTH_EXPORTS *ss_voice_copy(const SS_Voice *src, double current_time, int sound_bank_key);*/

/* Returns a finished voice to the processor's pool for later reuse.
 * When `proc` is NULL the voice is freed outright. */
void SPESSASYNTH_EXPORTS ss_voice_pool_release(struct SS_Processor *proc, SS_Voice *v);
/* Frees every pooled voice and the pool's backing array. */
void SPESSASYNTH_EXPORTS ss_voice_pool_free(SS_VoicePool *pool);
/* Frees a single voice structure outright (does not touch the pool). */
void SPESSASYNTH_EXPORTS ss_voice_free(SS_Voice *v);

/* ── Custom controller indices ───────────────────────────────────────────── */

typedef enum {
	SS_CUSTOM_CTRL_TUNING = 0,
	SS_CUSTOM_CTRL_TRANSPOSE_FINE = 1,
	SS_CUSTOM_CTRL_MODULATION_MULTIPLIER = 2,
	SS_CUSTOM_CTRL_MASTER_TUNING = 3,
	SS_CUSTOM_CTRL_TUNING_SEMITONES = 4,
	SS_CUSTOM_CTRL_SF2_NRPN_GENERATOR_LSB = 5,
	SS_CUSTOM_CTRL_COUNT = 6
} SS_CustomController;

/* ── MIDI channel ────────────────────────────────────────────────────────── */

#define SS_MIDI_CONTROLLER_COUNT 147
#define SS_CHANNEL_COUNT 16

#define NON_CC_INDEX_OFFSET 128

enum { GENERATOR_OVERRIDE_NO_CHANGE_VALUE = 32767 };

struct SS_Processor; /* forward */

/* ── System and MIDI parameters ───────────────────────────────────────────── */
/*
 * Parameters are organized into a 2x2 matrix, mirroring the upstream
 * TypeScript implementation:
 *
 *               | system (API only)        | MIDI (set by MIDI messages) |
 *   ------------+--------------------------+-----------------------------+
 *   global      | SS_GlobalSystemParameter | SS_GlobalMIDIParameter      |
 *   per-channel | SS_ChannelSystemParameter| SS_ChannelMIDIParameter     |
 *
 * "system" parameters can only be changed through the API.
 * "MIDI" parameters are set by MIDI messages (System Exclusive, RPN, ...).
 *
 * The shared numeric parameters (gain, pan, key_shift, fine_tune) of all
 * four structures are summed together by ss_channel_update_internal_params()
 * into the channel's current_* aggregate fields used during rendering.
 */

/* Tri-state value for nullable per-channel system overrides:
 * SS_PARAM_UNSET means "fall back to the global parameter". */
#define SS_PARAM_UNSET (-1)

/**
 * Global system parameters. These can only be changed through the API.
 */
typedef struct {
	bool effects_enabled; /* whether reverb/chorus/delay/insertion run */
	bool events_enabled; /* whether the event callback fires */
	int voice_cap; /* maximum number of simultaneous voices */
	bool auto_allocate_voices; /* allocate instead of stealing at the cap */

	double reverb_gain; /* 0..n, 1 == 100% reverb */
	bool reverb_lock; /* prevent MIDI edits of the reverb */
	double chorus_gain; /* 0..n, 1 == 100% chorus */
	bool chorus_lock; /* prevent MIDI edits of the chorus */
	double delay_gain; /* 0..n, 1 == 100% delay */
	bool delay_lock; /* prevent MIDI edits of the delay */
	bool insertion_effect_lock; /* prevent MIDI edits of the insertion EFX */
	bool equalizer_lock; /* prevent MIDI edits of the GS equalizer */
	bool drum_lock; /* prevent MIDI edits of the drum parameters */
	/* Upstream keeps a second lock here: drum_lock guards the per-key drum
	 * parameters of a part, user_drum_lock guards the GS user kit bindings
	 * (SysEx 0x21), the commit that copies them into a part, and the reset of
	 * the kits themselves. */
	bool user_drum_lock;
	/* Upstream gates the XG reverb/chorus/variation blocks and the four EFFECT
	 * 2 units with four flags separate from the GS ones above: locking the GS
	 * reverb macro does not lock the XG reverb block, and vice versa. */
	bool xg_reverb_lock;
	bool xg_chorus_lock;
	bool xg_variation_lock;
	bool xg_insertion_lock;

	/* Upstream's XG variation bus has its own gain, separate from the GS
	 * delay_gain above: in XG mode a part's variation send is scaled by this,
	 * in every other mode by delay_gain. */
	double xg_variation_gain; /* 0..n, 1 == 100% variation */

	bool black_midi_mode; /* force note killing instead of releasing */
	int device_id; /* SysEx device ID, -1 accepts all */
	/* Some synths (most notably Microsoft GS Wavetable Synth) treat the coarse
	 * tune RPN as a semitone pitch change rather than a true key shift; when
	 * this is set, the MIDI key shift layers move the pitch instead of the
	 * keyboard mapping. */
	bool pitch_based_key_shift;
	/* The custom NRPN vibrato (rate/depth/delay) with its own oscillator, off
	 * by default so songs that use those NRPNs as controller aliases render
	 * unchanged. */
	bool custom_vibrato;

	/* Shared with channel: summed into the channel current_* aggregates. */
	double gain; /* master gain, 1 == 100% */
	double pan; /* master pan, -1 left .. 1 right */
	double key_shift; /* global key shift in semitones (drums ignore) */
	double fine_tune; /* global tuning in cents (drums ignore) */

	SS_InterpolationType interpolation_type;
	bool nrpn_param_lock; /* prevent changing parameters via NRPN */
	bool monophonic_retrigger; /* MS GS Wavetable-style note retrigger */
} SS_GlobalSystemParameter;

/**
 * Global MIDI parameters. These are set by MIDI System Exclusive messages.
 */
typedef struct {
	SS_MIDISystem system; /* GM, GM2, GS, XG */
	double key_shift; /* global key shift in semitones (drums ignore) */
	double fine_tune; /* global tuning in cents (drums ignore) */
	double gain; /* global volume gain */
	double pan; /* global panning, -1 left .. 1 right */
} SS_GlobalMIDIParameter;

/**
 * Per-channel system parameters. These can only be changed through the API.
 * The nullable members use SS_PARAM_UNSET to fall back to the global value.
 */
typedef struct {
	bool preset_lock; /* prevent program changes on this channel */
	bool is_muted; /* whether the channel is muted */

	/* The MIDI system in effect when preset_lock was set: channel system checks
	 * keep using this while locked, not the live global system. */
	SS_MIDISystem locked_system;

	/* Shared with the synth: summed into the channel current_* aggregates. */
	double gain; /* channel gain, 1 == 100% */
	double pan; /* channel pan, -1 left .. 1 right */
	double key_shift; /* channel key shift in semitones */
	double fine_tune; /* channel tuning in cents */

	int interpolation_type; /* SS_InterpolationType, or SS_PARAM_UNSET */
	int8_t nrpn_param_lock; /* tri-state, SS_PARAM_UNSET = inherit */
	int8_t monophonic_retrigger; /* tri-state, SS_PARAM_UNSET = inherit */
} SS_ChannelSystemParameter;

/* Drum map identity, matching upstream sysex_data.ts. A part belongs to the
 * drum setup whose number it carries: GS drum parameter SysEx targets map
 * (kit>>4)+1, XG drum setup targets (setup>>4)+2, so the default map written
 * at reset decides which SysEx edits a part accepts at all. */
#define SS_MELODIC_MAP 0
#define SS_DEFAULT_GS_DRUM_MAP 1
#define SS_DEFAULT_XG_DRUM_MAP 2

/* BankSelectHacks.ts: XG and GM2 select drums with the bank number alone, so
 * the mode decides which bank number means "drums" and which one is the
 * neutral default.  126 (XG SFX) is not a drum bank, but it does select a
 * drum kit; GM2 accepts the GS drum bank 120 too (SFe 4.0, section 11.2.2). */
static inline bool ss_midi_system_is_xg_family(SS_MIDISystem system) {
	return system == SS_SYSTEM_XG || system == SS_SYSTEM_GM2;
}

static inline bool ss_bank_selects_xg_drum_kit(unsigned int bank_msb) {
	return bank_msb == 120 || bank_msb == 126 || bank_msb == 127;
}

static inline unsigned int ss_drum_bank_for_system(SS_MIDISystem system) {
	return system == SS_SYSTEM_GM2 ? 120 : 127;
}

static inline unsigned int ss_default_bank_for_system(SS_MIDISystem system) {
	return system == SS_SYSTEM_GM2 ? 121 : 0;
}

/**
 * Per-channel MIDI parameters. These are set by MIDI messages.
 *
 * Note: unlike the upstream TypeScript, pressure, pitch_wheel and
 * pitch_wheel_range remain in the channel's midi_controllers table, and
 * the modulation depth remains a custom controller, so they are not
 * duplicated here.
 */
typedef struct {
	int rx_channel; /* receive channel override (-1 == off) */
	bool poly_mode; /* true = polyphonic, false = monophonic */
	double fine_tune; /* RPN/SysEx fine tuning in cents */
	double key_shift; /* RPN#2/SysEx key shift in semitones */
	bool random_pan; /* random panning for every note */
	int assign_mode; /* voice assignment mode (0=Single, 2=FullMulti) */
	bool efx_assign; /* route voices through the insertion EFX */
	bool eq_enabled; /* this part passes through the GS system equalizer */
	uint8_t cc1; /* CC1 for the GS controller matrix (default 0x10) */
	uint8_t cc2; /* CC2 for the GS controller matrix (default 0x11) */
	uint8_t drum_map; /* GS drum map for SysEx tracking */
	/* GS/XG velocity sense: incoming velocity is scaled by depth/64 and
	 * shifted by (offset - 64) * 2.  Both default to 64, which is unity. */
	uint8_t velocity_sense_depth;
	uint8_t velocity_sense_offset;
	/* XG part parameters. */
	uint8_t dry_level; /* XG dry level (default 127), used when variation is system */
	bool xg_insertion_assigned; /* this part routes through an XG insertion unit */
	int xg_insertion_number; /* XG insertion unit index (-1 none) */
} SS_ChannelMIDIParameter;

/* Selector enums for the parameter setter functions. */

typedef enum {
	SS_GLOBAL_SYS_EFFECTS_ENABLED = 0,
	SS_GLOBAL_SYS_EVENTS_ENABLED,
	SS_GLOBAL_SYS_VOICE_CAP,
	SS_GLOBAL_SYS_AUTO_ALLOCATE_VOICES,
	SS_GLOBAL_SYS_REVERB_GAIN,
	SS_GLOBAL_SYS_REVERB_LOCK,
	SS_GLOBAL_SYS_CHORUS_GAIN,
	SS_GLOBAL_SYS_CHORUS_LOCK,
	SS_GLOBAL_SYS_DELAY_GAIN,
	SS_GLOBAL_SYS_DELAY_LOCK,
	SS_GLOBAL_SYS_INSERTION_EFFECT_LOCK,
	SS_GLOBAL_SYS_DRUM_LOCK,
	SS_GLOBAL_SYS_USER_DRUM_LOCK,
	SS_GLOBAL_SYS_XG_REVERB_LOCK,
	SS_GLOBAL_SYS_XG_CHORUS_LOCK,
	SS_GLOBAL_SYS_XG_VARIATION_LOCK,
	SS_GLOBAL_SYS_XG_INSERTION_LOCK,
	SS_GLOBAL_SYS_BLACK_MIDI_MODE,
	SS_GLOBAL_SYS_DEVICE_ID,
	SS_GLOBAL_SYS_GAIN,
	SS_GLOBAL_SYS_PAN,
	SS_GLOBAL_SYS_KEY_SHIFT,
	SS_GLOBAL_SYS_FINE_TUNE,
	SS_GLOBAL_SYS_INTERPOLATION_TYPE,
	SS_GLOBAL_SYS_NRPN_PARAM_LOCK,
	SS_GLOBAL_SYS_MONOPHONIC_RETRIGGER,
	SS_GLOBAL_SYS_EQUALIZER_LOCK,
	SS_GLOBAL_SYS_XG_VARIATION_GAIN,
	SS_GLOBAL_SYS_PITCH_BASED_KEY_SHIFT,
	SS_GLOBAL_SYS_CUSTOM_VIBRATO
} SS_GlobalSystemParameterType;

typedef enum {
	SS_GLOBAL_MIDI_SYSTEM = 0,
	SS_GLOBAL_MIDI_KEY_SHIFT,
	SS_GLOBAL_MIDI_FINE_TUNE,
	SS_GLOBAL_MIDI_GAIN,
	SS_GLOBAL_MIDI_PAN
} SS_GlobalMIDIParameterType;

typedef enum {
	SS_CHANNEL_SYS_PRESET_LOCK = 0,
	SS_CHANNEL_SYS_IS_MUTED,
	SS_CHANNEL_SYS_GAIN,
	SS_CHANNEL_SYS_PAN,
	SS_CHANNEL_SYS_KEY_SHIFT,
	SS_CHANNEL_SYS_FINE_TUNE,
	SS_CHANNEL_SYS_INTERPOLATION_TYPE,
	SS_CHANNEL_SYS_NRPN_PARAM_LOCK,
	SS_CHANNEL_SYS_MONOPHONIC_RETRIGGER
} SS_ChannelSystemParameterType;

typedef enum {
	SS_CHANNEL_MIDI_RX_CHANNEL = 0,
	SS_CHANNEL_MIDI_POLY_MODE,
	SS_CHANNEL_MIDI_FINE_TUNE,
	SS_CHANNEL_MIDI_KEY_SHIFT,
	SS_CHANNEL_MIDI_RANDOM_PAN,
	SS_CHANNEL_MIDI_ASSIGN_MODE,
	SS_CHANNEL_MIDI_EFX_ASSIGN,
	SS_CHANNEL_MIDI_CC1,
	SS_CHANNEL_MIDI_CC2,
	SS_CHANNEL_MIDI_DRUM_MAP,
	SS_CHANNEL_MIDI_VELOCITY_SENSE_DEPTH,
	SS_CHANNEL_MIDI_VELOCITY_SENSE_OFFSET,
	SS_CHANNEL_MIDI_EQ_ENABLED
} SS_ChannelMIDIParameterType;

/* The custom NRPN vibrato of a part (upstream CustomChannelVibrato): a sine on
 * the voice pitch, owned by the channel rather than the preset, and only read
 * when the custom_vibrato system parameter is set. The first of the three
 * NRPN writes arms a default set, a system reset clears it. */
typedef struct {
	double rate; /* Hz */
	double depth; /* cents */
	double delay; /* seconds after the note starts */
} SS_ChannelVibrato;

#define SS_MAX_SOUND_CHUNK 128

typedef struct SS_MIDIChannel {
	int16_t midi_controllers[SS_MIDI_CONTROLLER_COUNT];
	bool locked_controllers[SS_MIDI_CONTROLLER_COUNT];
	double custom_controllers[SS_CUSTOM_CTRL_COUNT];

	bool last_parameter_is_registered;

	SS_ControllerMatrix matrix;

	SS_ChannelVibrato custom_vibrato;

	int8_t channel_octave_tuning[128];
	double channel_tuning_cents;
	int16_t generator_offsets[SS_GEN_COUNT];
	bool generator_offsets_enabled;
	int16_t generator_overrides[SS_GEN_COUNT];
	bool generator_overrides_enabled;

	/* Upstream keeps two independent drum states per part and they are *not*
	 * interchangeable:
	 * patch_is_gm_gs_drum is the MIDI request (patch.isGMGSDrum) -- which rung
	 * of the preset-selection ladder to take, and what turns a GS part into a
	 * drum part at all.
	 * drum_channel is what the resolved preset actually is (_drumChannel) --
	 * the note-on drum path, voice steal priority and key shift suppression.
	 * Collapsing them makes a part that went melodic keep re-coercing its bank
	 * to the drum bank on every later program change (xg_part_mode_drum_test). */
	bool patch_is_gm_gs_drum;
	bool drum_channel;

	/**
	 * Per-channel system parameters (API only) and MIDI parameters
	 * (set by MIDI messages). See the parameter struct definitions above.
	 */
	SS_ChannelSystemParameter system_params;
	SS_ChannelMIDIParameter midi_params;

	/* Aggregates recomputed by ss_channel_update_internal_params() from the
	 * four parameter structs; consumed on the hot rendering path. */
	double current_gain; /* output gain multiplier */
	double current_pan; /* added pan offset in the -500..500 range */
	double current_tuning; /* added tuning in cents */
	int current_key_shift; /* added key shift in semitones */

	uint8_t bank_msb;
	uint8_t bank_lsb;
	uint8_t program;

	SS_SoundBank *bank; /* non-owning */
	SS_BasicPreset *preset; /* non-owning */

	SS_DrumParameters drum_params[128]; /* per-key drum parameters */

	bool per_note_pitch; /* true when MIDI 2.0 per-note pitch wheel is active */
	int16_t pitch_wheels[128]; /* per-note pitch wheel values (0..16383, 8192 = center) */
	uint8_t poly_pressures[128]; /* per-key poly pressure (0..127), for the matrix */

	/* The last pressed note on this channel.
	 * -1 means none.
	 * This is not a standard paramter and is strictly internal,
	 * mostly because we don't want to send events for every note on message.
	 * It can be set with Portamento Control CC anyway.
	 */
	int8_t last_note;
	/* If the portamento should be executed once regardless of Portamento on/off.
	 * Adhering to the MIDI spec, CC#84 ignores on/off.
	 * This is also not a standard parameter for the same reason as `last_note`
	 */
	bool portamento_force;

	SS_Voice **voices; /* owned */
	size_t voice_count;
	size_t voice_capacity;

	SS_Voice **sustained_voices; /* non-owning, points into voices */
	size_t sustained_count;
	size_t sustained_capacity;

	/* Which notes are physically held down, regardless of what is sounding.
	 * Mono mode reads this to decide which note to fall back to. */
	bool playing_notes[128];

	/* Monophonic mode note priority: the note currently sounding and the
	 * velocity to restore a fallback note with.  -1 when nothing sounds. */
	int last_mono_note;
	int last_mono_velocity;

	/* Pairs each note-off with the note-on it belongs to, so overlapping
	 * note-ons of the same pitch are released one at a time in order
	 * rather than all together. */
	uint32_t note_on_id[128];
	uint32_t note_off_id[128];

	int channel_number;
	struct SS_Processor *synth; /* non-owning back-pointer */

	/* Stereo mix bus, float64 like upstream's outputLeft/outputRight: voice
	 * groups pan into it, and the processor takes a single float32 rounding
	 * per write when it mixes the bus into the destination buffers. */
	double output_left[SS_MAX_SOUND_CHUNK];
	double output_right[SS_MAX_SOUND_CHUNK];
} SS_MIDIChannel;

SS_MIDIChannel SPESSASYNTH_EXPORTS *ss_channel_new(int channel_number, struct SS_Processor *synth);
void SPESSASYNTH_EXPORTS ss_channel_free(SS_MIDIChannel *ch);
/** Default value of every MIDI controller, 14-bit (i.e. already << 7). */
extern const int16_t SPESSASYNTH_EXPORTS ss_default_controller_values[128];

/** The controllers RP-15 resets, shared with the sequencer's seek. */
#define SS_RP15_RESET_CC_COUNT 12
extern const uint8_t SPESSASYNTH_EXPORTS ss_rp15_reset_cc_nums[SS_RP15_RESET_CC_COUNT];

void SPESSASYNTH_EXPORTS ss_channel_note_on(SS_MIDIChannel *ch, int note, int vel, double time);

/** Note-on with control over whether a new note id is consumed.  Pass true
 *  unless retriggering a note as a consequence of a note-off, as monophonic
 *  mode does when falling back to a still-held note. */
void SPESSASYNTH_EXPORTS ss_channel_note_on_ex(SS_MIDIChannel *ch, int note, int vel, double time, bool emit);

/** Cut every voice on a note almost immediately, resetting its id pairing. */
void SPESSASYNTH_EXPORTS ss_channel_kill_note(SS_MIDIChannel *ch, int note, int release_time, double time);
void SPESSASYNTH_EXPORTS ss_channel_note_off(SS_MIDIChannel *ch, int note, double time);
void SPESSASYNTH_EXPORTS ss_channel_all_notes_off(SS_MIDIChannel *ch, double time);
void SPESSASYNTH_EXPORTS ss_channel_all_sound_off(SS_MIDIChannel *ch);
void SPESSASYNTH_EXPORTS ss_channel_controller(SS_MIDIChannel *ch, int cc, int val, double time);
void SPESSASYNTH_EXPORTS ss_channel_program_change(SS_MIDIChannel *ch, int program);

/* Upstream's setDrumFlag / setDrums / setPartMode.  The audible drum state and
 * the MIDI drum request are separate (see SS_MIDIChannel), and only these
 * entry points keep them consistent, so nothing else may write the flags. */
void SPESSASYNTH_EXPORTS ss_channel_set_drum_flag(SS_MIDIChannel *ch, bool is_drum);
bool SPESSASYNTH_EXPORTS ss_channel_refuses_melodic_part(const SS_MIDIChannel *ch);
void SPESSASYNTH_EXPORTS ss_channel_set_drums(SS_MIDIChannel *ch, bool is_drum);
void SPESSASYNTH_EXPORTS ss_channel_set_part_mode(SS_MIDIChannel *ch, int value);
void SPESSASYNTH_EXPORTS ss_channel_pitch_wheel(SS_MIDIChannel *ch, int value, int midi_note, double time);
/* Recompute the controller matrix outputs from the channel's current state. */
void SPESSASYNTH_EXPORTS ss_channel_recompute_matrix(SS_MIDIChannel *ch);
void SPESSASYNTH_EXPORTS ss_channel_reset(SS_MIDIChannel *ch);

/* ── Channel parameters ──────────────────────────────────────────────────── */

/**
 * Sets a per-channel system parameter (API only).
 * Boolean parameters treat any non-zero value as true; the nullable
 * tri-state parameters accept SS_PARAM_UNSET to inherit the global value.
 */
void SPESSASYNTH_EXPORTS ss_channel_set_system_parameter(SS_MIDIChannel *ch,
                                                         SS_ChannelSystemParameterType param,
                                                         double value);

/**
 * Sets a per-channel MIDI parameter. Normally driven by MIDI messages,
 * but also usable through the API.
 */
void SPESSASYNTH_EXPORTS ss_channel_set_midi_parameter(SS_MIDIChannel *ch,
                                                       SS_ChannelMIDIParameterType param,
                                                       double value);

/**
 * Recomputes the channel's current_gain/current_pan/current_tuning/
 * current_key_shift aggregates from the four parameter structs.
 * Called automatically by the parameter setters.
 */
void SPESSASYNTH_EXPORTS ss_channel_update_internal_params(SS_MIDIChannel *ch);

/**
 * Render all voices in this channel into the channel's float64 mix bus
 * (output_left/output_right, cleared here) and accumulate the per-voice
 * effect sends into the given float64 send buffers (NULL to skip).
 * Upstream 4.4 keeps this whole stage in double; the single float32 rounding
 * happens when the processor later mixes the bus into a destination buffer.
 */
void SPESSASYNTH_EXPORTS ss_channel_render(SS_MIDIChannel *ch,
                                           double time_now,
                                           double *reverb,
                                           double *chorus,
                                           double *delay,
                                           uint32_t sample_count);

/* ── Synth processor options ─────────────────────────────────────────────── */

typedef struct {
	bool enable_effects;
	uint32_t voice_cap;
	SS_InterpolationType interpolation;
	/* When true, ss_processor_load_soundbank() and
	 * ss_processor_load_filtered_banks() decode every sample reachable
	 * through the bank's instrument zones before returning.  Trades a
	 * one-time load cost for a real-time-safe synthesis path (no
	 * lazy Vorbis/FLAC decode on the audio thread). */
	bool preload_all_samples;
	/* When true, preload a whole instrument on program change. Less
	 * aggressive an option than the above, and matches what upstream
	 * does by default. */
	bool preload_instruments;
} SS_ProcessorOptions;

/* ── Event callback ──────────────────────────────────────────────────────── */

typedef enum {
	SS_EVENT_NOTE_ON = 0,
	SS_EVENT_NOTE_OFF = 1,
	SS_EVENT_PITCH_WHEEL = 2,
	SS_EVENT_CONTROLLER_CHANGE = 3,
	SS_EVENT_PROGRAM_CHANGE = 4,
	SS_EVENT_PRESET_LIST_CHANGE = 5,
	SS_EVENT_STOP_ALL = 6,
	SS_EVENT_SYSEX = 7
} SS_SynthEventType;

typedef struct {
	SS_SynthEventType type;
	int channel;
	int value1;
	int value2;
} SS_SynthEvent;

typedef void (*SS_EventCallback)(const SS_SynthEvent *event, void *userdata);

/* ── Tuning entry (MIDI Tuning Standard) ─────────────────────────────────── */

typedef struct {
	int midi_note;
	double cent_tuning;
} SS_TuningEntry;

/* ── Processor (synthesis engine) ────────────────────────────────────────── */

/* A mono sum of the voices of one channel that share the pan and the effect
 * send levels (upstream's VoiceSendBuffer, since 4.4.0).  The voices of a
 * group are panned and sent once per block as a single sum, instead of every
 * voice being panned into the output on its own.
 * The send levels are relative to the group, which already carries the voice
 * output gain: mono bus level for GS, stereo send level for XG. */
#define SS_MAX_VOICE_SEND_GROUPS 16
typedef struct {
	double samples[SS_MAX_SOUND_CHUNK];
	int pan_index;
	double reverb;
	double chorus;
	double variation;
} SS_VoiceSendGroup;

/* Registered bank group: one string ID → one SS_FilteredBanks (which
 * may internally contain many filtered banks, as produced by an sflist). */
typedef struct SS_ProcessorBankGroup {
	char *id; /* OWNED */
	SS_FilteredBanks *banks; /* OWNED when external_banks=false; non-owning view otherwise */
	bool external_banks; /* true = caller retains ownership of the SS_SoundBank(s) */
} SS_ProcessorBankGroup;

/** One message held back until the engine clock reaches its timestamp. */
typedef struct SS_QueuedMessage {
	uint8_t *data;
	size_t length;
	int channel_offset;
	double time;
} SS_QueuedMessage;

typedef struct SS_Processor {
	uint32_t sample_rate;
	SS_MIDIChannel *midi_channels[SS_CHANNEL_COUNT * SS_MIDI_PORT_COUNT];
	int channel_count;

	SS_ProcessorBankGroup *bank_groups; /* registered banks, in search order */
	size_t bank_group_count;
	size_t bank_group_allocated;

	int voice_count;
	double current_time; /* seconds */
	/* 1 / sample_rate, precomputed.  Upstream advances its clock by
	 * sampleCount * sampleTime rather than dividing, and the two round
	 * differently in the last bits -- enough to put an event landing exactly
	 * on a block boundary in a different block. */
	double sample_time;

	SS_VoicePool voice_pool; /* recycled voice structures */

	SS_Reverb *reverb;
	SS_Chorus *chorus;
	SS_Delay *delay;
	SS_GSEqualizer *equalizer; /* GS system equalizer (owned) */
	SS_InsertionProcessor *insertion; /* active insertion effect processor (owned) */
	/* EFX CONTROL SOURCE 1/2 and their depths (GS SysEx a3 0x1b-0x1e), plus the
	 * last signed value each source held.  Upstream keeps these on the insertion
	 * block, not the type, so an EFX type change keeps them and re-applies their
	 * offsets to the new type; a depth change only takes effect on the next
	 * matching controller. */
	uint8_t efx_control_source1, efx_control_depth1;
	uint8_t efx_control_source2, efx_control_depth2;
	int8_t efx_control_value1, efx_control_value2;

	float reverb_buffer[SS_MAX_SOUND_CHUNK];
	float chorus_buffer[SS_MAX_SOUND_CHUNK];
	float delay_buffer[SS_MAX_SOUND_CHUNK];
	/* Voice-send accumulators, float64 like upstream's gsReverbSend /
	 * xgReverbSendL: per-group adds stay exact and move into the float32
	 * effect input buffers (upstream's moveSends) at the end of the block,
	 * so each sample is rounded to float32 exactly once. */
	double gs_reverb_send[SS_MAX_SOUND_CHUNK];
	double gs_chorus_send[SS_MAX_SOUND_CHUNK];
	double gs_delay_send[SS_MAX_SOUND_CHUNK];
	float insertion_left[SS_MAX_SOUND_CHUNK]; /* per-block insertion input accumulation buffer */
	float insertion_right[SS_MAX_SOUND_CHUNK];
	float equalizer_left[SS_MAX_SOUND_CHUNK]; /* per-block equalizer input accumulation buffer */
	float equalizer_right[SS_MAX_SOUND_CHUNK];

	/* XG effects: a separate stereo chain (reverb/chorus/variation + 4
	 * insertion units), unlike the GS mono chain above. Owned, allocated at
	 * creation. The variation block doubles as an insertion when its
	 * connection is insertion. */
	SS_XGEffectBlock *xg_reverb;
	SS_XGEffectBlock *xg_chorus;
	SS_XGEffectBlock *xg_variation;
	SS_XGEffectBlock *xg_insertion[SS_XG_INSERTION_COUNT];
	float xg_reverb_input_l[SS_MAX_SOUND_CHUNK];
	float xg_reverb_input_r[SS_MAX_SOUND_CHUNK];
	float xg_chorus_input_l[SS_MAX_SOUND_CHUNK];
	float xg_chorus_input_r[SS_MAX_SOUND_CHUNK];
	float xg_variation_input_l[SS_MAX_SOUND_CHUNK];
	float xg_variation_input_r[SS_MAX_SOUND_CHUNK];
	double xg_reverb_send_l[SS_MAX_SOUND_CHUNK];
	double xg_reverb_send_r[SS_MAX_SOUND_CHUNK];
	double xg_chorus_send_l[SS_MAX_SOUND_CHUNK];
	double xg_chorus_send_r[SS_MAX_SOUND_CHUNK];
	double xg_variation_send_l[SS_MAX_SOUND_CHUNK];
	double xg_variation_send_r[SS_MAX_SOUND_CHUNK];
	bool xg_variation_insertion; /* variation connection: true insertion, false system */

	double mix_buffer[SS_MAX_SOUND_CHUNK];

	/* Voice-send groups for the channel that is rendering: reused per channel,
	 * each one emptied when it is mixed, so they are all silent between
	 * channels. shared_voice_group takes the voices that do not fit into the
	 * group list and is mixed as soon as such a voice renders. */
	SS_VoiceSendGroup voice_groups[SS_MAX_VOICE_SEND_GROUPS];
	SS_VoiceSendGroup shared_voice_group;
	int voice_group_count;

	float interleave_left[SS_MAX_SOUND_CHUNK];
	float interleave_right[SS_MAX_SOUND_CHUNK];

	/**
	 * Global system parameters (API only) and MIDI parameters
	 * (set by MIDI System Exclusive). See the parameter struct definitions.
	 */
	SS_GlobalSystemParameter system_params;
	SS_GlobalMIDIParameter midi_params;
	SS_TuningEntry **tunings; /* [128][128] MTS tuning grid, or NULL */
	SS_UserDrumSet user_drum_sets[SS_USER_DRUM_SET_COUNT]; /* GS user drum kits */
	/* The kits are presets in their own right, like upstream's UserDrumSet:
	 * resolution hands one to a part when a GS drum request at program 64/65
	 * is not answered by a drum preset at that same program.  They carry no
	 * zones -- the sound behind each key comes from its binding, resolved at
	 * note-on.  Upstream additionally lists the kits in its preset list when no
	 * bank kit occupies their MIDI address; the C port has no preset-list API,
	 * so that half has nothing to report. */
	SS_BasicPreset user_drum_presets[SS_USER_DRUM_SET_COUNT];
	/* Voice data cache for user kits, mirroring upstream's cachedVoices for
	 * UserDrumSet: a kit key's sample resolution is computed at first use and
	 * stays audible until the kit is *committed* -- a program change to the
	 * kit purges this cache and copies the current bindings into the part's
	 * live drum parameters.  DT1 user drum writes alone change the bindings
	 * but stay inaudible until that commit (the gs_user_drum_set_test checks
	 * exactly this).  Keyed [kit][key][velocity]; NULL = not resolved yet.
	 * Silent resolutions cache a non-NULL entry with count 0. */
	SS_SynthesisData *user_drum_voice_cache[SS_USER_DRUM_SET_COUNT][128][128];
	uint16_t user_drum_voice_cache_count[SS_USER_DRUM_SET_COUNT][128][128];
	double pan_left, pan_right;
	double volume_envelope_smoothing_factor;
	double filter_smoothing_factor;
	double pan_smoothing_factor;

	bool delay_active; /* whether the delay effect has been activated via sysex */
	bool custom_channel_numbers; /* whether any channel uses a non-default rx_channel */
	bool insertion_active; /* true once any channel has insertion_enabled */

	SS_EventCallback event_callback;
	void *event_userdata;

	SS_ProcessorOptions options;

	int port_select_channel_offset;

	/* Deferred messages, ordered by time.  Upstream's synthesizer keeps the
	 * same queue: a message stamped later than the engine clock waits here
	 * until a render call catches up to it, so a host may schedule ahead of
	 * the block currently being mixed. */
	struct SS_QueuedMessage *event_queue;
	size_t event_queue_count;
	size_t event_queue_allocated;

	/* Random generator state, stepped by ss_random_next.  Per processor
	 * rather than global so two synthesizers in one program cannot draw from
	 * each other's sequence; seeded at creation and deliberately not reset,
	 * since upstream's generator runs unbroken for the life of the engine. */
	uint32_t random_state;
} SS_Processor;

/**
 * Upstream's `preset instanceof UserDrumSet`.  The kits are processor-owned,
 * so membership in that array is the identity test: it says the part plays the
 * kit's per-key bindings rather than a preset's own zones.  Returns the kit
 * index, or -1 for any other preset.
 */
static inline int ss_preset_user_drum_set(const SS_Processor *proc,
                                          const SS_BasicPreset *preset) {
	if(!proc || !preset) return -1;
	if(preset < proc->user_drum_presets ||
	   preset >= proc->user_drum_presets + SS_USER_DRUM_SET_COUNT)
		return -1;
	return (int)(preset - proc->user_drum_presets);
}

/**
 * The processor is not really thread safe. Either the event functions, or the render
 * functions may be used from exactly one thread at a time, but not both simultaneously.
 * It is suggested to use the provided mutex object to guard calls to the event posting
 * functions to separate them from calls to the render functions. Also, rendering may
 * not be called multiple times from different threads, either.
 *
 * Actually, there is no guarantee what will happen if you do either of the above things
 * in practice, calling functions simultaneously. Undefined behavior! It's not designed
 * to expect the functions to overlap with each other. It may just explode spectacularly!
 *
 * The insert variable declares that the bank should be inserted at the top of the list.
 */
SS_Processor SPESSASYNTH_EXPORTS *ss_processor_create(uint32_t sample_rate,
                                                      const SS_ProcessorOptions *opts);
void SPESSASYNTH_EXPORTS ss_processor_free(SS_Processor *proc);

/**
 * Submit a raw MIDI message, honouring its timestamp the way upstream's
 * processMessage does: anything stamped later than the engine clock is queued
 * and applied by the first render call that reaches it, anything else is
 * applied immediately.
 *
 * Voices are always stamped with the engine clock, never with @p time --
 * the timestamp schedules the message, it does not date the sound.  Event
 * timing is quantized to the render block by design, since the engine ramps
 * gain, pan and filter parameters across a whole block.
 *
 * @param data      message bytes, status byte first; a SysEx starts with 0xF0.
 * @param length    length of @p data in bytes.
 * @param channel_offset added to the message's channel, for multi-port setups.
 * @param time      seconds on the engine clock.
 */
void SPESSASYNTH_EXPORTS ss_processor_process_message(SS_Processor *proc,
                                                      const uint8_t *data,
                                                      size_t length,
                                                      int channel_offset,
                                                      double time);

SS_SoundBank SPESSASYNTH_EXPORTS *ss_processor_get_soundbank(SS_Processor *proc, const char *id);
bool SPESSASYNTH_EXPORTS ss_processor_load_soundbank(SS_Processor *proc,
                                                     SS_SoundBank *bank, const char *id, int offset,
                                                     bool insert);
/**
 * Register a pre-built SS_FilteredBanks (e.g. from sflist_load) under an ID.
 * Ownership of `banks` transfers to the processor on success.  On removal,
 * the underlying SS_SoundBanks are freed unless remove is called with
 * dontfree=true.
 */
bool SPESSASYNTH_EXPORTS ss_processor_load_filtered_banks(SS_Processor *proc,
                                                          SS_FilteredBanks *banks, const char *id,
                                                          bool insert);
bool SPESSASYNTH_EXPORTS ss_processor_remove_soundbank(SS_Processor *proc, const char *id, bool dontfree);

/**
 * Resolve a preset across all currently registered bank groups, honoring
 * each filtered bank's channel range.  target_channel may be -1 to
 * ignore channel filtering.
 */
SS_BasicPreset SPESSASYNTH_EXPORTS *ss_processor_resolve_preset(SS_Processor *proc,
                                                                int target_channel,
                                                                uint8_t program,
                                                                uint16_t bank_msb,
                                                                uint16_t bank_lsb,
                                                                bool is_drum);

/**
 * Main render call. Mixes into the provided float buffers.
 *
 * Due to how the timing of LFOs, Vibrato/Tremolo, etc. work, it is best to always
 * render in increments of the SS_MAX_SOUND_CHUNK unit declared elsewhere in this
 * file. It will always mix in increments of that, but will mix less if requested.
 *
 * Instead, render in increments of that sample count, and use finer offsets to the
 * timestamp parameter to the event functions.
 *
 * These functions clear the buffer automatically first.
 */
void SPESSASYNTH_EXPORTS ss_processor_render(SS_Processor *proc,
                                             float *out_left, float *out_right,
                                             uint32_t sample_count);

void SPESSASYNTH_EXPORTS ss_processor_render_interleaved(SS_Processor *proc,
                                                         float *out, uint32_t sample_count);
/**
 * These event functions all accept an absolute timestamp, `t`, which is in seconds
 * elapsed since the creation of the SS_Processor.
 */
void SPESSASYNTH_EXPORTS ss_processor_note_on(SS_Processor *proc, int ch, int note, int vel, double t);
void SPESSASYNTH_EXPORTS ss_processor_note_off(SS_Processor *proc, int ch, int note, double t);
void SPESSASYNTH_EXPORTS ss_processor_control_change(SS_Processor *proc, int ch, int cc, int val, double t);
void SPESSASYNTH_EXPORTS ss_processor_program_change(SS_Processor *proc, int ch, int program, double t);
void SPESSASYNTH_EXPORTS ss_processor_pitch_wheel(SS_Processor *proc, int ch, int value, int midi_note, double t);
void SPESSASYNTH_EXPORTS ss_processor_channel_pressure(SS_Processor *proc, int ch, int pressure, double t);
void SPESSASYNTH_EXPORTS ss_processor_poly_pressure(SS_Processor *proc, int ch, int note, int pressure, double t);

/*
 * This function takes a pointer to the inner message, not counting the leading 0xf0
 * or trailing 0xf7. It is up to the caller to validate that those are present in the
 * source, but exclude them when passing the buffer and size to this message.
 */
void SPESSASYNTH_EXPORTS ss_processor_sysex(SS_Processor *proc, const uint8_t *data, size_t len, double t);

/**
 * This reset takes place immediately, but does not reset the internal absolute
 * time position of the synthesizer, which counts up monotonically every time
 * samples are rendered.
 */
/** Recompute which effect buses are active from the current send levels and
 *  channel assignments.  Call after changing a delay send or an EFX
 *  assignment; the reset does it too. */
void SPESSASYNTH_EXPORTS ss_processor_update_active_effects(SS_Processor *proc);

/* GS EFX control sources (upstream's GSInsertionBlock state).  Their defaults
 * go back with the insertion block; the offsets they produce go to whichever
 * type is running, which an EFX type change has to re-apply. */
void SPESSASYNTH_EXPORTS ss_processor_reset_efx_control(SS_Processor *proc);
void SPESSASYNTH_EXPORTS ss_processor_apply_efx_control(SS_Processor *proc);

/**
 * Resets every channel under the given MIDI system, which is applied before
 * the channels are reset so each one adopts that system's default drum map
 * and bank. ss_processor_system_reset uses the GS default.
 */
void SPESSASYNTH_EXPORTS ss_processor_system_reset_to(SS_Processor *proc, SS_MIDISystem system);

void SPESSASYNTH_EXPORTS ss_processor_system_reset(SS_Processor *proc);

/* ── Global parameters ───────────────────────────────────────────────────── */

/**
 * Sets a global system parameter (API only).
 * Boolean parameters treat any non-zero value as true.
 */
void SPESSASYNTH_EXPORTS ss_processor_set_system_parameter(SS_Processor *proc,
                                                           SS_GlobalSystemParameterType param,
                                                           double value);

/**
 * Sets a global MIDI parameter. Normally driven by MIDI System Exclusive
 * messages, but also usable through the API.
 */
void SPESSASYNTH_EXPORTS ss_processor_set_midi_parameter(SS_Processor *proc,
                                                         SS_GlobalMIDIParameterType param,
                                                         double value);

/**
 * This optional callback will receive events every time either the above event
 * functions are used, or every time a SysEx or N/RPN message triggers one of
 * the above events.
 */
void SPESSASYNTH_EXPORTS ss_processor_set_event_callback(SS_Processor *proc,
                                                         SS_EventCallback cb, void *userdata);

/**
 * One time initialization. It is best if this is called manually, especially
 * if multiple instances of the Processor are ever used in different threads.
 */
void SPESSASYNTH_EXPORTS ss_unit_converter_init(void);

#ifdef __cplusplus
}
#endif

#endif /* SS_SYNTH_H */
