/**
 * render_voice.c
 * SS_Voice rendering function.
 * Port of voice_render.ts
 */

#define _USE_MATH_DEFINES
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

/* ── Render voice ────────────────────────────────────────────────────────── */

enum { MIN_PAN = -500 };
enum { MAX_PAN = 500 };
enum { PAN_RESOLUTION = MAX_PAN - MIN_PAN };

/* Upstream's GS_SENDS_GAIN. It scales the GS mono sends only, never XG's. */
#define SS_GS_SENDS_GAIN 1.2

extern void ss_init_pan_table(void);
extern float ss_panTableLeft[PAN_RESOLUTION + 1];
extern float ss_panTableRight[PAN_RESOLUTION + 1];

extern void ss_channel_remove_finished_voices(SS_MIDIChannel *ch);
extern bool ss_wavetable_get_sample(SS_Voice *v, double *out, int count,
                                    SS_InterpolationType interp);
extern bool ss_volume_envelope_process(SS_VolumeEnvelope *env,
                                       int count, double gain_target);
extern void ss_volume_envelope_start_release(SS_Voice *v,
                                             SS_VolumeEnvelope *env,
                                             const int16_t *mod_gens,
                                             int target_key,
                                             double release_start_time,
                                             double start_time);
extern void ss_modulation_envelope_start_release(SS_ModulationEnvelope *env,
                                                 const SS_ModulationEnvelopeGens *gens,
                                                 const int16_t *mod_gens,
                                                 int midi_note,
                                                 double release_start_time,
                                                 double start_time);
extern double ss_modulation_envelope_get_value(const SS_ModulationEnvelope *env,
                                               double current_time);
extern double ss_abs_cents_to_hz(int cents);
extern double ss_centibel_attenuation_to_gain(double db);

/* LFO value for a phase in [0,1). All waveforms are zero and rising at the
 * default start phase of 0.25. 0 triangle, 1 saw, 2 sine, 3 square. */
static double get_lfo_value(double phase, int waveform) {
	if(waveform == 3)
		return (phase >= 0.25 && phase < 0.75) ? 1.0 : -1.0;
	if(waveform == 2)
		return sin(6.283185307179586 * (phase - 0.25));
	if(waveform == 1) {
		const double p = phase + 0.25;
		return 2.0 * (p >= 1.0 ? p - 1.0 : p) - 1.0;
	}
	return 1.0 - 4.0 * fabs(phase - 0.5);
}

/* The group a voice joins: the first one with the same pan and send levels, a
 * fresh slot if there is room, or the processor's scratch group (which then
 * holds this one voice and is mixed right away).  A claimed slot is always
 * silent: mixing a group clears it. */
static SS_VoiceSendGroup *ss_find_voice_group(SS_Processor *proc, int pan_index,
                                              double reverb, double chorus,
                                              double variation) {
	for(int i = 0; i < proc->voice_group_count; i++) {
		SS_VoiceSendGroup *g = &proc->voice_groups[i];
		if(g->pan_index == pan_index && g->reverb == reverb &&
		   g->chorus == chorus && g->variation == variation)
			return g;
	}
	SS_VoiceSendGroup *g;
	if(proc->voice_group_count < SS_MAX_VOICE_SEND_GROUPS) {
		g = &proc->voice_groups[proc->voice_group_count++];
	} else {
		g = &proc->shared_voice_group;
	}
	g->pan_index = pan_index;
	g->reverb = reverb;
	g->chorus = chorus;
	g->variation = variation;
	return g;
}

/* Pans the group sum into the channel output and adds it to the effect sends,
 * then silences it for the next voice that claims it. */
