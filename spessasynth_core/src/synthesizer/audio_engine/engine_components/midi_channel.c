/**
 * midi_channel.c
 * Per-MIDI-channel state and note management.
 * Port of midi_channel.ts.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/midi_enums.h>
#include <spessasynth_core/synth.h>
#else
#include "spessasynth/midi/midi_enums.h"
#include "spessasynth/synthesizer/synth.h"
#endif

/* ss_voice_create / ss_voice_pool_release / ss_voice_free are declared in synth.h. */
extern void ss_voice_release(SS_Voice *v, double current_time, double min_note_length);
extern void ss_voice_exclusive_release(SS_Voice *v, double current_time);
extern void ss_voice_compute_modulators(SS_Voice *v, const SS_MIDIChannel *ch, double time);
extern void ss_voice_compute_modulators_for(SS_Voice *v, const SS_MIDIChannel *ch,
                                            double time, int source_uses_cc, int source_index);
extern bool ss_voice_render(SS_Voice *v, const SS_MIDIChannel *ch,
                            double time_now,
                            double *ol, double *or_,
                            double *reverb,
                            double *chorus,
                            double *delay,
                            int sample_count,
                            SS_InterpolationType interp,
                            double vol_smoothing, double filter_smoothing, double pan_smoothing);
extern double ss_abs_cents_to_hz(int cents);
extern size_t ss_preset_get_synthesis_data(const SS_BasicPreset *preset,
                                           int midi_note, int velocity,
                                           SS_SynthesisData **out);
extern void ss_synthesis_data_free_array(SS_SynthesisData *data, size_t count);
extern bool ss_sample_decode(SS_BasicSample *s);

void ss_channel_set_custom_controller(SS_MIDIChannel *ch, SS_CustomController type, double val);
void ss_channel_set_tuning(SS_MIDIChannel *ch, double cents);
extern void ss_channel_reset_system_parameters(SS_MIDIChannel *ch);
extern void ss_channel_reset_midi_parameters(SS_MIDIChannel *ch);
extern void ss_channel_exclusive_release(SS_MIDIChannel *ch, int note, double time);
extern void ss_channel_reset_drum_params(SS_MIDIChannel *ch);
extern void ss_channel_reset_internal(SS_MIDIChannel *ch);
extern void ss_channel_compute_modulators(SS_MIDIChannel *ch, double time);
extern void ss_channel_compute_modulators_for(SS_MIDIChannel *ch, double time,
                                              int source_uses_cc, int source_index);

SS_MIDIChannel *ss_channel_new(int channel_number, struct SS_Processor *synth) {
	SS_MIDIChannel *ch = (SS_MIDIChannel *)calloc(1, sizeof(SS_MIDIChannel));
	if(!ch) return NULL;
	ch->channel_number = channel_number;
	ch->synth = synth;
	/* Initialize both the API-only system parameters and the MIDI
	 * parameters. ss_channel_reset_internal() below resets the MIDI
	 * parameters again, but leaves the system parameters untouched. */
	ss_channel_reset_system_parameters(ch);
	ss_channel_reset_midi_parameters(ch);
	/* Upstream's constructor: only every 16th channel 10 starts as a drum
	 * part, and its drum request follows the default bank's kit
	 * (patch.isGMGSDrum).  ss_channel_reset_internal() settles both through
	 * setDrums() below. */
	ch->drum_channel = ((channel_number % 16) == 9);
	ch->patch_is_gm_gs_drum = ((channel_number % 16) == 9);
	ss_channel_reset_drum_params(ch);
	ss_channel_reset_internal(ch);
	return ch;
}

/* Upstream's setDrumFlag: the audible drum state.  Mono tracking and the
 * current_* aggregates depend on it, so switching must refresh both. */
void ss_channel_set_drum_flag(SS_MIDIChannel *ch, bool is_drum) {
	if(ch->system_params.preset_lock || ch->drum_channel == is_drum) return;
	ch->drum_channel = is_drum;
	/* Mono mode skips drum channels, so the tracked note is stale after a switch. */
	ch->last_mono_note = -1;
	ss_channel_update_internal_params(ch);
}

/* Upstream's channelSystem getter: while the preset is locked, the system
 * captured at lock time stays in effect. */
SS_MIDISystem ss_channel_get_system(const SS_MIDIChannel *ch) {
	if(ch->system_params.preset_lock) return ch->system_params.locked_system;
	return ch->synth ? ch->synth->midi_params.system : SS_SYSTEM_GS;
}

/* Only XG protects its drum part: GM2 lets part 10 turn melodic with bank 121. */
bool ss_channel_refuses_melodic_part(const SS_MIDIChannel *ch) {
	return (ch->channel_number % 16) == 9 &&
	       ss_channel_get_system(ch) == SS_SYSTEM_XG;
}

