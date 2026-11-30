/**
 * handle_gs.c
 * Roland GS SysEx handler
 * Port of handle_gs.ts.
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

/* ── System Exclusive: Roland GS ─────────────────────────────────────────── */

/* 1 / cos(pi/4)^2 = 2.0: corrects insertion send levels from 0-1 to 0-2 range */
#define EFX_SENDS_GAIN_CORRECTION 2.0f

/* GS: maps part index (0-15) to MIDI channel. Part 0 → ch 9 (drums), parts 1-9 → ch 0-8, parts 10-15 → ch 10-15 */
static const uint8_t GS_PART_TO_CHANNEL[16] = { 9, 0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15 };

extern void ss_channel_set_custom_controller(SS_MIDIChannel *ch, SS_CustomController type, double val);
extern void ss_channel_set_tuning(SS_MIDIChannel *ch, double cents);
extern void ss_processor_set_midi_volume(SS_Processor *proc, double volume);
extern void ss_channel_set_pitch_wheel_range(SS_MIDIChannel *ch, int value);
extern void ss_channel_set_modulation_depth(SS_MIDIChannel *ch, double cents);

/*
 * Handles a Roland GS system exclusive
 * http://www.bandtrax.com.au/sysex.htm
 * https://cdn.roland.com/assets/media/pdf/SC-8850_OM.pdf
 * @param proc
 * @param syx
 * @param len
 * @param t
 * @param channel_offset
 */