static void ss_mix_voice_group(const SS_MIDIChannel *ch, SS_VoiceSendGroup *group,
                               double *out_left, double *out_right,
                               double *reverb, double *chorus, double *delay,
                               int sample_count) {
	const double pan_left = ss_panTableLeft[group->pan_index];
	const double pan_right = ss_panTableRight[group->pan_index];
	double *input = group->samples;
	for(int i = 0; i < sample_count; i++) {
		const double s = input[i];
		out_left[i] += pan_left * s;
		out_right[i] += pan_right * s;
	}

	if(ch->synth && ch->synth->midi_params.system == SS_SYSTEM_XG) {
		SS_Processor *p = ch->synth;
		if(group->reverb > 0) {
			const double gl = pan_left * group->reverb;
			const double gr = pan_right * group->reverb;
			for(int i = 0; i < sample_count; i++) {
				const double s = input[i];
				p->xg_reverb_send_l[i] += s * gl;
				p->xg_reverb_send_r[i] += s * gr;
			}
		}
		if(group->chorus > 0) {
			const double gl = pan_left * group->chorus;
			const double gr = pan_right * group->chorus;
			for(int i = 0; i < sample_count; i++) {
				const double s = input[i];
				p->xg_chorus_send_l[i] += s * gl;
				p->xg_chorus_send_r[i] += s * gr;
			}
		}
		if(group->variation > 0) {
			const double gl = pan_left * group->variation;
			const double gr = pan_right * group->variation;
			for(int i = 0; i < sample_count; i++) {
				const double s = input[i];
				p->xg_variation_send_l[i] += s * gl;
				p->xg_variation_send_r[i] += s * gr;
			}
		}
	} else {
		/* GS effects are mono: the group sum reaches the bus unpanned. */
		if(reverb && group->reverb > 0) {
			const double gain = group->reverb * SS_GS_SENDS_GAIN;
			for(int i = 0; i < sample_count; i++)
				reverb[i] += gain * input[i];
		}
		if(chorus && group->chorus > 0) {
			const double gain = group->chorus * SS_GS_SENDS_GAIN;
			for(int i = 0; i < sample_count; i++)
				chorus[i] += gain * input[i];
		}
		if(delay && group->variation > 0) {
			const double gain = group->variation * SS_GS_SENDS_GAIN;
			for(int i = 0; i < sample_count; i++)
				delay[i] += gain * input[i];
		}
	}

	memset(input, 0, sizeof(double) * (size_t)sample_count);
}

