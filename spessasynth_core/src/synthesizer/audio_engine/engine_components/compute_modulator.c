/**
 * compute_modulator.c
 * SS_Voice modulator computation
 * Port of compute_modulator.ts
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/midi_enums.h>
#include <spessasynth_core/soundbank_enums.h>
#include <spessasynth_core/synth.h>
#else
#include "spessasynth/midi/midi_enums.h"
#include "spessasynth/soundbank/soundbank_enums.h"
#include "spessasynth/synthesizer/synth.h"
#endif

/* ── Compute modulators (SFe 4.0 model) ──────────────────────────────────── */

#include "../../../soundbank/modulator_curve.h"

/*
 * Evaluate a modulator source value (SFe 4.0 §7.2 center-max mapping) and
 * apply its curve. The 7-bit sources (CC, velocity, key, pressures) map
 * through ss_source_value_7bit, the 14-bit ones (pitch wheel, ranges)
 * through ss_source_value_14bit; CC sources use the MSB only.
 */
static double get_source_value(const SS_MIDIChannel *ch, const SS_Voice *v,
                               uint16_t source_enum,
                               const SS_CustomCurve *custom_curve) {
	bool is_cc = (source_enum & 0x80) != 0;
	uint8_t idx = source_enum & 0x7F;
	bool is_negative = (source_enum & 0x100) != 0;
	bool is_bipolar = (source_enum & 0x200) != 0;
	int curve = (source_enum >> 10) & 0x3F;

	int x;
	if(is_cc) {
		x = ss_source_value_7bit(ch->midi_controllers[idx] >> 7);
	} else {
		switch(idx) {
			case SS_MODSRC_NOTE_ON_VELOCITY:
				x = ss_source_value_7bit(v->velocity);
				break;
			case SS_MODSRC_NOTE_ON_KEYNUM:
				x = ss_source_value_7bit(v->target_key);
				break;
			case SS_MODSRC_POLY_PRESSURE:
				x = ss_source_value_7bit(ch->poly_pressures[v->midi_note]);
				break;
			case SS_MODSRC_CHANNEL_PRESSURE:
				x = ss_source_value_7bit(ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_CHANNEL_PRESSURE] >> 7);
				break;
			case SS_MODSRC_PITCH_WHEEL: {
				int pw = ch->per_note_pitch ? (int)ch->pitch_wheels[v->midi_note]
				                            : ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_PITCH_WHEEL];
				x = ss_source_value_14bit(pw);
				break;
			}
			case SS_MODSRC_PITCH_WHEEL_RANGE: {
				/* Stored as range * 128 (1/128 semitone steps). */
				int r = ch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_PITCH_WHEEL_RANGE];
				if(r > 16383) r = 16383;
				x = ss_source_value_14bit(r);
				break;
			}
			case SS_MODSRC_MODULATION_DEPTH_RANGE: {
				/* C stores modulation depth as cents/50 in this custom slot;
				 * the source is full at 16 semitones (cents * 1.28 * 8). */
				double cents = ch->custom_controllers[SS_CUSTOM_CTRL_MODULATION_MULTIPLIER] * 50.0;
				int r = (int)round(cents * 1.28) * 8;
				if(r > 16383) r = 16383;
				x = ss_source_value_14bit(r);
				break;
			}
			case SS_MODSRC_NO_CONTROLLER:
			default:
				/* No controller is the end of the range (exactly 1). */
				x = 16384;
				break;
		}
	}

	if(curve == SS_MODCURVE_CUSTOM && custom_curve)
		return ss_custom_curve_value(custom_curve, x, is_bipolar, is_negative);
	const int transform = (is_bipolar ? 2 : 0) | (is_negative ? 1 : 0);
	return ss_modcurve_sfe_value(transform, curve, x);
}

/* Store a real into an int16 generator slot: truncate toward zero, as an
 * Int16Array store does.  Callers clamp first, so this only drops the fraction. */
static int16_t store_int16(double value) {
	if(value > 32767.0) return 32767;
	if(value < -32768.0) return -32768;
	return (int16_t)value;
}

/* The generators a voice's modulators are applied on top of: the voice's own,
 * plus the channel's generator offsets that NRPN writes populate. Upstream
 * saturates the offset sum at int16 (a negative offset must not wrap -32768
 * into a long envelope time). */
static void resolve_base_generators(const SS_Voice *v, const SS_MIDIChannel *ch,
                                    int16_t *out) {
	if(!ch->generator_offsets_enabled) {
		memcpy(out, v->generators, SS_GEN_COUNT * sizeof(int16_t));
		return;
	}
	for(int i = 0; i < SS_GEN_COUNT; i++) {
		int sum = (int)v->generators[i] + (int)ch->generator_offsets[i];
		if(sum > 32767) sum = 32767;
		if(sum < -32768) sum = -32768;
		out[i] = (int16_t)sum;
	}
}

/* The final value of a generator after its modulators (SFe 4.0 §7.1):
 * sampleModes truncates and any value outside 0..4 becomes 0; every other
 * generator saturates at its limits (applied instantly to prevent -32k
 * overflow, cf. gm.dls polysynth). The result truncates into the int16 slot.
 * Matches upstream v4.4.13, which reverted the unclamped-initialFilterFc
 * experiment from the pre-release WIP branch. */