void ss_sysex_roland(SS_Processor *proc, const uint8_t *syx, size_t len, double t, int channel_offset) {
	if(len < 8) return;

	/* 0x12: DT1 (Device Transmit) */
	if(syx[3] == 0x12) {
		/* Model ID */
		switch(syx[2]) {
			/* GS */
			case 0x42: {
				const uint8_t a1 = syx[4];
				const uint8_t a2 = syx[5];
				const uint8_t a3 = syx[6];

				/* Sanity check */
				const uint8_t data = syx[7] > 127 ? 127 : syx[7];

				/* SYSTEM MODE SET */
				if(a1 == 0 && a2 == 0 && a3 == 0x7f && (data == 0x00 || data == 0x01)) {
					/* m = 1 (double module) also grows the part list to 32
					 * upstream; the C port's channel count is fixed, but the
					 * reset applies either way. */
					ss_processor_system_reset_to(proc, SS_SYSTEM_GS);
					return;
				}

				/* GM only receives the mode messages (the GS mode set below);
				 * every other GS parameter, part mode included, is ignored
				 * while the system is GM. */
				if(proc->midi_params.system == SS_SYSTEM_GM &&
				   !(a1 == 0x40 && a2 == 0x00 && a3 == 0x7f)) return;

				/* User drum set parameter (address 21 dd kk). */
				if(a1 == 0x21) {
					/* userDrumLock, not drumLock: locking a part's drum parameters
					 * does not lock the kit bindings themselves. */
					if(proc->system_params.user_drum_lock) return;
					const int drum_set = a2 >> 4;
					const int midi_note = a3;
					const int command = a2 & 0x0f;
					if(drum_set >= SS_USER_DRUM_SET_COUNT || midi_note > 127) return;
					SS_UserDrumKey *key = &proc->user_drum_sets[drum_set].keys[midi_note];
					switch(command) {
						case 0x0: /* set name: display only */ return;
						/* Relative to 60 here, not 64 like NRPN. */
						case 0x1: key->pitch_coarse = (int)data - 60; return;
						case 0x2: key->level = data; return;
						case 0x3: key->assign_group = data; return;
						case 0x4: key->pan = data; return;
						case 0x5: key->reverb_send = data; return;
						case 0x6: key->chorus_send = data; return;
						case 0x7: key->rx_note_off = data == 1; return;
						case 0x8: key->rx_note_on = data == 1; return;
						case 0x9: key->variation_send = data; return;
						case 0xa: key->source_drum_set = data; return;
						case 0xb: key->program = data; return;
						case 0xc: key->source_note = data; return;
						default: return;
					}
				}

				/* Patch parameter */
				if(a1 == 0x40 || a1 == 0x50) {
					/* 50 means BLOCK B (+16 channels). Testcase: 95043-2.KYC.mid */
					if(a1 == 0x50) channel_offset += 16;
					/* System parameter */
					if(a2 == 0x00) {
						switch(a3) {
							/* Roland GS master tune */
							case 0x00: {
								if(len < 11) return;
								const uint32_t tune = ((uint32_t)(data & 0x0f) << 12) |
								                      ((uint32_t)(syx[8] & 0x0f) << 8) |
								                      ((uint32_t)(syx[9] & 0x0f) << 4) |
								                      (syx[10] & 0x0f);
								ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_FINE_TUNE,
								                                ((float)tune - 1024.0f) / 10.0f);
								break;
							}

							/* Roland GS master volume */
							case 0x04:
								ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_GAIN,
								                                (double)data / 127.0);
								break;

							/* Roland GS master key shift (transpose) */
							case 0x05:
								ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_KEY_SHIFT,
								                                (float)((int)data - 64));
								break;

							/* Roland master pan */
							case 0x06:
								/* 63, not 64: the range is 1..127, not 0..127. */
								ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_PAN,
								                                (double)((int)data - 64) / 63.0);
								break;

							case 0x7f:
								/* Roland mode set */
								/* GS mode */
								if(data == 0x00) {
									/* This is a GS reset */
									ss_processor_system_reset_to(proc, SS_SYSTEM_GS);
								} else if(data == 0x7f) {
									/* GS mode off */
									ss_processor_system_reset_to(proc, SS_SYSTEM_GM);
								}
								break;
						}
						return;
					}

					/* Part Parameter, Patch Common (Effects) */
					if(a2 == 0x01) {
						const bool is_reverb = a3 >= 0x30 && a3 <= 0x37;
						const bool is_chorus = a3 >= 0x38 && a3 <= 0x40;
						const bool is_delay = a3 >= 0x50 && a3 <= 0x5a;
						/* Disable effect editing if locked */
						if(is_reverb && proc->system_params.reverb_lock)
							return;
						if(is_chorus && proc->system_params.chorus_lock)
							return;
						if(is_delay && proc->system_params.delay_lock)
							return;
						/*
						 0x40 - chorus to delay; any delay param activates delay
						 */
						proc->delay_active = proc->delay_active || (a3 == 0x40 || is_delay);
						switch(a3) {
							default:
								/* Unsupported preset */
								break;

							case 0:
								/* Patch name, ignore */
								break;

							/* Reverb */
							case 0x30: /* Reverb macro */
								ss_reverb_set_macro(proc->reverb, data);
								break;

							case 0x31: /* Reverb character */
								ss_reverb_set_character(proc->reverb, data);
								break;

							case 0x32: /* Reverb pre-LPF */
								ss_reverb_set_pre_lowpass(proc->reverb, data);
								break;

							case 0x33: /* Reverb level */
								ss_reverb_set_level(proc->reverb, data);
								break;

							case 0x34: /* Reverb time */
								ss_reverb_set_time(proc->reverb, data);
								break;

							case 0x35: /* Reverb delay feedback */
								ss_reverb_set_delay_feedback(proc->reverb, data);
								break;

							case 0x36: /* Reverb send to chorus, legacy SC-55 that's recognized by later models and unsupported. */
								break;

							case 0x37: /* Reverb pre-delay time */
								ss_reverb_set_pre_delay_time(proc->reverb, data);
								break;

							/* Chorus */
							case 0x38: /* Chorus macro */
								ss_chorus_set_macro(proc->chorus, data);
								break;

							case 0x39: /* Chorus pre-LPF */
								ss_chorus_set_pre_lowpass(proc->chorus, data);
								break;

							case 0x3a: /* Chorus level */
								ss_chorus_set_level(proc->chorus, data);
								break;

							case 0x3b: /* Chorus feedback */
								ss_chorus_set_feedback(proc->chorus, data);
								break;

							case 0x3c: /* Chorus delay */
								ss_chorus_set_delay(proc->chorus, data);
								break;

							case 0x3d: /* Chorus rate */
								ss_chorus_set_rate(proc->chorus, data);
								break;

							case 0x3e: /* Chorus depth */
								ss_chorus_set_depth(proc->chorus, data);
								break;

							case 0x3f: /* Chorus send level to reverb */
								ss_chorus_set_send_level_to_reverb(proc->chorus, data);
								break;

							case 0x40: /* Chorus send level to delay */
								ss_chorus_set_send_level_to_delay(proc->chorus, data);
								break;

							/* Delay */
							case 0x50: /* Delay macro */
								ss_delay_set_macro(proc->delay, data);
								break;

							case 0x51: /* Delay pre-LPF */
								ss_delay_set_pre_lowpass(proc->delay, data);
								break;

							case 0x52: /* Delay time center */
								ss_delay_set_time_center(proc->delay, data);
								break;

							case 0x53: /* Delay time ratio left */
								ss_delay_set_time_ratio_left(proc->delay, data);
								break;

							case 0x54: /* Delay time ratio right */
								ss_delay_set_time_ratio_right(proc->delay, data);
								break;

							case 0x55: /* Delay level center */
								ss_delay_set_level_center(proc->delay, data);
								break;

							case 0x56: /* Delay level left */
								ss_delay_set_level_left(proc->delay, data);
								break;

							case 0x57: /* Delay level right */
								ss_delay_set_level_right(proc->delay, data);
								break;

							case 0x58: /* Delay level */
								ss_delay_set_level(proc->delay, data);
								break;

							case 0x59: /* Delay feedback */
								ss_delay_set_feedback(proc->delay, data);
								break;

							case 0x5a: /* Delay send level to reverb */
								ss_delay_set_send_level_to_reverb(proc->delay, data);
								break;
						}
						return;
					}

					/* Equalizer */
					if(a2 == 0x02) {
						/* Disable equalizer editing if locked */
						if(proc->system_params.equalizer_lock) return;
						if(!proc->equalizer) return;
						switch(a3) {
							default:
								return;
							case 0x00: /* Low frequency: 0 = 225 Hz, 1 = 425 Hz */
								ss_gs_equalizer_set_low_frequency(proc->equalizer, data);
								break;
							case 0x01: /* Low gain, 64 is unity */
								ss_gs_equalizer_set_low_gain(proc->equalizer, data);
								break;
							case 0x02: /* High frequency: 0 = 3000 Hz, 1 = 6000 Hz */
								ss_gs_equalizer_set_high_frequency(proc->equalizer, data);
								break;
							case 0x03: /* High gain, 64 is unity */
								ss_gs_equalizer_set_high_gain(proc->equalizer, data);
								break;
						}
						return;
					}

					/* EFX Parameter */
					if(a2 == 0x03) {
						/* Locking the EFX blocks this whole group upstream, the
						 * parameter writes, the type change and the sends. */
						if(proc->system_params.insertion_effect_lock) return;
						if(a3 >= 0x03 && a3 <= 0x16) {
							if(proc->insertion) {
								proc->insertion->set_parameter(proc->insertion, (int)a3, (int)data);
							}
							return;
						} else if(a3 >= 0x17 && a3 <= 0x19) {
							if(proc->insertion) {
								/* Upstream keeps the raw 0-127 level and normalizes as
								 * (level/128)*correction in process(), not /127. */
								const double valueNormalized = ((double)data / 128.0) * EFX_SENDS_GAIN_CORRECTION;
								if(a3 == 0x17)
									proc->insertion->send_level_to_reverb = valueNormalized;
								else if(a3 == 0x18)
									proc->insertion->send_level_to_chorus = valueNormalized;
								else if(a3 == 0x19) {
									proc->delay_active = true;
									proc->insertion->send_level_to_delay = valueNormalized;
								}
							}
							return;
						} else if(a3 >= 0x1b && a3 <= 0x1e) {
							/* EFX CONTROL SOURCE 1/2 and their depths.  The offsets
							 * are not recomputed here: like Sound Canvas VA, a new
							 * depth applies from the next matching controller on. */
							switch(a3) {
								case 0x1b:
									proc->efx_control_source1 = data;
									break;
								case 0x1c:
									proc->efx_control_depth1 = data;
									break;
								case 0x1d:
									proc->efx_control_source2 = data;
									break;
								default:
									proc->efx_control_depth2 = data;
									break;
							}
							return;
						} else if(a3 == 0x1f) {
							/* EFX send EQ switch: 0 is off, anything else is on */
							if(proc->insertion)
								proc->insertion->send_eq_switch = data != 0;
							return;
						}

						if(a3 == 0x00) {
							/* EFX Type: 16-bit MSB<<8|LSB */
							if(len < 9) return;
							uint32_t efx_type = ((uint32_t)data << 8) | (uint32_t)syx[8];
							ss_insertion_free(proc->insertion);
							proc->insertion = ss_insertion_create(efx_type, proc->sample_rate, SS_MAX_SOUND_CHUNK);
							if(!proc->insertion)
								proc->insertion = ss_insertion_create(0x0000, proc->sample_rate, SS_MAX_SOUND_CHUNK);
							if(proc->insertion) {
								/* The control offsets carry over to the new type, and
								 * go in before its reset -- which settles a rotary's
								 * rotors at the speed those offsets select. */
								ss_processor_apply_efx_control(proc);
								proc->insertion->reset(proc->insertion);
								proc->insertion->send_level_to_reverb = (40.0 / 128.0) * EFX_SENDS_GAIN_CORRECTION;
								proc->insertion->send_level_to_chorus = 0.0f;
								proc->insertion->send_level_to_delay = 0.0f;
							}
							return;
						}
						return;
					}

					/* Patch Parameters */
					if(a2 >> 4 == 1) {
						/* This is an individual part (channel) parameter
						 * Determine the channel
						 * Note that: 0 means channel 9 (drums), and only then 1 means channel 0, 2 channel 1, etc.
						 * SC-8850 manual, page 237
						 */
						uint8_t efx_part = a2 & 0x0F;
						int efx_ch = GS_PART_TO_CHANNEL[efx_part] + channel_offset;
						if(efx_ch >= 0 && efx_ch < proc->channel_count) {
							SS_MIDIChannel *mch = proc->midi_channels[efx_ch];

							switch(a3) {
								default:
									/* This is some other GS sysex... */
									return;

								case 0x00:
									/* Tone number (program change) */
									if(len < 9) return;
									ss_channel_controller(mch, SS_MIDCON_BANK_SELECT, data, t);
									ss_channel_program_change(mch, syx[8]);
									break;

								case 0x02:
									mch->midi_params.rx_channel = (data == 0x10) ? -1 : (int)data + channel_offset;
									if(mch->midi_params.rx_channel != mch->channel_number)
										proc->custom_channel_numbers = true;
									break;

								case 0x13:
									/* Mono/poly */
									mch->midi_params.poly_mode = data == 1;
									break;

								case 0x14:
									/* Assign mode */
									ss_channel_set_midi_parameter(mch,
									                              SS_CHANNEL_MIDI_ASSIGN_MODE,
									                              (double)data);
									break;

								case 0x15: {
									/* This is the Use for Drum Part sysex (multiple drums) */
									ss_channel_set_part_mode(mch, (int)data);
									break;
								}

								case 0x16: {
									/* This is the pitch key shift sysex */
									const int key_shift = (int)data - 64;
									ss_channel_set_midi_parameter(mch, SS_CHANNEL_MIDI_KEY_SHIFT, (double)key_shift);
									break;
								}

									/* Pitch offset fine in Hz is not supported so far */

								case 0x19:
									/* Part level (cc#7) */
									ss_channel_controller(mch, SS_MIDCON_MAIN_VOLUME, data, t);
									break;

								case 0x1a:
									/* Velocity Sense Depth */
									mch->midi_params.velocity_sense_depth = data;
									break;

								case 0x1b:
									/* Velocity Sense Offset */
									mch->midi_params.velocity_sense_offset = data;
									break;

								/* Pan position */
								case 0x1c: {
									/* 0 is random */
									if(data == 0) {
										mch->midi_params.random_pan = true;
									} else {
										mch->midi_params.random_pan = false;
										ss_channel_controller(mch, SS_MIDCON_PAN, data, t);
									}
									break;
								}

								case 0x1f: {
									/* CC1 controller number */
									mch->midi_params.cc1 = data;
									break;
								}

								case 0x20: {
									// CC2 controller number
									mch->midi_params.cc2 = data;
									break;
								}

								/* Chorus send */
								case 0x21: {
									ss_channel_controller(mch, SS_MIDCON_CHORUS_DEPTH, data, t);
									break;
								}

								/* Reverb send */
								case 0x22: {
									ss_channel_controller(mch, SS_MIDCON_REVERB_DEPTH, data, t);
									break;
								}

								case 0x2a: {
									// Fine tune
									// 0-16384
									if(len < 9) return;
									const int tune = (data << 7) | (syx[8] & 0x7f);
									const float tuneCents = (float)(tune - 8192) / 81.92f;
									ss_channel_set_tuning(mch, tuneCents);
									break;
								}

								/* Delay send */
								case 0x2c: {
									ss_channel_controller(mch, SS_MIDCON_VARIATION_DEPTH, data, t);
									break;
								}

								case 0x30: {
									/* Vibrato rate */
									ss_channel_controller(mch, SS_MIDCON_VIBRATO_RATE, data, t);
									break;
								}

								case 0x31: {
									/* Vibrato depth */
									ss_channel_controller(mch, SS_MIDCON_VIBRATO_DEPTH, data, t);
									break;
								}

								case 0x32: {
									/* Filter cutoff
									 * It's so out of order, Roland...
									 */
									ss_channel_controller(mch, SS_MIDCON_BRIGHTNESS, data, t);
									break;
								}

								case 0x33: {
									/* Filter resonance */
									ss_channel_controller(mch, SS_MIDCON_FILTER_RESONANCE, data, t);
									break;
								}

								case 0x34: {
									/* Attack time */
									ss_channel_controller(mch, SS_MIDCON_ATTACK_TIME, data, t);
									break;
								}

								case 0x35: {
									/* Decay time */
									ss_channel_controller(mch, SS_MIDCON_DECAY_TIME, data, t);
									break;
								}

								case 0x36: {
									/* Release time */
									ss_channel_controller(mch, SS_MIDCON_RELEASE_TIME, data, t);
									break;
								}

								case 0x37: {
									/* Vibrato delay */
									ss_channel_controller(mch, SS_MIDCON_VIBRATO_DELAY, data, t);
									break;
								}

								case 0x40: {
									/* Scale tuning: up to 12 bytes */
									long tuning_bytes = (long)(len - 8); /* Data starts at 7, minus checksum */
									if(tuning_bytes < 0)
										tuning_bytes = 0;
									else if(tuning_bytes > 12)
										tuning_bytes = 12;
									/* Read the bytes */
									int8_t new_tuning[12] = { 0 };
									for(int i = 0; i < tuning_bytes; i++)
										new_tuning[i] = (int8_t)((syx[7 + i] & 0x7f) - 64);
									for(int i = 0; i < 128; i++)
										mch->channel_octave_tuning[i] = new_tuning[i % 12];
									ss_channel_set_tuning(mch, (float)((int)data - 64));
									break;
								}
							}
						}
						return;
					}

					if(a2 >> 4 == 2) {
						/* Patch Parameter controllers */
						uint8_t part_idx = a2 & 0x0F;
						int channel_idx = GS_PART_TO_CHANNEL[part_idx] + channel_offset;
						if(channel_idx < 0 || channel_idx >= proc->channel_count) return;

						SS_MIDIChannel *mch = proc->midi_channels[channel_idx];

						{
							const int source = a3 >> 4;
							const int destination = a3 & 0x0f;
							if(source > SS_MTX_SRC_CC2 ||
							   destination > SS_MTX_DST_LFO2_AMPLITUDE)
								return;

							if(source == SS_MTX_SRC_MOD_WHEEL &&
							   destination == SS_MTX_DST_LFO1_PITCH) {
								/* LFO1 pitch depth from the mod wheel is a strange way
								 * of setting the modulation depth. Testcase: J-Cycle.mid */
								/* The data is in 5 cent steps: 6.4 = 128 / 20 converts it to the 1/128-semitone
								 * unit RPN 5 uses, then / 1.28 to cents. */
								const int mod_range = (int)(6.4 * (double)data + 0.5);
								ss_channel_set_modulation_depth(mch, (double)mod_range / 1.28);
								return;
							}
							if(source == SS_MTX_SRC_PITCH_WHEEL &&
							   destination == SS_MTX_DST_PITCH) {
								/* Pitch wheel pitch control sets the pitch wheel range.
								 * Testcase: th07_03.mid (issue #154)
								 * A control below the centre gives no bend at all: SC-55
								 * does it, SC-88Pro doesn't, and reverse pitch bend isn't
								 * worth emulating, so the range clamps to 0..24. */
								int range = (int)data - 64;
								if(range < 0) range = 0;
								if(range > 24) range = 24;
								ss_channel_set_pitch_wheel_range(mch, range * 128);
								return;
							}

							ss_controller_matrix_set_cell(&mch->matrix, false,
							                              (SS_MatrixSource)source,
							                              (SS_MatrixDestination)destination, data);
							ss_channel_recompute_matrix(mch);
						}
						return;
					}

					/* Patch Parameter Tone Map */
					if(a2 >> 4 == 4) {
						/* This is an individual part (channel) parameter
						 * Determine the channel
						 * Note that: 0 means channel 9 (drums), and only then 1 means channel 0, 2 channel 1, etc.
						 * SC-8850 manual, page 237
						 */
						uint8_t part_idx = a2 & 0x0F;
						int channel_idx = GS_PART_TO_CHANNEL[part_idx] + channel_offset;
						if(channel_idx < 0 || channel_idx >= proc->channel_count) return;

						SS_MIDIChannel *mch = proc->midi_channels[channel_idx];

						switch(a3) {
							default:
								/* This is some other GS sysex... */
								break;

							case 0x00:
								/* Tone map number (cc32) */
								ss_channel_controller(mch, SS_MIDCON_BANK_SELECT_LSB, data, t);
								break;

							case 0x01:
								/* TONE MAP-0 NUMBER is known but not handled upstream */
								break;

							case 0x20:
								/* Equalizer on/off for this part */
								mch->midi_params.eq_enabled = data == 1;
								break;

							case 0x22: {
								/* EFX assign */
								const bool efx = data == 1;
								mch->midi_params.efx_assign = efx;
								proc->insertion_active = proc->insertion_active || efx;
								break;
							}
						}
					}
					return;
				}

				/* Drum setup */
				if(a1 == 0x41 || a1 == 0x51) {
					/* 0x51 is block B: the same setup for parts 17 and up. */
					if(proc->system_params.drum_lock) return;
					const int map = (a2 >> 4) + SS_DEFAULT_GS_DRUM_MAP;
					const int drum_key = a3;
					const int param = a2 & 0x0f;
					switch(param) {
						default:
							/* Not recognized */
							return;

						case 0x0: {
							/* Drum map name, cool! */
							break;
						}

						case 0x1: {
							/* Here it's relative to 60, not 64 like NRPN. For some reason... */
							const int pitch = (int)data - 60;
							for(int ch = 0; ch < proc->channel_count; ch++) {
								SS_MIDIChannel *mch = proc->midi_channels[ch];
								if(!mch || mch->midi_params.drum_map != map) continue;
								/* Apply same thing: SC-55 uses 100 cents, SC-88 and above is 50 */
								mch->drum_params[drum_key].pitch = (float)(pitch * (mch->bank_lsb == 1 ? 100 : 50));
							}
							break;
						}

						case 0x2: {
							/* Drum level */
							const float gain = (float)data / 120.0f;
							for(int ch = 0; ch < proc->channel_count; ch++) {
								SS_MIDIChannel *mch = proc->midi_channels[ch];
								if(!mch || mch->midi_params.drum_map != map) continue;
								mch->drum_params[drum_key].gain = gain;
							}
							break;
						}

						case 0x3: {
							/* Drum Assign Group (exclusive class) */
							for(int ch = 0; ch < proc->channel_count; ch++) {
								SS_MIDIChannel *mch = proc->midi_channels[ch];
								if(!mch || mch->midi_params.drum_map != map) continue;
								mch->drum_params[drum_key].exclusive_class = data;
							}
							break;
						}

						case 0x4: {
							/* Pan */
							for(int ch = 0; ch < proc->channel_count; ch++) {
								SS_MIDIChannel *mch = proc->midi_channels[ch];
								if(!mch || mch->midi_params.drum_map != map) continue;
								mch->drum_params[drum_key].pan = data;
							}
							break;
						}

						case 0x5: {
							/* Reverb */
							const float gain = (float)data / 127.0f;
							for(int ch = 0; ch < proc->channel_count; ch++) {
								SS_MIDIChannel *mch = proc->midi_channels[ch];
								if(!mch || mch->midi_params.drum_map != map) continue;
								mch->drum_params[drum_key].reverb_gain = gain;
							}
							break;
						}

						case 0x6: {
							/* Chorus */
							const float gain = (float)data / 127.0f;
							for(int ch = 0; ch < proc->channel_count; ch++) {
								SS_MIDIChannel *mch = proc->midi_channels[ch];
								if(!mch || mch->midi_params.drum_map != map) continue;
								mch->drum_params[drum_key].chorus_gain = gain;
							}
							break;
						}

						case 0x7: {
							/* Receive Note Off */
							for(int ch = 0; ch < proc->channel_count; ch++) {
								SS_MIDIChannel *mch = proc->midi_channels[ch];
								if(!mch || mch->midi_params.drum_map != map) continue;
								mch->drum_params[drum_key].rx_note_off = data == 1;
							}
							break;
						}

						case 0x8: {
							/* Receive Note On */
							for(int ch = 0; ch < proc->channel_count; ch++) {
								SS_MIDIChannel *mch = proc->midi_channels[ch];
								if(!mch || mch->midi_params.drum_map != map) continue;
								mch->drum_params[drum_key].rx_note_on = data == 1;
							}
							break;
						}

						case 0x9: {
							/* Delay */
							const float gain = (float)data / 127.0f;
							for(int ch = 0; ch < proc->channel_count; ch++) {
								SS_MIDIChannel *mch = proc->midi_channels[ch];
								if(!mch || mch->midi_params.drum_map != map) continue;
								mch->drum_params[drum_key].delay_gain = gain;
							}
							break;
						}
					}
					return;
				}

				/* Not recognized */
				return;
			}

			case 0x45: {
				/* Display commands! */
				break;
			}

			/* Some Roland */
			case 0x16: {
				if(syx[4] == 0x10) {
					/* This is a Roland master volume message */
					ss_processor_set_midi_volume(proc, (double)syx[7] / 100.0);
					return;
				} else {
					/* Unrecognized sysex */
				}
				break;
			}
		}
	} else {
		/* Unrecognized sysex */
		return;
	}
}