bool ss_voice_render(SS_Voice *v,
                     const SS_MIDIChannel *ch,
                     double time_now,
                     double *out_left, double *out_right,
                     double *reverb,
                     double *chorus,
                     double *delay,
                     int sample_count,
                     SS_InterpolationType interp,
                     double vol_smoothing,
                     double filter_smoothing,
                     double pan_smoothing) {
	/* Delayed voice start (SFe): nothing runs until the voice starts */
	if(time_now < v->start_time) return true;

	/* Trigger release if needed */
	if(!v->is_in_release && time_now >= v->release_start_time) {
		v->is_in_release = true;
		ss_volume_envelope_start_release(v, &v->volume_env, v->modulated_generators,
		                                 v->target_key, v->release_start_time,
		                                 v->start_time);
		ss_modulation_envelope_start_release(&v->modulation_env, &SS_MOD_ENV_GENERATORS, v->modulated_generators,
		                                     v->midi_note, v->release_start_time,
		                                     v->start_time);
		ss_modulation_envelope_start_release(&v->mod_env2, &SS_MOD_ENV_2_GENERATORS, v->modulated_generators,
		                                     v->midi_note, v->release_start_time,
		                                     v->start_time);
		if(v->sample.looping_mode == SS_LOOP_LOOP_RELEASE)
			v->sample.is_looping = false;
	}

	v->has_rendered = true;
	if(!v->is_active) return v->is_active;

	/* ── TUNING ────────────────────────────────────────────────────────── */
	int target_key = v->target_key;
	double cents = (double)v->modulated_generators[SS_GEN_FINE_TUNE] + (double)ch->channel_octave_tuning[v->midi_note] + ch->channel_tuning_cents + ch->current_tuning + v->pitch_offset;
	double semitones = (double)v->modulated_generators[SS_GEN_COARSE_TUNE];

	/* MIDI tuning standard */
	const int program = v->preset->program;
	const SS_TuningEntry *tuning = NULL;
	if(ch->synth) {
		if(ch->synth->tunings &&
		   ch->synth->tunings[program]) {
			tuning = &ch->synth->tunings[program][v->midi_note];
		}
	}
	if(tuning) {
		/* Tuning is encoded as key and cents offset
		 * Override key, otherwise -1
		 */
		if(tuning->midi_note >= 0) target_key = tuning->midi_note;
		/* Add microtonal tuning */
		cents += tuning->cent_tuning;
	}

	/* Portamento */
	if(v->portamento_from_key > -1) {
		double elapsed = (double)((time_now - v->start_time) / v->portamento_duration);
		if(elapsed > 1.0) elapsed = 1.0;
		double diff = (double)(target_key - v->portamento_from_key);
		semitones -= diff * (1.0 - elapsed);
	}

	/* Scale tuning */
	cents += (double)(target_key - v->sample.root_key) * (double)v->modulated_generators[SS_GEN_SCALE_TUNING];

	/* ── LFOs / controller matrix ─────────────────────────────────────── */
	double lowpass_excursion = 0.0;
	double volume_excursion_cb = 0.0;
	double tremolo = 0.0;
	double voice_gain = v->gain;
	if(ch && ch->preset && ch->preset->parent_bank) voice_gain *= ch->preset->parent_bank->gain;

	/* Gain generator (SFe), positive is louder. */
	const int gain_cb = v->modulated_generators[SS_GEN_GAIN];
	if(gain_cb) voice_gain *= ss_centibel_attenuation_to_gain(-gain_cb);

	/* The filter's gain reduction of half the resonance, from initialFilterQ
	 * only (0..960 cB): 10^(-q/400). filterQOffset changes Q but not level. */
	const int q_cb = v->modulated_generators[SS_GEN_INITIAL_FILTER_Q];
	if(q_cb) voice_gain *= pow(10.0, -(double)q_cb / 400.0);

	/* GS/XG controller matrix: precomputed outputs added directly. */
	const SS_ControllerMatrix *matrix = ch ? &ch->matrix : NULL;
	const bool matrix_active = matrix && matrix->active;
	const bool is_xg_matrix = matrix && matrix->is_xg;
	const double *mOut = matrix ? matrix->outputs : NULL;
	int mRow = SS_MATRIX_CHANNEL_ROW;
	if(matrix_active) {
		if(matrix->per_note_rows ||
		   (matrix->poly_pressure_active && ch->poly_pressures[v->midi_note] > 0))
			mRow = v->midi_note * SS_MATRIX_DEST_COUNT;
		cents += mOut[mRow + SS_MTX_DST_PITCH];
		lowpass_excursion += mOut[mRow + SS_MTX_DST_CUTOFF];
		const double amp = mOut[mRow + SS_MTX_DST_AMPLITUDE];
		if(amp != 0.0) {
			/* XG works in decibels (-100% = -96 dB, +100% = +6 dB);
			 * GS on the amplitude (-100% silence, +100% twice the level). */
			if(is_xg_matrix) volume_excursion_cb -= amp * (amp < 0 ? 960.0 : 60.0);
			else voice_gain *= fmax(0.0, 1.0 + amp);
		}
	}

	/* Vibrato LFO (GS LFO1, XG LFO). The matrix depths play from note on at
	 * full strength; the patch depths wait for their delay and fade in. */
	const double vib_start = v->vib_lfo_start_time;
	const bool matrix_vib = matrix_active && matrix->lfo1_active;
	const bool vib_started = time_now >= vib_start;
	if(vib_started || matrix_vib) {
		const int vib_pitch = v->modulated_generators[SS_GEN_VIB_LFO_TO_PITCH];
		const int vib_vol = v->modulated_generators[SS_GEN_VIB_LFO_TO_VOLUME];
		const int vib_filter_depth = v->modulated_generators[SS_GEN_VIB_LFO_TO_FILTER_FC];
		const int vib_amplitude_depth = v->modulated_generators[SS_GEN_VIB_LFO_TO_AMPLITUDE];
		if(matrix_vib || vib_pitch || vib_vol || vib_filter_depth || vib_amplitude_depth) {
			double vib_freq = ss_abs_cents_to_hz(v->modulated_generators[SS_GEN_FREQ_VIB_LFO]);
			if(matrix_active) vib_freq += mOut[mRow + SS_MTX_DST_LFO1_RATE];
			if(vib_freq < 0.0) vib_freq = 0.0;
			const int waveform = v->modulated_generators[SS_GEN_VIB_LFO_WAVEFORM];
			double phase = v->vib_lfo_phase;
			double lfo_val;
			if(vib_started) {
				lfo_val = get_lfo_value(phase, waveform);
				phase += (vib_freq * (double)sample_count) / (double)ch->synth->sample_rate;
				if(phase >= 1.0) phase -= 1.0;
				v->vib_lfo_phase = phase;
			} else {
				/* Still in the patch delay: run back from the start phase. */
				double p = phase - vib_freq * (vib_start - time_now);
				p -= floor(p);
				lfo_val = get_lfo_value(p, waveform);
			}
			if(matrix_vib) {
				cents += lfo_val * mOut[mRow + SS_MTX_DST_LFO1_PITCH];
				lowpass_excursion += lfo_val * mOut[mRow + SS_MTX_DST_LFO1_FILTER];
				const double a = mOut[mRow + SS_MTX_DST_LFO1_AMPLITUDE];
				if(is_xg_matrix) volume_excursion_cb += (a * 960.0 * (1.0 - lfo_val)) / 2.0;
				else tremolo += lfo_val * a;
			}
			if(vib_started) {
				/* Fade in (SFe); only the patch depths fade, not the matrix. */
				if(v->vib_lfo_fade > 0.0) {
					const double fade = (time_now - vib_start) / v->vib_lfo_fade;
					if(fade < 1.0) lfo_val *= fade;
				}
				/* The modulation multiplier is folded into vib_pitch by
				 * compute_modulator (mod-wheel modulator). */
				cents += lfo_val * (double)vib_pitch;
				lowpass_excursion += lfo_val * (double)vib_filter_depth;
				volume_excursion_cb += -lfo_val * (double)vib_vol;
				tremolo += lfo_val * ((double)vib_amplitude_depth / 1000.0);
			}
		}
	}

	/* Mod LFO (GS LFO2), same approach. */
	const double mod_start = v->mod_lfo_start_time;
	const bool matrix_mod = matrix_active && matrix->lfo2_active;
	const bool mod_started = time_now >= mod_start;
	if(mod_started || matrix_mod) {
		const int mod_pitch = v->modulated_generators[SS_GEN_MOD_LFO_TO_PITCH];
		const int mod_vol = v->modulated_generators[SS_GEN_MOD_LFO_TO_VOLUME];
		const int mod_filter = v->modulated_generators[SS_GEN_MOD_LFO_TO_FILTER_FC];
		const int mod_amplitude_depth = v->modulated_generators[SS_GEN_MOD_LFO_TO_AMPLITUDE];
		if(matrix_mod || mod_pitch || mod_vol || mod_filter || mod_amplitude_depth) {
			double mod_freq = ss_abs_cents_to_hz(v->modulated_generators[SS_GEN_FREQ_MOD_LFO]);
			if(matrix_active) mod_freq += mOut[mRow + SS_MTX_DST_LFO2_RATE];
			if(mod_freq < 0.0) mod_freq = 0.0;
			const int waveform = v->modulated_generators[SS_GEN_MOD_LFO_WAVEFORM];
			double phase = v->mod_lfo_phase;
			double lfo_val;
			if(mod_started) {
				lfo_val = get_lfo_value(phase, waveform);
				phase += (mod_freq * (double)sample_count) / (double)ch->synth->sample_rate;
				if(phase >= 1.0) phase -= 1.0;
				v->mod_lfo_phase = phase;
			} else {
				double p = phase - mod_freq * (mod_start - time_now);
				p -= floor(p);
				lfo_val = get_lfo_value(p, waveform);
			}
			if(matrix_mod) {
				cents += lfo_val * mOut[mRow + SS_MTX_DST_LFO2_PITCH];
				lowpass_excursion += lfo_val * mOut[mRow + SS_MTX_DST_LFO2_FILTER];
				tremolo += lfo_val * mOut[mRow + SS_MTX_DST_LFO2_AMPLITUDE];
			}
			if(mod_started) {
				/* Fade in (SFe); only the patch depths fade, not the matrix. */
				if(v->mod_lfo_fade > 0.0) {
					const double fade = (time_now - mod_start) / v->mod_lfo_fade;
					if(fade < 1.0) lfo_val *= fade;
				}
				cents += lfo_val * (double)mod_pitch;
				volume_excursion_cb += -lfo_val * (double)mod_vol;
				lowpass_excursion += lfo_val * (double)mod_filter;
				tremolo += lfo_val * ((double)mod_amplitude_depth / 1000.0);
			}
		}
	}

	/* One clamp for all linear amplitude modulation. */
	if(tremolo != 0.0) voice_gain *= fmax(0.0, fmin(2.0, 1.0 + tremolo));
	if(voice_gain < 0.0) voice_gain = 0.0;

	/* The custom NRPN vibrato: a sine owned by the part, not the preset, so it
	 * is read after the preset's own LFOs. A part that uses the GS controller
	 * matrix drives vibrato with the modulation wheel instead, so the wheel
	 * being non-zero suppresses this one. */
	if(ch && ch->synth && ch->synth->system_params.custom_vibrato &&
	   ch->midi_controllers[SS_MIDCON_MODULATION_WHEEL] == 0 &&
	   ch->custom_vibrato.depth > 0) {
		const double vib_start = v->start_time + ch->custom_vibrato.delay;
		if(time_now >= vib_start)
			cents += sin(2.0 * M_PI * ch->custom_vibrato.rate * (time_now - vib_start)) *
			         ch->custom_vibrato.depth;
	}

	/* Mod envelope */
	int mod_env_pitch = v->modulated_generators[SS_GEN_MOD_ENV_TO_PITCH];
	int mod_env_filter = v->modulated_generators[SS_GEN_MOD_ENV_TO_FILTER_FC];
	if(mod_env_pitch || mod_env_filter) {
		const double mod_env = ss_modulation_envelope_get_value(&v->modulation_env, time_now);
		lowpass_excursion += mod_env * (double)mod_env_filter;
		cents += mod_env * (double)mod_env_pitch;
	}

	/* Second modulation envelope (SFe) */
	int mod_env2_pitch = v->modulated_generators[SS_GEN_MOD_ENV2_TO_PITCH];
	int mod_env2_filter = v->modulated_generators[SS_GEN_MOD_ENV2_TO_FILTER_FC];
	if(mod_env2_pitch || mod_env2_filter) {
		const double mod_env2 = ss_modulation_envelope_get_value(&v->mod_env2, time_now);
		lowpass_excursion += mod_env2 * (double)mod_env2_filter;
		cents += mod_env2 * (double)mod_env2_pitch;
	}

	/* ── Playback rate ────────────────────────────────────────────────── */
	const double cents_total = (double)cents + (double)semitones * 100.0;
	const int cents_rounded = (int)cents_total;
	/* Round for testing if equal,
	 * But let's allow sub-microtonal tunings, because why not? :-)
	 */
	if(cents_rounded != v->current_tuning_cents) {
		v->current_tuning_cents = cents_rounded;
		v->current_tuning_calculated = pow(2.0, cents_total / 1200.0);
	}

	/* ── Gain ────────────────────────────────────────────────────────── */
	const double gain_target = ss_centibel_attenuation_to_gain(v->modulated_generators[SS_GEN_INITIAL_ATTENUATION]) *
	                           ss_centibel_attenuation_to_gain(volume_excursion_cb);

	/* ── SYNTHESIS ───────────────────────────────────────────────────── */
	bool owned_buf;
	double *buf;

	if(ch && ch->synth) {
		buf = &ch->synth->mix_buffer[0];
		memset(buf, 0, sizeof(double) * SS_MAX_SOUND_CHUNK);
		owned_buf = false;
	} else {
		buf = (double *)calloc((size_t)sample_count, sizeof(double));
		if(!buf) {
			v->is_active = false;
			return false;
		}
		owned_buf = true;
	}

	/* Looping mode 2 (start-on-release): no oscillator, only envelope */
	if(v->sample.looping_mode == SS_LOOP_START_RELEASE && !v->is_in_release) {
		bool active = ss_volume_envelope_process(&v->volume_env, sample_count,
		                                         gain_target);
		if(!active) v->is_active = false;
		if(owned_buf) free(buf);
		return v->is_active;
	}

	/* Wavetable oscillator */
	v->is_active = ss_wavetable_get_sample(v, buf, sample_count, interp);

	/* Volume envelope */
	/* Get the previous value */
	double gain = v->volume_env.output_gain;
	/* Compute the new value */
	const bool env_active = ss_volume_envelope_process(&v->volume_env, sample_count, gain_target);
	/* No delay/attack: start the first block at the peak, not ramping from silence. */
	if(v->volume_env.starts_at_peak) {
		gain = v->volume_env.output_gain;
		v->volume_env.starts_at_peak = false;
	}
	/* Note, we do not use &&= as it short-circuits!
	 * And we don't do = either as wavetable might've marked it as inactive (end of sample)
	 */
	v->is_active = v->is_active && env_active;

	/* ── Pan, send levels, and the voice-send group ──────────────────── */
	/* Generator pan in the -500..500 range. The channel pan controller (CC#10)
	 * is already integrated into the generator by the default modulators;
	 * ch->current_pan carries the global/channel system + global MIDI pan. */
	double pan;
	if(v->override_pan_active) {
		pan = v->override_pan;
	} else {
		/* Smooth only the generator pan to prevent clicking. */
		v->current_pan += ((double)v->modulated_generators[SS_GEN_PAN] - v->current_pan) * pan_smoothing;
		pan = v->current_pan;
	}

	/* current_gain folds in the global system/MIDI gain and the channel
	 * system gain (see ss_channel_update_internal_params). */
	const double output_gain = ch->current_gain * voice_gain;

	/* Equal-power panning */
	ss_init_pan_table(); /* just in case */
	double pan_combined = pan + ch->current_pan;
	if(pan_combined < (double)MIN_PAN) pan_combined = (double)MIN_PAN;
	if(pan_combined > (double)MAX_PAN) pan_combined = (double)MAX_PAN;
	const int pan_index = (int)(pan_combined - (double)MIN_PAN);

	/* Send levels, keyed with the pan, so the whole group is sent at once.
	 * They are relative to the group sum, which already carries output_gain. */
	double send_reverb = 0;
	double send_chorus = 0;
	double send_variation = 0;
	/* A part routed through an insertion effect (GS EFX or an XG insertion
	 * unit) feeds that unit in the processor instead, so it takes no system
	 * sends here; disabling effects drops every send for the block. */
	const bool sends_enabled =
		(!ch->synth || (ch->synth->system_params.effects_enabled &&
		                !(ch->midi_params.efx_assign && ch->synth->insertion_active) &&
		                !ch->midi_params.xg_insertion_assigned));
	if(sends_enabled) {
		/* All three sends come out of the modulator matrix (the CC91/93/94
		 * default modulators, plus any preset or zone modulator), scaled by the
		 * per-voice send gain, so a zone can send without a CC ever arriving. */
		const double rev = (double)v->modulated_generators[SS_GEN_REVERB_EFFECTS_SEND] *
		                   v->reverb_send;
		const double cho = (double)v->modulated_generators[SS_GEN_CHORUS_EFFECTS_SEND] *
		                   v->chorus_send;
		const bool is_xg = ch->synth && ch->synth->midi_params.system == SS_SYSTEM_XG;
		if(rev > 0)
			send_reverb = (ch->synth ? ch->synth->system_params.reverb_gain : 1.0) *
			              (rev / 1000.0);
		if(cho > 0)
			send_chorus = (ch->synth ? ch->synth->system_params.chorus_gain : 1.0) *
			              (cho / 1000.0);
		/* When XG's variation block is inside an insertion unit its send belongs
		 * to that unit, taken in the processor. */
		if(!is_xg || !ch->synth->xg_variation_insertion) {
			const double var = (double)v->modulated_generators[SS_GEN_VARIATION_EFFECTS_SEND] *
			                   v->delay_send;
			if(var > 0) {
				send_variation = (var / 1000.0) *
				                 (is_xg ? (ch->synth ? ch->synth->system_params.xg_variation_gain : 1.0)
				                        : (ch->synth ? ch->synth->system_params.delay_gain : 1.0));
				/* A zone's own variation send arms the GS delay without CC94. */
				if(!is_xg && ch->synth) ch->synth->delay_active = true;
			}
		}
	}

	/* Upstream sums the voices that share the pan and the send levels into one
	 * mono buffer and mixes that sum, rather than panning every voice into the
	 * output on its own. */
	SS_VoiceSendGroup solo_group;
	SS_VoiceSendGroup *group;
	if(ch->synth) {
		group = ss_find_voice_group(ch->synth, pan_index, send_reverb, send_chorus,
		                            send_variation);
	} else {
		memset(&solo_group, 0, sizeof(solo_group));
		solo_group.pan_index = pan_index;
		solo_group.reverb = send_reverb;
		solo_group.chorus = send_chorus;
		solo_group.variation = send_variation;
		group = &solo_group;
	}

	/* The output gain rides the ramp, so the group needs no scaling at mix time. */
	gain *= output_gain;
	const double gain_inc =
		(v->volume_env.output_gain * output_gain - gain) / (double)sample_count;
	ss_lowpass_filter_apply(&v->filter, v->modulated_generators, buf, group->samples,
	                        sample_count, lowpass_excursion, filter_smoothing, gain,
	                        gain_inc);

	/* A voice that found no group of its own is mixed straight away. */
	if(!ch->synth || group == &ch->synth->shared_voice_group)
		ss_mix_voice_group(ch, group, out_left, out_right, reverb, chorus, delay,
		                   sample_count);

	if(owned_buf) free(buf);
	return v->is_active;
}

