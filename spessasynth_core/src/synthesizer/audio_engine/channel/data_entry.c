/**
 * data_entry_coarse.c
 * Per-MIDI-channel NRPN handler for data entry, coarse.
 * Port of data_entry_coarse.ts.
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

extern void ss_channel_set_generator_offset(SS_MIDIChannel *ch, SS_GeneratorType gen, int val, double time);

extern void ss_channel_reset_parameters_to_defaults(SS_MIDIChannel *ch);
extern void ss_channel_set_custom_controller(SS_MIDIChannel *ch, SS_CustomController type, double val);
extern void ss_channel_set_tuning(SS_MIDIChannel *ch, double cents);
extern void ss_channel_set_modulation_depth(SS_MIDIChannel *ch, double cents);
extern void ss_channel_set_pitch_wheel_range(SS_MIDIChannel *ch, int value);
extern void ss_channel_nrpn_awe32(SS_MIDIChannel *ch, int param_lsb, int data_value, double time);
extern SS_MIDISystem ss_channel_get_system(const SS_MIDIChannel *ch);

/* Upstream's addDefaultVibrato: the first vibrato NRPN of a part arms a usable
 * set, so a song that writes only, say, the rate still gets a vibrato. */
static void channel_add_default_vibrato(SS_MIDIChannel *ch) {
	if(ch->custom_vibrato.delay != 0.0 || ch->custom_vibrato.rate != 0.0 ||
	   ch->custom_vibrato.depth != 0.0)
		return;
	ch->custom_vibrato.depth = 50;
	ch->custom_vibrato.rate = 8;
	ch->custom_vibrato.delay = 0.6;
}

