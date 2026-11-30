/**
 * reset_controllers.c
 * Per-MIDI-channel controller state reset functions.
 * Port of reset_controllers.ts and friends.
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

/* ── Reset controllers ───────────────────────────────────────────────────── */

/* 1 / cos(pi/4)^2 = 2.0: corrects insertion send levels from 0-1 to 0-2 range */
#define EFX_SENDS_GAIN_CORRECTION 2.0f

extern void ss_channel_set_custom_controller(SS_MIDIChannel *ch, SS_CustomController type, double val);
extern void ss_channel_reset_midi_parameters(SS_MIDIChannel *ch);
extern SS_MIDISystem ss_channel_get_system(const SS_MIDIChannel *ch);

static void reset_generator_overrides(SS_MIDIChannel *ch) {
	for(int i = 0; i < SS_GEN_COUNT; i++)
		ch->generator_overrides[i] = GENERATOR_OVERRIDE_NO_CHANGE_VALUE;
	ch->generator_overrides_enabled = false;
}

static void reset_generator_offsets(SS_MIDIChannel *ch) {
	for(int i = 0; i < SS_GEN_COUNT; i++)
		ch->generator_offsets[i] = 0;
	ch->generator_offsets_enabled = false;
}

void ss_channel_reset_parameters_to_defaults(SS_MIDIChannel *ch) {
	/* Reset Parameters (do not emit controller change)
	 * We reset them here since in the loop, the data entries would come before params
	 */
	ch->last_parameter_is_registered = true;
	ch->midi_controllers[SS_MIDCON_NRPN_LSB] = 127 << 7;
	ch->midi_controllers[SS_MIDCON_NRPN_MSB] = 127 << 7;
	ch->midi_controllers[SS_MIDCON_RPN_LSB] = 127 << 7;
	ch->midi_controllers[SS_MIDCON_RPN_MSB] = 127 << 7;
	ch->midi_controllers[SS_MIDCON_DATA_ENTRY_MSB] = 0;
	ch->midi_controllers[SS_MIDCON_DATA_ENTRY_LSB] = 0;
	reset_generator_overrides(ch);
	reset_generator_offsets(ch);
}

/* Values come from Falcosoft MidiPlayer 6 */
const int16_t ss_default_controller_values[128] = {
	[SS_MIDCON_MAIN_VOLUME] = 100 << 7,
	[SS_MIDCON_BALANCE] = 64 << 7,
	[SS_MIDCON_EXPRESSION] = 127 << 7,
	[SS_MIDCON_PAN] = 64 << 7,

	[SS_MIDCON_FILTER_RESONANCE] = 64 << 7,
	[SS_MIDCON_RELEASE_TIME] = 64 << 7,
	[SS_MIDCON_ATTACK_TIME] = 64 << 7,
	[SS_MIDCON_BRIGHTNESS] = 64 << 7,

	[SS_MIDCON_DECAY_TIME] = 64 << 7,
	[SS_MIDCON_VIBRATO_RATE] = 64 << 7,
	[SS_MIDCON_VIBRATO_DEPTH] = 64 << 7,
	[SS_MIDCON_VIBRATO_DELAY] = 64 << 7,
	[SS_MIDCON_GENERAL_PURPOSE_CONTROLLER_6] = 64 << 7,
	[SS_MIDCON_GENERAL_PURPOSE_CONTROLLER_8] = 64 << 7,

	/* GM2, GS and XG all start with a reverb send of 40. */
	[SS_MIDCON_REVERB_DEPTH] = 40 << 7,

	/* Upstream null selections: DEFAULT_RPN and DEFAULT_NRPN are both 0x7f,
	 * so an unset RPN or NRPN reads back as the 127/127 null pair. */
	[SS_MIDCON_RPN_LSB] = 127 << 7,
	[SS_MIDCON_RPN_MSB] = 127 << 7,
	[SS_MIDCON_NRPN_LSB] = 127 << 7,
	[SS_MIDCON_NRPN_MSB] = 127 << 7,
};

enum { PORTAMENTO_CONTROL_UNSET = 1 };

static const double custom_reset_array[SS_CUSTOM_CTRL_COUNT] = {
	[SS_CUSTOM_CTRL_MODULATION_MULTIPLIER] = 1.0
};

/**
 * https://amei.or.jp/midistandardcommittee/Recommended_Practice/e/rp15.pdf
 * Reset controllers according to RP-15 Recommended Practice.
 */
extern void ss_channel_compute_modulators(SS_MIDIChannel *ch, double time);
extern void ss_channel_compute_modulators_for(SS_MIDIChannel *ch, double time,
                                              int source_uses_cc, int source_index);

