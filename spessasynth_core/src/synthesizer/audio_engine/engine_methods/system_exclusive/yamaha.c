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

/* ── XG parameter setters ────────────────────────────────────────────────── */
/* Shared by the 1n parameter-change path and the 0n bulk-dump replay so both
 * use one mapping table. The bodies below are the original 08 pp / 02 01
 * switches, moved verbatim; only the value plumbing differs. */

/**
 * Applies one XG part parameter (addr3 = @p a3, value = @p data) to a channel.
 * @p channel_offset is added to the Rx channel for multi-port setups.
 */
static void ss_xg_part_set(SS_Processor *proc, SS_MIDIChannel *mch, int channel_offset,
                           uint32_t a3, uint8_t data, double t) {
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
		const int di = (int)a3 - start_addr;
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
}

/**
 * Applies one XG effect-block parameter (addr3 = @p a3). @p v0 is the first
 * value byte; @p v1 the second (only the type and 14-bit variation params use
 * it — the caller guarantees it is present for those). Each address group is
 * gated on its own lock flag.
 */
static void ss_xg_effect_set(SS_Processor *proc, uint32_t a3, int v0, int v1) {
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
			ss_xg_block_set_type(proc->xg_reverb, ((uint32_t)v0 << 8) | (uint32_t)v1);
			break;
		case 0x0c: /* Reverb return */
			proc->xg_reverb->return_level = v0;
			break;
		case 0x0d: /* Reverb pan */
			proc->xg_reverb->pan = v0;
			break;
		case 0x02: case 0x03: case 0x04: case 0x05: case 0x06:
		case 0x07: case 0x08: case 0x09: case 0x0a: case 0x0b: /* Reverb params 0-9 */
			ss_xg_block_set_parameter(proc->xg_reverb, (int)a3 - 0x02, v0);
			break;
		case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: /* Reverb params 10-15 */
			ss_xg_block_set_parameter(proc->xg_reverb, (int)a3 - 0x06, v0);
			break;
		case 0x20: /* Chorus type */
			ss_xg_block_set_type(proc->xg_chorus, ((uint32_t)v0 << 8) | (uint32_t)v1);
			break;
		case 0x2c: /* Chorus return */
			proc->xg_chorus->return_level = v0;
			break;
		case 0x2d: /* Chorus pan */
			proc->xg_chorus->pan = v0;
			break;
		case 0x2e: /* Chorus send to reverb */
			proc->xg_chorus->send_to_reverb = v0;
			break;
		case 0x22: case 0x23: case 0x24: case 0x25: case 0x26:
		case 0x27: case 0x28: case 0x29: case 0x2a: case 0x2b: /* Chorus params 0-9 */
			ss_xg_block_set_parameter(proc->xg_chorus, (int)a3 - 0x22, v0);
			break;
		case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: /* Chorus params 10-15 */
			ss_xg_block_set_parameter(proc->xg_chorus, (int)a3 - 0x26, v0);
			break;
		case 0x40: /* Variation type */
			ss_xg_block_set_type(proc->xg_variation, ((uint32_t)v0 << 8) | (uint32_t)v1);
			break;
		case 0x56: /* Variation return */
			proc->xg_variation->return_level = v0;
			break;
		case 0x57: /* Variation pan */
			proc->xg_variation->pan = v0;
			break;
		case 0x58: /* Variation send to reverb */
			proc->xg_variation->send_to_reverb = v0;
			break;
		case 0x59: /* Variation send to chorus */
			proc->xg_variation->send_to_chorus = v0;
			break;
		case 0x5a: /* Variation connection: 0 = insertion, 1 = system */
			proc->xg_variation_insertion = (v0 == 0);
			ss_xg_block_set_insertion(proc->xg_variation, v0 == 0);
			break;
		case 0x5b: /* Variation part number */
			/* No channel offset: the part number indexes the processor's
			 * channel array directly, as upstream does. */
			ss_xg_block_set_part(proc->xg_variation, (int)v0);
			break;
		case 0x42: case 0x44: case 0x46: case 0x48: case 0x4a:
		case 0x4c: case 0x4e: case 0x50: case 0x52: case 0x54: /* Variation params 0-9 (14-bit) */
			ss_xg_block_set_parameter(proc->xg_variation, ((int)a3 - 0x42) >> 1, ((int)v0 << 7) | v1);
			break;
		case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: /* Variation params 10-15 */
			ss_xg_block_set_parameter(proc->xg_variation, (int)a3 - 0x66, v0);
			break;
		default:
			break;
	}
}

