/**
 * controller_change.c
 * Per-MIDI-channel controller change management.
 * Port of controller_change.ts.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/midi_enums.h>
#include <spessasynth_core/nrpn_enums.h>
#include <spessasynth_core/synth.h>
#else
#include "spessasynth/midi/midi_enums.h"
#include "spessasynth/midi/nrpn_enums.h"
#include "spessasynth/synthesizer/synth.h"
#endif

/* ── Controller change ───────────────────────────────────────────────────── */

extern void ss_channel_compute_modulators(SS_MIDIChannel *ch, double time);
extern void ss_channel_compute_modulators_for(SS_MIDIChannel *ch, double time,
                                              int source_uses_cc, int source_index);
extern void ss_voice_release(SS_Voice *v, double current_time, double min_note_length);
extern void ss_voice_compute_modulators(SS_Voice *v, const SS_MIDIChannel *ch,
                                        double time);

extern void ss_channel_reset_rp15(SS_MIDIChannel *ch, double time);

void ss_channel_data_entry(SS_MIDIChannel *ch, double time);

void ss_channel_set_generator_offset(SS_MIDIChannel *ch, SS_GeneratorType gen, int val, double time) {
	ch->generator_offsets[gen] = val;
	ch->generator_offsets_enabled = true;
	ss_channel_compute_modulators(ch, time);
}

void ss_channel_set_generator_override(SS_MIDIChannel *ch, SS_GeneratorType gen, int val, bool realtime, double time) {
	ch->generator_overrides[gen] = val;
	ch->generator_overrides_enabled = true;
	if(realtime) {
		/* Patch voice->generators directly, matching TS setGeneratorOverride realtime path */
		for(size_t vi = 0; vi < ch->voice_count; vi++) {
			SS_Voice *v = ch->voices[vi];
			if(v->is_active) {
				v->generators[gen] = (int16_t)val;
				ss_voice_compute_modulators(v, ch, time);
			}
		}
	}
}

static void ss_channel_update_tuning(SS_MIDIChannel *ch) {
	/* Not truncated to whole cents: upstream sums these as numbers and RPN
	 * fine tuning resolves to 100/8192 of a cent. */
	ch->channel_tuning_cents = (ch->custom_controllers[SS_CUSTOM_CTRL_TUNING] + /* RPN channel fine tuning */
	                                 ch->custom_controllers[SS_CUSTOM_CTRL_TRANSPOSE_FINE] + /* User tuning (transpose) */
	                                 ch->custom_controllers[SS_CUSTOM_CTRL_MASTER_TUNING]); /* Master tuning, set by sysEx */
}

void ss_channel_set_custom_controller(SS_MIDIChannel *ch, SS_CustomController type, double val) {
	ch->custom_controllers[type] = val;
	ss_channel_update_tuning(ch);
}

/* Not rounded: upstream stores the cents it was given.  RPN fine tuning has a
 * resolution of 100/8192 of a cent, so rounding to whole cents throws away
 * most of the parameter's range. */
void ss_channel_set_tuning(SS_MIDIChannel *ch, double cents) {
	ss_channel_set_custom_controller(ch, SS_CUSTOM_CTRL_TUNING, cents);
}

void ss_channel_set_modulation_depth(SS_MIDIChannel *ch, double cents) {
	ss_channel_set_custom_controller(ch, SS_CUSTOM_CTRL_MODULATION_MULTIPLIER, cents / 50.0);
	/* Sounding voices follow RPN 5 through the Modulation Depth Range source. */
	ss_channel_compute_modulators_for(ch, ch->synth ? ch->synth->current_time : 0.0,
	                                   0, SS_MODSRC_MODULATION_DEPTH_RANGE);
}