const uint8_t ss_rp15_reset_cc_nums[SS_RP15_RESET_CC_COUNT] = {
	SS_MIDCON_MODULATION_WHEEL,
	SS_MIDCON_MODULATION_WHEEL_LSB,
	SS_MIDCON_EXPRESSION,
	SS_MIDCON_EXPRESSION_LSB,
	SS_MIDCON_SUSTAIN_PEDAL,
	SS_MIDCON_PORTAMENTO_ON_OFF,
	SS_MIDCON_SOSTENUTO_PEDAL,
	SS_MIDCON_SOFT_PEDAL,
	SS_MIDCON_RPN_MSB,
	SS_MIDCON_RPN_LSB,
	SS_MIDCON_NRPN_MSB,
	SS_MIDCON_NRPN_LSB
};

void ss_channel_reset_rp15(SS_MIDIChannel *ch, double time) {
	/* RP-15 resets the pitch bend to centre and clears channel pressure
	 * before the controller list; upstream's resetRP15 does both first.
	 * Without them a bend stays bent and aftertouch stays applied across a
	 * Reset All Controllers. */
	ss_channel_pitch_wheel(ch, 8192, -1, time);
	ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_CHANNEL_PRESSURE] = 0;
	ss_channel_compute_modulators(ch, time);

	for(size_t i = 0; i < SS_RP15_RESET_CC_COUNT; i++) {
		const uint8_t reset_cc = ss_rp15_reset_cc_nums[i];
		const int16_t reset_value = ss_default_controller_values[reset_cc];
		if(reset_value != ch->midi_controllers[reset_cc] &&
		   !ch->locked_controllers[reset_cc]) {
			ss_channel_controller(ch, reset_cc, reset_value >> 7, time);
		}
	}

	/* RP-15 also drops polyphonic pressure for every key; CC 33 and 43 above
	 * are independent LSB controllers, so they reset on their own rows. */
	memset(ch->poly_pressures, 0, sizeof(ch->poly_pressures));
	ss_channel_compute_modulators_for(ch, time, 0, SS_MODSRC_POLY_PRESSURE);
}

static inline float drum_params_reverb(int note) {
	if(note == 35 || note == 36) /* Kicks have no reverb */
		return 0.0;
	else
		return 1.0;
}

void ss_channel_reset_drum_params(SS_MIDIChannel *ch) {
	/* The drum parameters can be locked against MIDI/API edits. */
	if(ch->synth && ch->synth->system_params.drum_lock) return;
	/* Initialize drum params to defaults */
	bool is_xg = ss_channel_get_system(ch) == SS_SYSTEM_XG;
	for(int k = 0; k < 128; k++) {
		ch->drum_params[k].pitch = 0.0f;
		ch->drum_params[k].gain = 1.0f;
		ch->drum_params[k].exclusive_class = 0;
		ch->drum_params[k].pan = 64;
		ch->drum_params[k].filter_cutoff = -1;
		ch->drum_params[k].filter_resonance = -1;
		ch->drum_params[k].reverb_gain = drum_params_reverb(k);
		ch->drum_params[k].chorus_gain = is_xg ? drum_params_reverb(k) : 0.0f; /* Mirror reverb on XG only, GS has no chorus by default */
		ch->drum_params[k].delay_gain = is_xg ? drum_params_reverb(k) : 0.0f; /* XG drums mirror reverb on variation too */
		ch->drum_params[k].rx_note_on = true;
		ch->drum_params[k].rx_note_off = false;
	}
}

/* Upstream DEFAULT_USER_DATA: each key binds to itself in the SC-88 map
 * (source drum set 2, program 0). */
void ss_user_drum_set_reset(SS_UserDrumSet *s) {
	for(int k = 0; k < 128; k++) {
		SS_UserDrumKey *key = &s->keys[k];
		key->source_drum_set = 2;
		key->program = 0;
		key->source_note = (uint8_t)k;
		key->pitch_coarse = 0;
		key->pitch_fine = 0;
		key->level = 120;
		key->assign_group = 0;
		key->pan = 64;
		key->reverb_send = (k == 35 || k == 36) ? 0 : 127;
		key->chorus_send = 0;
		key->variation_send = 0;
		key->rx_note_on = true;
		key->rx_note_off = false;
	}
}

static void reset_portamento(SS_MIDIChannel *ch) {
	if(ch->locked_controllers[SS_MIDCON_PORTAMENTO_CONTROL]) return;

	if(ss_channel_get_system(ch) == SS_SYSTEM_XG) {
		ch->last_note = 60;
	} else {
		ch->last_note = -1;
	}
}