/**
 * Replays a bulk-dumped part block (the 08 pp address space). @p base is the
 * dump's addr_lo, so data[i] lands at part address base+i. The standard block
 * (base 0) needs a specific order: part mode first (switching to a drum part
 * re-inits the kit to program 0), then bank MSB/LSB, then program (program
 * change resolves the preset from the current bank); detune is decoded
 * separately. Extended blocks (base != 0, e.g. 0x30/0x41) carry the pressure /
 * CC1 / CC2 matrix, assignable controllers and portamento (0x4d-0x68) plus
 * fields with no engine target (scale tuning, note/velocity range); these are
 * applied in address order and the unsupported ones fall through the switch
 * default. Replaying at absolute addresses is what keeps an extended block from
 * clobbering rx channel/mode/program, which live below 0x30.
 */
static void ss_xg_part_apply_block(SS_Processor *proc, SS_MIDIChannel *mch,
                                   int channel_offset, const uint8_t *data,
                                   size_t size, uint32_t base, double t) {
	if(base == 0x00) {
		if(size > 0x07)
			ss_xg_part_set(proc, mch, channel_offset, 0x07, data[0x07], t);
		if(size > 0x02) {
			ss_xg_part_set(proc, mch, channel_offset, 0x01, data[0x01], t);
			ss_xg_part_set(proc, mch, channel_offset, 0x02, data[0x02], t);
		}
		if(size > 0x03)
			ss_xg_part_set(proc, mch, channel_offset, 0x03, data[0x03], t);
		if(size > 0x0a) {
			/* Detune (09/0a): firmware formula (S-MU2000 detune_cents) — raw
			 * bytes, 0x800 = center, scaled to cents about A4 = 440 Hz. */
			const int d = ((int)data[0x09] << 8) + ((int)data[0x0a] << 4) - 0x800;
			const int m = d * (d >= 0 ? 0x63a : 0x659);
			const int cents = m >= 0 ? (m >> 16) : -(((-m) + 0xffff) >> 16);
			ss_channel_set_midi_parameter(mch, SS_CHANNEL_MIDI_FINE_TUNE, (double)cents);
		}
	}
	for(size_t i = 0; i < size; i++) {
		const uint32_t off = base + (uint32_t)i;
		if(base == 0x00 && (off == 0x01 || off == 0x02 || off == 0x03 ||
		                    off == 0x07 || off == 0x09 || off == 0x0a))
			continue;
		ss_xg_part_set(proc, mch, channel_offset, off, data[i], t);
	}
}

/**
 * Handles a Yamaha XG bulk dump (mode 0n). Layout after F0:
 *   43 00 4C <size_hi> <size_lo> <addr_hi> <addr_mid> <addr_lo> <data…> <cs> [F7]
 * The checksum covers size + address + data (not the 43 00 4C prefix nor the
 * checksum byte); a mismatch drops the whole dump, as hardware does.
 */