void ss_channel_data_entry(SS_MIDIChannel *ch, double time) {
	const uint16_t data_value = ch->midi_controllers[SS_MIDCON_DATA_ENTRY_MSB];

	if(ch->last_parameter_is_registered) {
		const int rpn_value = ch->midi_controllers[SS_MIDCON_RPN_MSB] |
		                      ch->midi_controllers[SS_MIDCON_RPN_LSB] >> 7;
		switch(rpn_value) {
			default:
				/* Unsupported RPN */
				break;

				/* Pitch bend range */
			case SS_RPN_PITCH_WHEEL_RANGE: {
				/* MSB is semitones, LSB is cents (MIDI 1.0 and GM2).  The
				 * modulator source indexes a 1/128-semitone table, so the
				 * cents resolve to floor(range * 128). */
				const double range = (double)(data_value >> 7) +
				                     (double)(data_value & 0x7f) / 100.0;
				ss_channel_set_pitch_wheel_range(ch, (int)floor(range * 128.0));
				break;
			}

			case SS_RPN_COARSE_TUNING: {
				/* Semitones, LSB discarded.  This is a key shift, not a tuning
				 * offset: it moves which sample zone the note selects rather
				 * than bending the one already chosen, which is what upstream
				 * does and what the SC-8820 does. */
				const int semitones = (data_value >> 7) - 64;
				ss_channel_set_midi_parameter(ch, SS_CHANNEL_MIDI_KEY_SHIFT,
				                              (double)semitones);
				break;
			}

			case SS_RPN_FINE_TUNING: {
				/* Fine-tuning */
				const int final_tuning = data_value - 8192;
				/* Resolution is 100/8192 cents */
				ss_channel_set_tuning(ch, (double)final_tuning / 81.92);
				break;
			}

				/* Modulation depth */
			case SS_RPN_MODULATION_DEPTH:
				/* Cents, so data / 128 * 100 is data / 1.28 */
				ss_channel_set_modulation_depth(ch, (double)data_value / 1.28);
				break;

			case SS_RPN_RESET_PARAMETERS:
				/* Ignore */
				break;
		}
		return;
	}

	const int param_coarse = ch->midi_controllers[SS_MIDCON_NRPN_MSB] >> 7;
	const int param_fine = ch->midi_controllers[SS_MIDCON_NRPN_LSB] >> 7;
	if(param_coarse == 0x7f && param_fine == 0x7f) {
		/* Hardcoded NRPN NULL to avoid AWE32 errors */
		return;
	}
	/* GM ignores NRPN */
	if(ss_channel_get_system(ch) == SS_SYSTEM_GM) return;
	const int data_coarse = data_value >> 7;
	/* nrpnParamLock, with the per-channel override winning over the global
	 * flag; it gates the part-parameter NRPNs below. */
	const bool parameter_lock = ch->system_params.nrpn_param_lock != SS_PARAM_UNSET
	                            ? ch->system_params.nrpn_param_lock != 0
	                            : (ch->synth ? ch->synth->system_params.nrpn_param_lock : false);
	/* The custom vibrato only takes over when the system parameter asks for it
	 * and the part is not driven by the GS controller matrix, which has its own
	 * vibrato routing. */
	const bool custom_vibrato = ch->synth && ch->synth->system_params.custom_vibrato &&
	                            !ch->matrix.active;
	/* The drum NRPNs from pitch through variation are dropped while the drum
	 * parameters are locked.  The drum filter NRPNs (0x14, 0x15) sit below that
	 * range and stay live, as they do upstream. */
	if(ch->synth && ch->synth->system_params.drum_lock &&
	   param_coarse >= SS_NRPN_GS_MSB_DRUM_PITCH_COARSE &&
	   param_coarse <= SS_NRPN_GS_MSB_DRUM_DELAY_SEND)
		return;
	switch(param_coarse) {
		default:
			/* Unrecognized NRPN */
			break;

		case SS_NRPN_MSB_PART_PARAMETER: {
			switch(param_fine) {
				default:
					/* Unsupported parameter */
					break;

				/* Vibrato rate */
				case SS_NRPN_GS_LSB_VIBRATO_RATE: {
					if(custom_vibrato) {
						if(parameter_lock || data_coarse == 64)
							return;
						channel_add_default_vibrato(ch);
						ch->custom_vibrato.rate = ((double)data_coarse / 64.0) * 8.0;
					} else {
						ss_channel_controller(ch, SS_MIDCON_VIBRATO_RATE, data_coarse, time);
					}
					break;
				}

				/* Vibrato depth */
				case SS_NRPN_GS_LSB_VIBRATO_DEPTH: {
					if(custom_vibrato) {
						if(parameter_lock || data_coarse == 64)
							return;
						channel_add_default_vibrato(ch);
						ch->custom_vibrato.depth = (double)data_coarse / 2.0;
					} else {
						ss_channel_controller(ch, SS_MIDCON_VIBRATO_DEPTH, data_coarse, time);
					}
					break;
				}

				/* Vibrato delay */
				case SS_NRPN_GS_LSB_VIBRATO_DELAY: {
					if(custom_vibrato) {
						if(parameter_lock || data_coarse == 64)
							return;
						channel_add_default_vibrato(ch);
						ch->custom_vibrato.delay = ((double)data_coarse / 64.0) / 3.0;
					} else {
						ss_channel_controller(ch, SS_MIDCON_VIBRATO_DELAY, data_coarse, time);
					}
					break;
				}

				case SS_NRPN_GS_LSB_TVF_FILTER_CUTOFF: {
					if(parameter_lock)
						return;
					ss_channel_controller(ch, SS_MIDCON_BRIGHTNESS, data_coarse, time);
					break;
				}

				case SS_NRPN_GS_LSB_TVF_FILTER_RESONANCE: {
					if(parameter_lock)
						return;
					ss_channel_controller(ch, SS_MIDCON_FILTER_RESONANCE, data_coarse, time);
					break;
				}

				case SS_NRPN_GS_LSB_EG_ATTACK_TIME: {
					if(parameter_lock)
						return;
					ss_channel_controller(ch, SS_MIDCON_ATTACK_TIME, data_coarse, time);
					break;
				}

				case SS_NRPN_GS_LSB_EG_DECAY_TIME: {
					if(parameter_lock)
						return;
					ss_channel_controller(ch, SS_MIDCON_DECAY_TIME, data_coarse, time);
					break;
				}

				case SS_NRPN_GS_LSB_EG_RELEASE_TIME: {
					if(parameter_lock)
						return;
					ss_channel_controller(ch, SS_MIDCON_RELEASE_TIME, data_coarse, time);
					break;
				}
			}
			break;
		}

		case SS_NRPN_GS_MSB_DRUM_FILTER_CUTOFF:
			ch->drum_params[param_fine].filter_cutoff = data_coarse;
			break;

		case SS_NRPN_GS_MSB_DRUM_FILTER_Q:
			ch->drum_params[param_fine].filter_resonance = data_coarse;
			break;

		case SS_NRPN_GS_MSB_DRUM_PITCH_COARSE: {
			/**
			 * https://github.com/spessasus/spessasynth_core/pull/58#issuecomment-3893343073
			 * it's actually 50 cents! (not for XG though)
			 * also if SC-55 preset is explicitly requested (MAP1 - LSB 1), it's 100 cents as well!
			 */
			const bool is_xg = ss_channel_get_system(ch) == SS_SYSTEM_XG;
			/* Either condition gives 100 cents, not both: XG always, and GS
			 * when the SC-55 map is explicitly selected via bank LSB 1. */
			const bool is_100cent = is_xg || ch->bank_lsb == 1;
			const double range = is_100cent ? 100.0 : 50.0;
			ch->drum_params[param_fine].pitch = (((double)data_coarse) - 64.0) * range;
			break;
		}

		case SS_NRPN_GS_MSB_DRUM_PITCH_FINE: {
			const int pitch = (int)data_coarse - 64;
			ch->drum_params[param_fine].pitch += (float)pitch;
			break;
		}

		case SS_NRPN_GS_MSB_DRUM_TVA_LEVEL:
			/* 120, not 127: upstream lets a drum level above 120 push past unity. */
			ch->drum_params[param_fine].gain = ((double)data_coarse) / 120.0;
			break;

		case SS_NRPN_GS_MSB_DRUM_PANPOT:
			ch->drum_params[param_fine].pan = data_coarse;
			break;

		case SS_NRPN_GS_MSB_DRUM_REVERB_SEND:
			ch->drum_params[param_fine].reverb_gain = ((double)data_coarse) / 127.0;
			break;

		case SS_NRPN_GS_MSB_DRUM_CHORUS_SEND:
			ch->drum_params[param_fine].chorus_gain = ((double)data_coarse) / 127.0;
			break;

		case SS_NRPN_GS_MSB_DRUM_DELAY_SEND:
			ch->drum_params[param_fine].delay_gain = ((double)data_coarse) / 127.0;
			if(ch->synth) ch->synth->delay_active = true;
			break;

		case SS_NRPN_MSB_AWE32:
			ss_channel_nrpn_awe32(ch, param_fine, data_value, time);
			break;

		/* SF2 NRPN */
		case SS_NRPN_MSB_SF2: {
			if(param_fine > 100) {
				/* Sf spec:
				 * Note that NRPN Select LSB greater than 100 are for setup only,
				 * and should not be used on their own to select a
				 * Generator parameter.
				 */
				break;
			}
			const SS_GeneratorType gen = (SS_GeneratorType)ch->custom_controllers[SS_CUSTOM_CTRL_SF2_NRPN_GENERATOR_LSB];
			const int offset = (int)data_value - 8192;
			ss_channel_set_generator_offset(ch, gen, offset, time);
			break;
		}
	}
}