void ss_channel_controller(SS_MIDIChannel *ch, int cc, int val, double time) {
	if(cc < 0 || cc >= SS_MIDI_CONTROLLER_COUNT) return;
	if(ch->locked_controllers[cc]) return;

	/* Lsb controller values: append them as the lower nibble of the 14-bit value
	 * Excluding bank select as it's handled separately
	 */
	if(
	cc >= SS_MIDCON_MODULATION_WHEEL_LSB &&
	cc <= SS_MIDCON_EFFECT_CONTROL_2_LSB) {
		const int actualCCNum = cc - 32;
		if(ch->locked_controllers[actualCCNum]) {
			return;
		}
		// Append the lower nibble to the main controller
		ch->midi_controllers[actualCCNum] =
		(ch->midi_controllers[actualCCNum] & 0x3f80) |
		(val & 0x7f);

		/* Only the main controller moved, so only what reads it needs
		 * recomputing. */
		ss_channel_compute_modulators_for(ch, time, 1, actualCCNum);
	}

	ch->midi_controllers[cc] = (val << 7) | (ch->midi_controllers[cc] & 0x7f);

	const SS_MIDISystem system = ch->synth ? ch->synth->midi_params.system
	                                       : SS_SYSTEM_GS;

	switch(cc) {
		/* Omni and mono mode messages act as All Notes Off too, as MIDI 1.0
		 * asks (SFe 4.0, section 11.5): the notes are released, not cut. */
		case SS_MIDCON_ALL_NOTES_OFF:
		case SS_MIDCON_OMNI_MODE_OFF:
		case SS_MIDCON_OMNI_MODE_ON:
		case SS_MIDCON_MONO_MODE_ON:
		case SS_MIDCON_POLY_MODE_ON:
			ss_channel_all_notes_off(ch, time);
			/* The mode changes after the notes off, so they follow the previous mode */
			if(cc == SS_MIDCON_POLY_MODE_ON) {
				if(!ch->midi_params.poly_mode) {
					ch->midi_params.poly_mode = true;
					/* A mode switch starts mono mode fresh, without a note to
					 * take over; re-sending the same mode keeps the held note. */
					ch->last_mono_note = -1;
				}
			} else if(cc == SS_MIDCON_MONO_MODE_ON) {
				if(ch->midi_params.poly_mode) {
					ch->midi_params.poly_mode = false;
					ch->last_mono_note = -1;
				}
			}
			break;
		case SS_MIDCON_ALL_SOUND_OFF: /* all sound off */
			ss_channel_all_sound_off(ch);
			break;

		case SS_MIDCON_PAN:
			/* Any explicit pan disables random pan. */
			if(ch->midi_params.random_pan) ch->midi_params.random_pan = false;
			ss_channel_compute_modulators_for(ch, time, 1, cc);
			break;

		case SS_MIDCON_BANK_SELECT:
			/* GM ignores bank selects. */
			if(system == SS_SYSTEM_GM) break;
			/* XG "DRUM PART PROTECT MODE", which upstream keeps always on:
			 * part 10 only receives the drum banks 120, 126 and 127 and can
			 * never be melodic.  GM2 has no such rule -- its part 10 turns
			 * melodic with bank 121.
			 * Testcase
			 * Dave-Rodgers-D-j-Vu-Anonymous-20200419154845-nonstop2k.com.mid */
			if(!ss_bank_selects_xg_drum_kit((unsigned int)val) &&
			   (ch->channel_number % 16) == 9 && system == SS_SYSTEM_XG) break;
			if(!ch->system_params.preset_lock) ch->bank_msb = (uint8_t)val;
			break;

		case SS_MIDCON_BANK_SELECT_LSB:
			if(system == SS_SYSTEM_GM) break;
			if(!ch->system_params.preset_lock) ch->bank_lsb = (uint8_t)val;
			break;

		/* Check for RPN and NRPN and data entry */
		case SS_MIDCON_RPN_LSB:
		case SS_MIDCON_RPN_MSB:
			/* Clear and set state.
			 * This is technically not a MIDI behavior,
			 * But some MIDI files only send MSB data:
			 * https://github.com/spessasus/spessasynth_core/pull/78#discussion_r3233413622
			 */
			ch->midi_controllers[SS_MIDCON_DATA_ENTRY_MSB] = 0;
			ch->last_parameter_is_registered = true;
			break;

		case SS_MIDCON_NRPN_MSB:
			/* Sf spec section 9.6.2 */
			ch->custom_controllers[SS_CUSTOM_CTRL_SF2_NRPN_GENERATOR_LSB] = 0;

			/* Clear and set state.
			 * This is technically not a MIDI behavior,
			 * But some MIDI files only send MSB data:
			 * https://github.com/spessasus/spessasynth_core/pull/78#discussion_r3233413622
			 */
			ch->midi_controllers[SS_MIDCON_DATA_ENTRY_MSB] = 0;
			ch->last_parameter_is_registered = false;
			break;

		case SS_MIDCON_NRPN_LSB:
			if(
			ch->midi_controllers[SS_MIDCON_NRPN_MSB] >> 7 == SS_NRPN_MSB_SF2) {
				/* If a <100 value has already been sent, reset! */
				if(
				(int)ch->custom_controllers[SS_CUSTOM_CTRL_SF2_NRPN_GENERATOR_LSB] % 100 != 0) {
					ch->custom_controllers[SS_CUSTOM_CTRL_SF2_NRPN_GENERATOR_LSB] = 0;
				}

				if(val == 100) {
					ch->custom_controllers[SS_CUSTOM_CTRL_SF2_NRPN_GENERATOR_LSB] += 100.0;
				} else if(val == 101) {
					ch->custom_controllers[SS_CUSTOM_CTRL_SF2_NRPN_GENERATOR_LSB] += 1000.0;
				} else if(val == 102) {
					ch->custom_controllers[SS_CUSTOM_CTRL_SF2_NRPN_GENERATOR_LSB] += 10000.0;
				} else if(val < 100) {
					ch->custom_controllers[SS_CUSTOM_CTRL_SF2_NRPN_GENERATOR_LSB] += (float)val;
				}
			}

			/* Clear and set state.
			 * This is technically not a MIDI behavior,
			 * But some MIDI files only send MSB data:
			 * https://github.com/spessasus/spessasynth_core/pull/78#discussion_r3233413622
			 */
			ch->midi_controllers[SS_MIDCON_DATA_ENTRY_MSB] = 0;
			ch->last_parameter_is_registered = false;
			break;

		case SS_MIDCON_DATA_ENTRY_MSB:
		case SS_MIDCON_DATA_ENTRY_LSB:
			ss_channel_data_entry(ch, time);
			break;

		case SS_MIDCON_SUSTAIN_PEDAL: /* sustain pedal */
			if(val < 64 && ch->sustained_count > 0) {
				/* Release all sustained voices */
				for(size_t i = 0; i < ch->sustained_count; i++) {
					SS_Voice *v = ch->sustained_voices[i];
					if(v->is_active && !v->is_in_release)
						ss_voice_release(v, time, SS_MIN_NOTE_LENGTH);
				}
				ch->sustained_count = 0;
			}
			break;

		case SS_MIDCON_RESET_ALL_CONTROLLERS: /* reset all controllers */
			ss_channel_reset_rp15(ch, time);
			break;

		case SS_MIDCON_PORTAMENTO_CONTROL: {
			/* Force portamento (MIDI 1.0 specification, page 16)
			 * Even if portamento on/off (cc#65) is off
			 */
			ch->last_note = val;
			ch->portamento_force = true;
			break;
		}

		default: /* Compute modulators */
			ss_channel_compute_modulators_for(ch, time, 1, cc);
			break;
	}
	ss_channel_recompute_matrix(ch);
}