static int16_t final_generator_value(int gen, double sum) {
	if(gen == SS_GEN_SAMPLE_MODES) {
		int mode = (int)sum; /* trunc toward zero */
		return (int16_t)((mode >= 0 && mode <= 4) ? mode : 0);
	}
	const SS_GeneratorLimit *lim = &SS_GENERATOR_LIMITS[gen];
	if(sum > (double)lim->max) sum = (double)lim->max;
	if(sum < (double)lim->min) sum = (double)lim->min;
	return store_int16(sum);
}

/* Compute one modulator's own output and cache it on the modulator as a full
 * float (upstream modulatorValues is a Float64Array). Both recompute paths sum
 * these floats, so they agree. The cached value is this modulator's
 * contribution alone, never a running total. */
static double compute_one_modulator(SS_Voice *v, const SS_MIDIChannel *ch,
                                    SS_Modulator *m) {
	if(!m->transform_amount) {
		m->current_value = 0.0f;
		return 0.0f;
	}

	double src = get_source_value(ch, v, m->source_enum, m->primary_curve);
	double asrc = get_source_value(ch, v, m->amount_source_enum, m->amount_curve);

	double val = src * asrc * m->transform_amount;

	if(m->transform_type == SS_MODTRANS_ABSOLUTE)
		val = fabs(val);

	m->current_value = (float)val;
	return val;
}

/* True if this modulator reads the source that just moved, on either input. */
static bool modulator_uses_source(const SS_Modulator *m, bool source_is_cc,
                                  int source_index) {
	const bool primary_is_cc = (m->source_enum & 0x80) != 0;
	const bool amount_is_cc = (m->amount_source_enum & 0x80) != 0;
	return (primary_is_cc == source_is_cc && (m->source_enum & 0x7F) == source_index) ||
	       (amount_is_cc == source_is_cc && (m->amount_source_enum & 0x7F) == source_index);
}

/*
 * Recompute a voice's modulated generators.
 *
 * source_uses_cc < 0 recomputes everything.  Otherwise only the modulators
 * reading the named source are recomputed and their destinations rebuilt, which
 * is all a single controller moving can actually disturb.
 *
 * The two paths round differently, and deliberately so, because upstream's do.
 * Recomputing everything accumulates through the int16 generator slot, so each
 * contribution is truncated as it lands; the filtered path sums the cached
 * contributions in floating point and truncates once at the end.  A destination
 * driven by several modulators can differ by a count between them.
 */
void ss_voice_compute_modulators_for(SS_Voice *v, const SS_MIDIChannel *ch,
                                     double time, int source_uses_cc,
                                     int source_index) {
	(void)time;

	if(source_uses_cc < 0) {
		/* Everything: sum the base generators and every modulator in floating
		 * point, then clamp once per generator (SFe 4.0 §7.1). Only the final
		 * sum saturates, so the order of the modulators never matters. */
		int16_t base[SS_GEN_COUNT];
		resolve_base_generators(v, ch, base);
		double sums[SS_GEN_COUNT];
		for(int g = 0; g < SS_GEN_COUNT; g++) sums[g] = (double)base[g];

		for(size_t mi = 0; mi < v->modulator_count; mi++) {
			SS_Modulator *m = &v->modulators[mi];
			if(m->dest_enum >= SS_GEN_COUNT) continue;
			sums[m->dest_enum] += compute_one_modulator(v, ch, m);
		}

		for(int g = 0; g < SS_GEN_COUNT; g++)
			v->modulated_generators[g] = final_generator_value(g, sums[g]);
		return;
	}

	/* Only the modulators reading the source that moved.  Each of their
	 * destinations is rebuilt from the base generator plus every modulator
	 * aimed there, cached values included, so the ones that were not
	 * recomputed keep contributing what they last produced. */
	const bool source_is_cc = (source_uses_cc != 0);
	int16_t base[SS_GEN_COUNT];
	bool base_ready = false;

	for(size_t mi = 0; mi < v->modulator_count; mi++) {
		SS_Modulator *m = &v->modulators[mi];
		if(m->dest_enum >= SS_GEN_COUNT) continue;
		if(!modulator_uses_source(m, source_is_cc, source_index)) continue;

		if(!base_ready) {
			resolve_base_generators(v, ch, base);
			base_ready = true;
		}

		const uint16_t dest = m->dest_enum;
		compute_one_modulator(v, ch, m);

		double out = (double)base[dest];
		for(size_t mj = 0; mj < v->modulator_count; mj++)
			if(v->modulators[mj].dest_enum == dest)
				out += (double)v->modulators[mj].current_value;

		v->modulated_generators[dest] = final_generator_value(dest, out);
	}
}

void ss_voice_compute_modulators(SS_Voice *v, const SS_MIDIChannel *ch,
                                 double time) {
	ss_voice_compute_modulators_for(v, ch, time, -1, 0);
}

/* helper */
void ss_channel_compute_modulators_for(SS_MIDIChannel *ch, double time,
                                       int source_uses_cc, int source_index) {
	for(size_t v = 0; v < ch->voice_count; v++) {
		SS_Voice *voice = ch->voices[v];
		if(!voice || !voice->is_active) continue;
		ss_voice_compute_modulators_for(voice, ch, time,
		                                source_uses_cc, source_index);
	}
}

void ss_channel_compute_modulators(SS_MIDIChannel *ch, double time) {
	ss_channel_compute_modulators_for(ch, time, -1, 0);
}
