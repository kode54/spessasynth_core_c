/**
 * handle_xg.c
 * Yamaha XG SysEx handler
 * Port of handle_xg.ts.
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

/* ── System Exclusive: Yamaha XG ─────────────────────────────────────────── */

extern void ss_processor_set_midi_volume(SS_Processor *proc, double volume);
extern void ss_channel_set_custom_controller(SS_MIDIChannel *ch, SS_CustomController type, double val);
extern void ss_processor_event_emit(SS_Processor *proc, SS_SynthEventType type,
                                    int channel, int v1, int v2);
extern void ss_channel_set_pitch_wheel_range(SS_MIDIChannel *ch, int value);
extern void ss_channel_set_modulation_depth(SS_MIDIChannel *ch, double cents);

/**
 * Handles a Yamaha XG system exclusive
 * http://www.studio4all.de/htmle/main91.html
 * @param proc           the processor the message is for.
 * @param syx            message bytes after 0xF0, manufacturer ID first.
 * @param len            length of @p syx in bytes.
 * @param t              seconds on the engine clock.
 * @param channel_offset added to the message's channel, for multi-port setups.
 */
void ss_sysex_yamaha(SS_Processor *proc, const uint8_t *syx, size_t len, double t, int channel_offset) {
	/*  data[0]=0x43, data[1]=0x10 (parameter change), data[2]=0x4c (XG),
	          data[3]=addr1, data[4]=addr2, data[5]=addr3, data[6]=value */
	if(len < 7) return;
	/* Any parameter-change status 1n; the bulk dump (0n) and request (2n, 3n)
	 * statuses are laid out differently and are not handled. */
	if((syx[1] & 0xf0) != 0x10 || syx[2] != 0x4c) return;

	uint8_t a1 = syx[3];
	uint8_t a2 = syx[4];
	uint8_t a3 = syx[5];
	uint8_t data = syx[6];

	/* GM only accepts the mode messages (XG system on, all-parameter reset);
	 * every other XG parameter is ignored while the system is GM. */
	if(proc->midi_params.system == SS_SYSTEM_GM &&
	   !(a1 == 0x00 && a2 == 0x00 && (a3 == 0x7e || a3 == 0x7f)))
		return;

	/* XG System parameters (addr1=0x00, addr2=0x00) */
	if(a1 == 0x00 && a2 == 0x00) {
		switch(a3) {
			case 0x00: /* Master tune (4-nibble) */
				if(len >= 10) {
					uint32_t tune = ((uint32_t)(syx[6] & 0x0f) << 12) |
					                ((uint32_t)(syx[7] & 0x0f) << 8) |
					                ((uint32_t)(syx[8] & 0x0f) << 4) |
					                (uint32_t)(syx[9] & 0x0f);
					ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_FINE_TUNE,
					                                ((float)tune - 1024.0f) / 10.0f);
				}
				break;
			case 0x04: /* Master volume */
				ss_processor_set_midi_volume(proc, (double)data / 127.0);
				break;
			case 0x05: /* Master attenuation */
				ss_processor_set_midi_volume(proc, (double)(127 - data) / 127.0);
				break;
			case 0x06: /* Master transpose (semitones) */
				ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_KEY_SHIFT,
				                                (double)((int)data - 64));
				break;
			case 0x7e: /* XG Reset */
			case 0x7f: /* XG System On */
				/* Upstream's reset("xg"): the system is applied first so the
				 * channel resets pick up XG's drum map and banks. */
				ss_processor_system_reset_to(proc, SS_SYSTEM_XG);
				break;
			default:
				break;
		}
		return;
	}

	/* XG Effect block parameters (addr1=0x02, addr2=0x01): reverb, chorus and
	 * variation type/return, variation connection/part. */
	if(a1 == 0x02 && a2 == 0x01) {
		/* Each address group is gated on its own lock flag. */
		const bool is_reverb = a3 == 0x00 || (a3 >= 0x02 && a3 <= 0x0d) ||
		                       (a3 >= 0x10 && a3 <= 0x15);
		if(is_reverb && proc->system_params.xg_reverb_lock) return;
		const bool is_chorus = a3 == 0x20 || (a3 >= 0x22 && a3 <= 0x2e) ||
		                       (a3 >= 0x30 && a3 <= 0x35);
		if(is_chorus && proc->system_params.xg_chorus_lock) return;
		const bool is_variation = a3 == 0x40 || (a3 >= 0x42 && a3 <= 0x5b) ||
		                          (a3 >= 0x70 && a3 <= 0x75);
		if(is_variation && proc->system_params.xg_variation_lock) return;
		switch(a3) {
			case 0x00: /* Reverb type (MSB<<8 | LSB) */
				if(len >= 8)
					ss_xg_block_set_type(proc->xg_reverb, ((uint32_t)syx[6] << 8) | syx[7]);
				break;
			case 0x0c: /* Reverb return */
				proc->xg_reverb->return_level = data;
				break;
			case 0x0d: /* Reverb pan */
				proc->xg_reverb->pan = data;
				break;
			case 0x02: case 0x03: case 0x04: case 0x05: case 0x06:
			case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: /* Reverb params 0-9 */
				if(proc->xg_reverb->processor)
					proc->xg_reverb->processor->set_parameter(proc->xg_reverb->processor, a3 - 0x02, data);
				break;
			case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: /* Reverb params 10-15 */
				if(proc->xg_reverb->processor)
					proc->xg_reverb->processor->set_parameter(proc->xg_reverb->processor, a3 - 0x06, data);
				break;
			case 0x20: /* Chorus type */
				if(len >= 8)
					ss_xg_block_set_type(proc->xg_chorus, ((uint32_t)syx[6] << 8) | syx[7]);
				break;
			case 0x2c: /* Chorus return */
				proc->xg_chorus->return_level = data;
				break;
			case 0x2d: /* Chorus pan */
				proc->xg_chorus->pan = data;
				break;
			case 0x2e: /* Chorus send to reverb */
				proc->xg_chorus->send_to_reverb = data;
				break;
			case 0x22: case 0x23: case 0x24: case 0x25: case 0x26:
			case 0x27: case 0x28: case 0x29: case 0x2a: case 0x2b: /* Chorus params 0-9 */
				if(proc->xg_chorus->processor)
					proc->xg_chorus->processor->set_parameter(proc->xg_chorus->processor, a3 - 0x22, data);
				break;
			case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: /* Chorus params 10-15 */
				if(proc->xg_chorus->processor)
					proc->xg_chorus->processor->set_parameter(proc->xg_chorus->processor, a3 - 0x26, data);
				break;
			case 0x40: /* Variation type */
				if(len >= 8)
					ss_xg_block_set_type(proc->xg_variation, ((uint32_t)syx[6] << 8) | syx[7]);
				break;
			case 0x56: /* Variation return */
				proc->xg_variation->return_level = data;
				break;
			case 0x57: /* Variation pan */
				proc->xg_variation->pan = data;
				break;
			case 0x58: /* Variation send to reverb */
				proc->xg_variation->send_to_reverb = data;
				break;
			case 0x59: /* Variation send to chorus */
				proc->xg_variation->send_to_chorus = data;
				break;
			case 0x5a: /* Variation connection: 0 = insertion, 1 = system */
				proc->xg_variation_insertion = (data == 0);
				break;
			case 0x5b: /* Variation part number */
				/* No channel offset: the part number indexes the processor's
				 * channel array directly, as upstream does. */
				proc->xg_variation->part_number = (int)data;
				break;
			case 0x42: case 0x44: case 0x46: case 0x48: case 0x4a:
			case 0x4c: case 0x4e: case 0x50: case 0x52: case 0x54: /* Variation params 0-9 (14-bit) */
				if(proc->xg_variation->processor && len >= 8)
					proc->xg_variation->processor->set_parameter(proc->xg_variation->processor,
						(a3 - 0x42) >> 1, ((int)data << 7) | syx[7]);
				break;
			case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: /* Variation params 10-15 */
				if(proc->xg_variation->processor)
					proc->xg_variation->processor->set_parameter(proc->xg_variation->processor, a3 - 0x66, data);
				break;
			default:
				break;
		}
		return;
	}

	/* XG EFFECT 2 (addr1=0x03, addr2=insertion unit 0-3).  Each unit runs on one
	 * part: the part named at addr3=0x0c renders through it instead of dry. */
	if(a1 == 0x03) {
		if(proc->system_params.xg_insertion_lock) return;
		if(a2 >= SS_XG_INSERTION_COUNT) return;
		SS_XGEffectBlock *ins = proc->xg_insertion[a2];
		switch(a3) {
			default:
				break;
			case 0x00: /* Type (MSB<<8 | LSB) */
				if(len >= 8)
					ss_xg_block_set_type(ins, ((uint32_t)syx[6] << 8) | syx[7]);
				break;
			case 0x02: case 0x03: case 0x04: case 0x05: case 0x06:
			case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: /* Params 0-9 */
				ss_xg_block_set_parameter(ins, a3 - 0x02, data);
				break;
			case 0x0c: /* Part number */
				ins->part_number = (int)data;
				break;
			case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: /* Params 10-15 */
				ss_xg_block_set_parameter(ins, a3 - 0x16, data);
				break;
			case 0x30: case 0x32: case 0x34: case 0x36: case 0x38:
			case 0x3a: case 0x3c: case 0x3e: case 0x40: case 0x42: /* Params 0-9 (14-bit) */
				if(len >= 8)
					ss_xg_block_set_parameter(ins, (a3 - 0x30) >> 1, ((int)data << 7) | syx[7]);
				break;
		}
		return;
	}

	/* XG Part parameters (addr1=0x08, addr2=channel) */
	if(a1 == 0x08) {
		int channel_idx = (int)(a2) + channel_offset;
		if(channel_idx < 0 || channel_idx >= proc->channel_count) return;
		SS_MIDIChannel *mch = proc->midi_channels[channel_idx];

		/* XG controller matrix: six destinations per source (pitch, cutoff,
		 * amplitude, LFO1 pitch/filter/amplitude). Tested against s-yxg50.
		 * 0x20 and 0x23 sit inside the mod-wheel and pitch-wheel ranges but
		 * are aliases (modulation depth range, bend pitch control), handled
		 * in the switch below instead. */
		if((a3 >= 0x1d && a3 <= 0x1f) || (a3 >= 0x21 && a3 <= 0x22) ||
		   (a3 >= 0x24 && a3 <= 0x28) || (a3 >= 0x4d && a3 <= 0x58) ||
		   (a3 >= 0x5a && a3 <= 0x5f) || (a3 >= 0x61 && a3 <= 0x66)) {
			int start_addr;
			SS_MatrixSource source;
			if(a3 <= 0x22) { start_addr = 0x1d; source = SS_MTX_SRC_MOD_WHEEL; }
			else if(a3 <= 0x28) { start_addr = 0x23; source = SS_MTX_SRC_PITCH_WHEEL; }
			else if(a3 <= 0x52) { start_addr = 0x4d; source = SS_MTX_SRC_CHANNEL_PRESSURE; }
			else if(a3 <= 0x58) { start_addr = 0x53; source = SS_MTX_SRC_POLY_PRESSURE; }
			else if(a3 <= 0x5f) { start_addr = 0x5a; source = SS_MTX_SRC_CC1; }
			else { start_addr = 0x61; source = SS_MTX_SRC_CC2; }
			static const SS_MatrixDestination dests[6] = {
				SS_MTX_DST_PITCH, SS_MTX_DST_CUTOFF, SS_MTX_DST_AMPLITUDE,
				SS_MTX_DST_LFO1_PITCH, SS_MTX_DST_LFO1_FILTER, SS_MTX_DST_LFO1_AMPLITUDE
			};
			const int di = a3 - start_addr;
			if(di >= 0 && di < 6) {
				ss_controller_matrix_set_cell(&mch->matrix, true, source, dests[di], data);
				ss_channel_recompute_matrix(mch);
			}
			return;
		}

		switch(a3) {
			default:
				/* Unsupported XG message */
				break;
			case 0x01: /* Bank select MSB (CC0) */
				ss_channel_controller(mch, SS_MIDCON_BANK_SELECT, (int)data, t);
				break;
			case 0x02: /* Bank select LSB (CC32) */
				ss_channel_controller(mch, SS_MIDCON_BANK_SELECT_LSB, (int)data, t);
				break;
			case 0x03: /* Program change */
				ss_channel_program_change(mch, (int)data);
				break;
			case 0x04: /* Rx. channel */
				mch->midi_params.rx_channel = data == 0x7f ? -1 : (int)data + channel_offset;
				proc->custom_channel_numbers = proc->custom_channel_numbers || (mch->midi_params.rx_channel != mch->channel_number);
				break;
			case 0x05: /* Poly/mono mode */
				if(mch->midi_params.poly_mode != (data == 1)) {
					mch->midi_params.poly_mode = (data == 1);
					/* A mode switch starts mono mode fresh. */
					mch->last_mono_note = -1;
				}
				break;
			case 0x06: /* Same note number key on assign (assign mode) */
				ss_channel_set_midi_parameter(mch, SS_CHANNEL_MIDI_ASSIGN_MODE,
				                              (double)data);
				break;
			case 0x07: /* Part mode (0=melodic, else=drum) */
				/* Upstream routes both the XG PART MODE and the GS USE FOR
				 * RHYTHM PART messages through one setPartMode, which picks
				 * the bank (XG/GM2) or the drum request flag (GS/GM) itself.
				 * Neither emits a host event: upstream's setPartMode and
				 * setDrumFlag call no callEvent, so the part change is silent
				 * to the host until the next programChange. */
				ss_channel_set_part_mode(mch, (int)data);
				break;
			case 0x08: /* Note shift (key shift) — ignore on drum channels */
				ss_channel_set_midi_parameter(mch, SS_CHANNEL_MIDI_KEY_SHIFT, (double)((int)data - 64));
				break;
			case 0x0b: /* Volume (CC7) */
				ss_channel_controller(mch, SS_MIDCON_MAIN_VOLUME, (int)data, t);
				break;
			case 0x0c: /* Velocity Sense Depth */
				mch->midi_params.velocity_sense_depth = (uint8_t)data;
				break;
			case 0x0d: /* Velocity Sense Offset */
				mch->midi_params.velocity_sense_offset = (uint8_t)data;
				break;
			case 0x0e: /* Pan (0=random) */
				if(data == 0) {
					mch->midi_params.random_pan = true;
				} else {
					mch->midi_params.random_pan = false;
					ss_channel_controller(mch, SS_MIDCON_PAN, (int)data, t);
				}
				break;
			case 0x12: /* Chorus send (CC93) */
				ss_channel_controller(mch, SS_MIDCON_CHORUS_DEPTH, (int)data, t);
				break;
			case 0x13: /* Reverb send (CC91) */
				ss_channel_controller(mch, SS_MIDCON_REVERB_DEPTH, (int)data, t);
				break;
			case 0x11: /* Dry level */
				mch->midi_params.dry_level = data;
				break;
			case 0x14: /* Variation send (CC94) */
				ss_channel_controller(mch, SS_MIDCON_VARIATION_DEPTH, (int)data, t);
				break;
			case 0x15: /* Vibrato rate (CC76) */
				ss_channel_controller(mch, SS_MIDCON_VIBRATO_RATE, (int)data, t);
				break;
			case 0x16: /* Vibrato depth (CC77) */
				ss_channel_controller(mch, SS_MIDCON_VIBRATO_DEPTH, (int)data, t);
				break;
			case 0x17: /* Vibrato delay (CC78) */
				ss_channel_controller(mch, SS_MIDCON_VIBRATO_DELAY, (int)data, t);
				break;
			case 0x18: /* Filter cutoff (CC74) */
				ss_channel_controller(mch, SS_MIDCON_BRIGHTNESS, (int)data, t);
				break;
			case 0x19: /* Filter resonance (CC71) */
				ss_channel_controller(mch, SS_MIDCON_FILTER_RESONANCE, (int)data, t);
				break;
			case 0x1a: /* Attack time (CC73) */
				ss_channel_controller(mch, SS_MIDCON_ATTACK_TIME, (int)data, t);
				break;
			case 0x1b: /* Decay time (CC75) */
				ss_channel_controller(mch, SS_MIDCON_DECAY_TIME, (int)data, t);
				break;
			case 0x1c: /* Release time (CC72) */
				ss_channel_controller(mch, SS_MIDCON_RELEASE_TIME, (int)data, t);
				break;
			case 0x20: /* MW LFO PMOD depth — alias to modulation depth range.
				          XG engines stop at about 200 cents (measured on S-YXG50). */
				ss_channel_set_modulation_depth(mch,
				    (double)((int)(6.4 * (double)(data > 40 ? 40 : data) + 0.5)) / 1.28);
				break;
			case 0x23: /* Bend pitch control — a control below center gives no bend. */
				{
					int range = (int)data - 64;
					if(range < 0) range = 0;
					if(range > 24) range = 24;
					ss_channel_set_pitch_wheel_range(mch, range * 128);
				}
				break;
			case 0x59: /* AC1 controller number */
				mch->midi_params.cc1 = (int)data;
				ss_channel_recompute_matrix(mch);
				break;
			case 0x60: /* AC2 controller number */
				mch->midi_params.cc2 = (int)data;
				ss_channel_recompute_matrix(mch);
				break;
			case 0x67: /* Portamento switch */
				ss_channel_controller(mch, SS_MIDCON_PORTAMENTO_ON_OFF,
				                      data == 1 ? 127 : 0, t);
				break;
			case 0x68: /* Portamento time */
				ss_channel_controller(mch, SS_MIDCON_PORTAMENTO_TIME, (int)data, t);
				break;
		}
		return;
	}

	/* XG Drum setup (addr1 high nibble = 3, e.g. 0x30-0x3F) */
	if((a1 >> 4) == 3) {
		if(proc->system_params.drum_lock) return;
		uint8_t drum_key = a2;
		/* Setup number 0 is Drum Setup 2, so a part only answers when it
		 * carries this setup's map: XG parts in setup 2 are map 2, and a kit
		 * picked on a melodic part is map 3. */
		const int setup_number = (int)(a1 & 0xf) + SS_DEFAULT_XG_DRUM_MAP;
		for(int ci = 0; ci < proc->channel_count; ci++) {
			SS_MIDIChannel *mch = proc->midi_channels[ci];
			if(!mch || mch->midi_params.drum_map != setup_number) continue;
			switch(a3) {
				case 0x00: /* Drum pitch coarse */
					mch->drum_params[drum_key].pitch = (float)((int)data - 64) * 100.0f;
					break;
				case 0x01: /* Drum pitch fine */
					mch->drum_params[drum_key].pitch += (float)((int)data - 64);
					break;
				case 0x02: /* Drum level */
					mch->drum_params[drum_key].gain = (float)data / 120.0f;
					break;
				case 0x03: /* Drum alternate group (exclusive class) */
					mch->drum_params[drum_key].exclusive_class = data;
					break;
				case 0x04: /* Drum pan */
					mch->drum_params[drum_key].pan = data;
					break;
				case 0x05: /* Drum reverb send */
					mch->drum_params[drum_key].reverb_gain = (float)data / 127.0f;
					break;
				case 0x06: /* Drum chorus send */
					mch->drum_params[drum_key].chorus_gain = (float)data / 127.0f;
					break;
				case 0x07: /* Drum variation (delay) send */
					mch->drum_params[drum_key].delay_gain = (float)data / 127.0f;
					break;
				case 0x09: /* Receive note off */
					mch->drum_params[drum_key].rx_note_off = (data == 1);
					break;
				case 0x0a: /* Receive note on */
					mch->drum_params[drum_key].rx_note_on = (data == 1);
					break;
				default:
					break;
			}
		}
	}
}