/* ── Render channel ──────────────────────────────────────────────────────── */

void ss_channel_render(SS_MIDIChannel *ch,
                       double time_now,
                       double *reverb,
                       double *chorus,
                       double *delay,
                       uint32_t sample_count) {
	/* The channel mix bus is cleared for every rendered block, like upstream's
	 * pre-render clear.  Muted channels still get cleared so that deferred
	 * insertion processing and mixdown see silence rather than stale audio. */
	memset(ch->output_left, 0, sizeof(double) * sample_count);
	memset(ch->output_right, 0, sizeof(double) * sample_count);
	if(ch->system_params.is_muted) return;
	SS_Processor *proc = ch->synth;

	/* Per-channel interpolation override falls back to the global setting. */
	SS_InterpolationType interp = SS_INTERP_LINEAR;
	if(ch->system_params.interpolation_type != SS_PARAM_UNSET)
		interp = (SS_InterpolationType)ch->system_params.interpolation_type;
	else if(proc)
		interp = proc->system_params.interpolation_type;
	double vol_smoothing = proc ? proc->volume_envelope_smoothing_factor : 0.01;
	double filter_smoothing = proc ? proc->filter_smoothing_factor : 0.1;
	double pan_smoothing = proc ? proc->pan_smoothing_factor : 0.1;

	for(size_t i = 0; i < ch->voice_count; i++) {
		SS_Voice *v = ch->voices[i];
		if(!v->is_active) continue;

		ss_voice_render(v, ch, time_now,
		                ch->output_left, ch->output_right,
		                reverb,
		                chorus,
		                delay,
		                (int)sample_count, interp,
		                vol_smoothing, filter_smoothing, pan_smoothing);
	}
	/* Every group this channel filled gets panned and sent once, here, rather
	 * than once per voice. */
	if(proc) {
		for(int i = 0; i < proc->voice_group_count; i++)
			ss_mix_voice_group(ch, &proc->voice_groups[i], ch->output_left, ch->output_right,
			                   reverb, chorus, delay, (int)sample_count);
		proc->voice_group_count = 0;
	}

	size_t voice_count = ch->voice_count;
	ss_channel_remove_finished_voices(ch);
	if(proc) proc->voice_count -= (proc->voice_count >= (int)ch->voice_count) ? (int)(voice_count - ch->voice_count) : 0;
}
