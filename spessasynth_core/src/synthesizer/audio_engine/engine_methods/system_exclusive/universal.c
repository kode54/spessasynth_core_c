/**
 * handle_gm.c
 * General MIDI SysEx handler
 * Port of handle_gm.ts.
 */

#define _USE_MATH_DEFINES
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

/* ── System Exclusive: General MIDI ──────────────────────────────────────── */

void ss_processor_set_midi_volume(SS_Processor *proc, double volume);

/**
 * Handles a Universal system exclusive (realtime/non-realtime)
 * @param proc           the processor the message is for.
 * @param syx            message bytes after 0xF0, manufacturer ID first.
 * @param len            length of @p syx in bytes.
 * @param t              seconds on the engine clock.
 * @param channel_offset added to the message's channel, for multi-port setups.
 */
void ss_sysex_universal(SS_Processor *proc, const uint8_t *syx, size_t len, double t, int channel_offset) {
	if(len < 4) return;
	/* syx[0] is the status byte: 0x7F realtime, 0x7E non-realtime.  A group
	 * only accepts one of the two: a non-realtime 0x04 is MIDI time code, and
	 * a realtime 0x09 or bulk tuning dump has no meaning. */
	const int is_realtime = syx[0] == 0x7f;
	/* syx[1] = device ID (0x7f = all), syx[2] = sub-ID1 */
	switch(syx[2]) {
		case 0x04: /* Device Control (realtime only) */
			if(!is_realtime || len < 6) break;
			switch(syx[3]) {
				default:
					/* Unrecognized General MIDI real-time message */
					break;
				case 0x01: { /* Master Volume */
					const uint16_t vol = (uint16_t)((syx[5] << 7) | syx[4]);
					ss_processor_set_midi_volume(proc, (double)vol / 16384.0);
					break;
				}
				case 0x02: {
					/* Master Balance / Pan
					 * MIDI spec page 62
					 */
					const uint16_t bal = (uint16_t)((syx[5] << 7) | syx[4]);
					ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_PAN,
					                                ((double)bal - 8192.0) / 8192.0);
					break;
				}
				case 0x03: { /* Fine Tuning */
					if(len < 7) break;
					const int raw = (int)(((syx[5] << 7) | syx[6]) - 8192);
					ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_FINE_TUNE,
					                                (double)(raw / 81.92));
					break;
				}
				case 0x04: { /* Coarse Tuning */
					const int semitones = (int)syx[5] - 64;
					ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_KEY_SHIFT,
					                                (double)(semitones));
					break;
				}
			}
			break;

		case 0x05: {
			/* Global parameter control */
			if(len < 11) {
				/* Safety */
				break;
			}

			if(
				syx[4] != 0x01 || /* Slot Path Length */
				syx[5] != 0x01 || /* Parameter ID Width */
				syx[6] != 0x01 || /* Value Width */
				syx[7] != 0x01 /* Slot Path MSB */
			) {
				break;
			}
			switch(syx[8]) {
				default:
					/* Unknown global parameter */
					break;

				case 0x01: {
					/* Reverb */
					const uint8_t value = syx[10];
					/* Parameter */
					switch(syx[9]) {
						default:
							/* Unknown parameter */
							break;

						case 0x00: {
							/* Reverb type
							 * Match 8850 manual, page 231
							 * All match except for plate which is 8 in GM and 5 in GS
							 */
							const uint8_t macro = value == 0x08 ? 0x05 : value;
							ss_reverb_set_macro(proc->reverb, macro);
							break;
						}

						case 0x01: {
							/* Reverb time */
							ss_reverb_set_time(proc->reverb, value);
							break;
						}
					}
					break;
				}

				case 0x02: {
					/* Chorus */
					const uint8_t value = syx[10];
					/* Parameter */
					switch(syx[9]) {
						default:
							/* Unknown parameter */
							break;

						case 0x00: {
							/* Chorus type
							 * Match 8850 manual, page 231
							 * All match
							 */
							ss_chorus_set_macro(proc->chorus, value);
							break;
						}

						case 0x01: {
							/* Mod rate */
							ss_chorus_set_rate(proc->chorus, value);
							break;
						}

						case 0x02: {
							/* Mod depth */
							ss_chorus_set_depth(proc->chorus, value);
							break;
						}

						case 0x03: {
							/* Mod feedback */
							ss_chorus_set_feedback(proc->chorus, value);
							break;
						}

						case 0x04: {
							/* Mod send to reverb */
							ss_chorus_set_send_level_to_reverb(proc->chorus, value);
							break;
						}
					}
					break;
				}
			}
			break;
		}

		case 0x09: /* GM system (non-realtime only) */
			if(is_realtime || len < 4) break;
			/* Upstream resets with the requested system as its argument, so the
			 * channel resets adopt that mode's drum map; an unrecognised ID
			 * leaves the synthesizer untouched. */
			switch(syx[3]) {
				default:
					/* Unrecognized General MIDI system message */
					break;
				case 0x01:
					ss_processor_system_reset_to(proc, SS_SYSTEM_GM);
					break;
				case 0x02:
					ss_processor_system_reset_to(proc, SS_SYSTEM_GS);
					break;
				case 0x03:
					ss_processor_system_reset_to(proc, SS_SYSTEM_GM2);
					break;
			}
			break;

		case 0x08: /* MIDI Tuning Standard */
		{
			if(len < 4) break;
			size_t idx = 4;
			switch(syx[3]) {
				case 0x01: { /* Bulk Tuning Dump (non-realtime only) */
					/* Realtime 01 is a tuning-request, which there is nothing
					 * to answer here. */
					if(is_realtime) break;
					/* Four header bytes, a program, a 16-byte name, and three
					 * bytes for each of the 128 notes. */
					if(len < 4 + 1 + 16 + 384) break;
					int program = (int)syx[idx++];
					/* skip 16-byte name */
					idx += 16;
					/* Ensure tuning grid exists */
					if(!proc->tunings) {
						proc->tunings =
						(SS_TuningEntry **)calloc(128, sizeof(SS_TuningEntry *));
						if(!proc->tunings) return;
					}
					if(!proc->tunings[program]) {
						proc->tunings[program] =
						(SS_TuningEntry *)malloc(128 * sizeof(SS_TuningEntry));
						if(!proc->tunings[program]) return;
						for(int n = 0; n < 128; n++) {
							proc->tunings[program][n].midi_note = -1;
							proc->tunings[program][n].cent_tuning = 0.0;
						}
					}
					for(int n = 0; n < 128 && idx + 2 < len; n++) {
						uint8_t b1 = syx[idx++];
						uint8_t b2 = syx[idx++];
						uint8_t b3 = syx[idx++];
						if(b1 == 0x7f && b2 == 0x7f && b3 == 0x7f) {
							proc->tunings[program][n].midi_note = n;
							proc->tunings[program][n].cent_tuning = 0.0;
						} else {
							int fraction = (b2 << 7) | b3;
							proc->tunings[program][n].midi_note = (int)b1;
							proc->tunings[program][n].cent_tuning =
							(double)fraction * (100.0 / 16384.0);
						}
					}
					break;
				}
				case 0x02: { /* Single Note Tuning Change (realtime only) */
					/* Non-realtime 02 is a bulk dump request, not a change. */
					if(!is_realtime) break;
					if(len < 4 + 6) break;
					int program = (int)syx[idx++];
					int num_notes = (int)syx[idx++];
					if(!proc->tunings) {
						proc->tunings =
						(SS_TuningEntry **)calloc(128, sizeof(SS_TuningEntry *));
						if(!proc->tunings) return;
					}
					if(!proc->tunings[program]) {
						proc->tunings[program] =
						(SS_TuningEntry *)malloc(128 * sizeof(SS_TuningEntry));
						if(!proc->tunings[program]) return;
						for(int n = 0; n < 128; n++) {
							proc->tunings[program][n].midi_note = -1;
							proc->tunings[program][n].cent_tuning = 0.0;
						}
					}
					for(int ni = 0; ni < num_notes && idx + 3 <= len; ni++) {
						uint8_t key = syx[idx++];
						uint8_t b1 = syx[idx++];
						uint8_t b2 = syx[idx++];
						uint8_t b3 = syx[idx++];
						if(b1 == 0x7f && b2 == 0x7f && b3 == 0x7f) continue;
						int fraction = (b2 << 7) | b3;
						proc->tunings[program][key].midi_note = (int)b1;
						proc->tunings[program][key].cent_tuning =
						(double)fraction * (100.0 / 16384.0);
					}
					break;
				}
			}
			break;
		}
	}
}