static void ss_sysex_yamaha_bulk(SS_Processor *proc, const uint8_t *syx, size_t len,
                                 double t, int channel_offset) {
	if(len < 9) return;
	const size_t size = (size_t)((syx[3] & 0x7f) << 7) | (syx[4] & 0x7f);
	/* With or without the trailing F7 the SMF parser may keep. */
	if(len != 9 + size && len != 10 + size) return;
	uint32_t sum = 0;
	for(size_t i = 3; i < 8 + size; i++) sum += syx[i];
	if(((0x80 - (sum & 0x7f)) & 0x7f) != syx[8 + size]) return;
	/* Bulk dumps carry XG parameters; ignored entirely while the system is GM. */
	if(proc->midi_params.system == SS_SYSTEM_GM) return;

	const uint8_t *data = syx + 8;
	const uint8_t a1 = syx[5];
	const uint8_t a2 = syx[6];
	const uint8_t a3 = syx[7];

	/* System block (00 00 00): master tune (4 nibbles), volume, attenuation,
	 * transpose — the same fields as the 1n system handler. */
	if(a1 == 0x00 && a2 == 0x00 && a3 == 0x00) {
		if(size > 0x03) {
			uint32_t tune = ((uint32_t)(data[0] & 0x0f) << 12) |
			                ((uint32_t)(data[1] & 0x0f) << 8) |
			                ((uint32_t)(data[2] & 0x0f) << 4) |
			                (uint32_t)(data[3] & 0x0f);
			ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_FINE_TUNE,
			                                ((float)tune - 1024.0f) / 10.0f);
		}
		if(size > 0x04)
			ss_processor_set_midi_volume(proc, (double)data[0x04] / 127.0);
		if(size > 0x05)
			ss_processor_set_midi_volume(proc, (double)(127 - data[0x05]) / 127.0);
		if(size > 0x06)
			ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_KEY_SHIFT,
			                                (double)((int)data[0x06] - 64));
		return;
	}

	/* Effect block (02 01): sweep in address order. Writing a type resets the
	 * block's params to defaults, so ascending order applies the type first. */
	if(a1 == 0x02 && a2 == 0x01) {
		for(size_t i = 0; i < size;) {
			const uint32_t off = (uint32_t)a3 + (uint32_t)i;
			const bool two_byte = (off == 0x00 || off == 0x20 || off == 0x40) ||
			                      (off >= 0x42 && off <= 0x54 && (off & 1) == 0);
			if(two_byte) {
				if(i + 1 >= size) break;
				ss_xg_effect_set(proc, off, data[i], data[i + 1]);
				i += 2;
			} else {
				ss_xg_effect_set(proc, off, data[i], 0);
				i += 1;
			}
		}
		return;
	}

	/* Part block (08 pp): the standard block (addr_lo 0) and extended blocks
	 * (addr_lo 0x30/0x41 — pressure/CC1/CC2 matrix, assignable controllers,
	 * portamento) are both replayed at their absolute part addresses. Fields
	 * with no engine target (scale tuning, note/velocity range, part EQ) fall
	 * through the switch default. */
	if(a1 == 0x08) {
		const int channel_idx = (int)a2 + channel_offset;
		if(channel_idx < 0 || channel_idx >= proc->channel_count) return;
		ss_xg_part_apply_block(proc, proc->midi_channels[channel_idx],
		                       channel_offset, data, size, a3, t);
		return;
	}
	/* A/D part (10 00), drum setup (3n), master EQ (02 40) and dump requests
	 * (2n/3n) are out of scope — see docs/plans/XG-BULK-DUMP-PLAN.md. */
}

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
	if(syx[2] != 0x4c) return;
	/* Bulk dump (mode 0n) has its own layout; parameter change is 1n. The
	 * request statuses (2n, 3n) are laid out differently and are not handled. */
	if((syx[1] & 0xf0) == 0x00) {
		ss_sysex_yamaha_bulk(proc, syx, len, t, channel_offset);
		return;
	}
	if((syx[1] & 0xf0) != 0x10) return;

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
		/* The type addresses and the 14-bit variation params carry two bytes;
		 * preserve the original len >= 8 guard for those. */
		const bool two_byte = (a3 == 0x00 || a3 == 0x20 || a3 == 0x40) ||
		                      (a3 >= 0x42 && a3 <= 0x54 && (a3 & 1) == 0);
		if(two_byte && len < 8) return;
		ss_xg_effect_set(proc, a3, data, len >= 8 ? syx[7] : 0);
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
				ss_xg_block_set_part(ins, (int)data);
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
		ss_xg_part_set(proc, proc->midi_channels[channel_idx], channel_offset,
		               a3, data, t);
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