/* Default controller values per SF2 spec */
void ss_channel_reset_internal(SS_MIDIChannel *ch) {
	/* Reset MIDI controllers */
	for(int cc = 0; cc < 128; cc++) {
		/* A locked controller belongs to the host: the reset restores rather
		 * than overwrites it.  Upstream re-emits its value to the host here;
		 * C's channel layer emits no events, so the value simply stays. */
		if(ch->locked_controllers[cc]) continue;
		const int16_t reset_value = ss_default_controller_values[cc];
		/* The channel mode messages (CC 120 to 127) are written, never
		 * replayed: running them would release the sounding notes (CC 120/123)
		 * or flip mono/poly (CC 126/127) in the middle of a reset.  The modes
		 * themselves are reset with the MIDI parameters below. */
		if(cc >= SS_MIDCON_ALL_SOUND_OFF && cc <= SS_MIDCON_POLY_MODE_ON) {
			ch->midi_controllers[cc] = reset_value;
			continue;
		}
		if(ch->midi_controllers[cc] != reset_value &&
		   cc != SS_MIDCON_PORTAMENTO_CONTROL &&
		   cc != SS_MIDCON_DATA_ENTRY_MSB &&
		   cc != SS_MIDCON_RPN_MSB &&
		   cc != SS_MIDCON_RPN_LSB &&
		   cc != SS_MIDCON_NRPN_MSB &&
		   cc != SS_MIDCON_NRPN_LSB) {
			ss_channel_controller(ch, cc, reset_value >> 7, 0);
		}
	}

	/* Poly pressure is per-key state, not a controller: it is not in the loop
	 * above, and a stale value keeps modulating after a reset. */
	memset(ch->poly_pressures, 0, sizeof(ch->poly_pressures));

	/* Reset insertion: free old processor, create default Thru */
	if(ch->synth) {
		SS_Processor *proc = ch->synth;
		ss_insertion_free(proc->insertion);
		proc->insertion = ss_insertion_create(0x0000, proc->sample_rate, SS_MAX_SOUND_CHUNK);
		if(proc->insertion) {
			proc->insertion->send_level_to_reverb = (40.0 / 128.0) * EFX_SENDS_GAIN_CORRECTION;
			proc->insertion->send_level_to_chorus = 0.0f;
			proc->insertion->send_level_to_delay = 0.0f;
		}
		ss_processor_reset_efx_control(proc);
		proc->insertion_active = false;
		for(int i = 0; i < proc->channel_count; i++) {
			if(proc->midi_channels[i])
				proc->midi_channels[i]->midi_params.efx_assign = false;
		}
	}

	ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_CHANNEL_PRESSURE] = 0; /* resetMIDIParameter("pressure") */
	ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_PITCH_WHEEL_RANGE] = 2 << 7; /* Default 2 semitones */
	ss_channel_pitch_wheel(ch, 8192, -1, 0);

	reset_portamento(ch);
	/* A pending CC 84 glide must not survive the reset.  Unlike the control
	 * note above, this is not host-owned, so it clears even under a lock. */
	ch->portamento_force = false;

	/* Note state: nothing is held, nothing is sounding, id pairing cleared. */
	memset(ch->playing_notes, 0, sizeof(ch->playing_notes));
	memset(ch->note_on_id, 0, sizeof(ch->note_on_id));
	memset(ch->note_off_id, 0, sizeof(ch->note_off_id));
	ch->last_mono_note = -1;
	ch->last_mono_velocity = 0;

	ss_channel_reset_drum_params(ch);
	ss_channel_reset_parameters_to_defaults(ch);

	ss_controller_matrix_init(&ch->matrix);

	/* Reset the per-channel MIDI parameters (assign mode, poly mode,
	 * receive channel, random pan, CC1/CC2, ...) to their defaults.
	 * Per-channel system parameters are API-only and survive a MIDI reset. */
	ss_channel_reset_midi_parameters(ch);

	memcpy(&ch->custom_controllers, &custom_reset_array, sizeof(ch->custom_controllers));

	memset(ch->channel_octave_tuning, 0, sizeof(ch->channel_octave_tuning));
	ch->channel_tuning_cents = 0;

	/* The custom NRPN vibrato belongs to the part rather than the preset, so
	 * the reset that clears the part parameters clears it too. */
	memset(&ch->custom_vibrato, 0, sizeof(ch->custom_vibrato));

	/* Refresh the current_* aggregates from the parameter structs. */
	ss_channel_update_internal_params(ch);

	/* Reset program: the default bank for the active system, program 0, and
	 * drums only on every 16th channel 10 -- upstream's reset tail.  The drum
	 * request is not derived from the map: GS takes it from setDrums, XG from
	 * the bank setDrums moves to the drum bank.  getDefaultBank is 121 for
	 * GM2 (its part 10 goes melodic there) and 0 for everything else. */
	if(ch->synth && !ch->system_params.preset_lock) {
		ch->bank_msb = (uint8_t)ss_default_bank_for_system(ss_channel_get_system(ch));
		ch->bank_lsb = 0;
	}
	ch->midi_controllers[SS_MIDCON_BANK_SELECT] = (int16_t)(ch->bank_msb << 7);
	ss_channel_program_change(ch, 0);
	ss_channel_set_drums(ch, (ch->channel_number % 16) == 9);
}

void ss_channel_reset(SS_MIDIChannel *ch) {
	ss_channel_reset_internal(ch);
}