void ss_channel_set_drums(SS_MIDIChannel *ch, bool is_drum) {
	if(ch->system_params.preset_lock) return;
	const SS_MIDISystem system = ss_channel_get_system(ch);
	if(ss_midi_system_is_xg_family(system)) {
		/* XG and GM2 choose drums by the bank alone: a leftover GM/GS request
		 * would force drums onto whatever bank comes next. */
		ch->patch_is_gm_gs_drum = false;
		if(is_drum) {
			if(ss_bank_msb_is_xg_drum(ch->bank_msb)) return;
			ch->bank_msb = (uint8_t)ss_drum_bank_for_system(system);
		} else {
			if(ss_channel_refuses_melodic_part(ch)) return;
			ch->bank_msb = (uint8_t)ss_default_bank_for_system(system);
		}
		/* The bank move only becomes audible once the kit is re-selected. */
		ss_channel_program_change(ch, ch->program);
		return;
	}
	if(is_drum == ch->patch_is_gm_gs_drum) return;
	/* GS flips drums with the request flag alone; the bank stays put. */
	ch->patch_is_gm_gs_drum = is_drum;
	ss_channel_program_change(ch, ch->program);
	/* The selected preset decides the audible state; without any preset there
	 * is nothing to follow, so take the request. */
	if(!ch->preset) ss_channel_set_drum_flag(ch, is_drum);
}

/* The part mode, set by the GS "USE FOR RHYTHM PART" and the XG "PART MODE"
 * messages alike: 0 is melodic, anything else is a drum part. */
void ss_channel_set_part_mode(SS_MIDIChannel *ch, int value) {
	const bool is_drum = (value != SS_MELODIC_MAP);
	const SS_MIDISystem system = ss_channel_get_system(ch);
	if(ss_midi_system_is_xg_family(system)) {
		if(!is_drum && ss_channel_refuses_melodic_part(ch)) return;
		ch->midi_params.drum_map = (uint8_t)value;
		/* setDrums switches the bank and keeps the program, but switching
		 * *to* drums re-initializes the kit to program 0 -- not, however, if
		 * the part was already a drum part. */
		const bool drums_before = ch->drum_channel;
		ss_channel_set_drums(ch, is_drum);
		if(is_drum && !drums_before) ss_channel_program_change(ch, 0);
		return;
	}
	const uint8_t previous = ch->midi_params.drum_map;
	ch->midi_params.drum_map = (uint8_t)value;
	/* GS resets to the default kit not only when toggling drums, but on any
	 * map change. */
	if(ch->system_params.preset_lock ||
	   (value == (int)previous && is_drum == ch->patch_is_gm_gs_drum)) return;
	ch->bank_msb = 0;
	ch->bank_lsb = 0;
	ch->patch_is_gm_gs_drum = is_drum;
	ss_channel_program_change(ch, 0);
	if(!ch->preset) ss_channel_set_drum_flag(ch, is_drum);
}

void ss_channel_free(SS_MIDIChannel *ch) {
	if(!ch) return;
	/* Retire voices into the processor's pool so their structures (and
	 * modulator buffers) can be reused; the pool itself is freed by
	 * ss_processor_free() after every channel is gone. */
	for(size_t i = 0; i < ch->voice_count; i++)
		ss_voice_pool_release(ch->synth, ch->voices[i]);
	free(ch->voices);
	free(ch->sustained_voices);
	/* The controller matrix is embedded by value; nothing to free. */
	free(ch);
}

void ss_channel_recompute_matrix(SS_MIDIChannel *ch) {
	ss_controller_matrix_recompute(&ch->matrix,
	                               ch->midi_controllers,
	                               ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_PITCH_WHEEL],
	                               ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_CHANNEL_PRESSURE] >> 7,
	                               ch->midi_params.cc1, ch->midi_params.cc2,
	                               ch->poly_pressures,
	                               ch->per_note_pitch ? ch->pitch_wheels : NULL);
}

/* ── Pitch wheel ─────────────────────────────────────────────────────────── */

void ss_channel_pitch_wheel(SS_MIDIChannel *ch, int value, int midi_note, double time) {
	/* value: 0..16383, 8192 = center; midi_note == -1 for channel-wide pitch wheel */
	if(ch->locked_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_PITCH_WHEEL]) return;

	if(midi_note == -1) {
		/* Global pitch wheel: disable per-note mode */
		ch->per_note_pitch = false;
		ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_PITCH_WHEEL] = (int16_t)value;
		ss_channel_compute_modulators_for(ch, time, 0, SS_MODSRC_PITCH_WHEEL);
		ss_channel_recompute_matrix(ch);
	} else {
		/* Per-note pitch wheel */
		if(!ch->per_note_pitch) {
			/* Entering per-note mode: seed all notes with the current global value */
			int16_t current = ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_PITCH_WHEEL];
			for(int i = 0; i < 128; i++) ch->pitch_wheels[i] = current;
		}
		ch->per_note_pitch = true;
		ch->pitch_wheels[midi_note] = (int16_t)value;
		/* Recompute modulators only for active voices on this note */
		for(size_t i = 0; i < ch->voice_count; i++) {
			SS_Voice *v = ch->voices[i];
			if(v && v->is_active && v->midi_note == midi_note) {
				ss_voice_compute_modulators_for(v, ch, time, 0, SS_MODSRC_PITCH_WHEEL);
			}
		}
		ss_channel_recompute_matrix(ch);
	}
}

void ss_channel_set_pitch_wheel_range(SS_MIDIChannel *ch, int value) {
	ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_PITCH_WHEEL_RANGE] = value;
	/* Sounding voices follow RPN 0 through the Pitch Wheel Sensitivity source. */
	if(ch->synth)
		ss_channel_compute_modulators_for(ch, ch->synth->current_time, 0,
		                                   SS_MODSRC_PITCH_WHEEL_RANGE);
}
