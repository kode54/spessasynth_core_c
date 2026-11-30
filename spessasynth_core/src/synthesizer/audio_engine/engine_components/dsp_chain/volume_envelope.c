/**
 * volume_envelope.c
 * SoundFont2 volume envelope.  Direct port of volume_envelope.ts.
 *
 * States:
 *   0 delay  1 attack  2 hold  3 decay  4 sustain
 * Release is a separate path triggered by voice.is_in_release.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/synth.h>
#else
#include "spessasynth/synthesizer/synth.h"
#endif

/* Forward declarations of unit converter functions */
extern double ss_timecents_to_seconds(int tc);
extern double ss_raw_timecents_to_seconds(int tc);
extern double ss_centibel_attenuation_to_gain(double db);

#define CB_SILENCE 960.0
#define PERCEIVED_CB_SILENCE 900.0

#define DB_SILENCE 100.0
#define PERCEIVED_DB_SILENCE 90.0
#define PERCEIVED_GAIN_SILENCE 0.000015
#define VOLUME_ENVELOPE_SMOOTHING_FACTOR 0.01

/* Gain smoothing for rapid volume changes. Must be run EVERY SAMPLE */

#define GAIN_SMOOTHING_FACTOR 0.01

/* ── Helpers ─────────────────────────────────────────────────────────────── */

static inline uint64_t timecents_to_samples(int tc, uint32_t sample_rate) {
	double secs = ss_timecents_to_seconds(tc);
	if(secs < 0.0) secs = 0.0;
	return (uint64_t)(secs * (double)sample_rate);
}

/* Upstream rawTimecentsToSamples: no -12000 floor; used where the SFe spec
 * applies key scaling to the unclamped time (decay, decay2, hold excursion). */
static inline uint64_t raw_timecents_to_samples(int tc, uint32_t sample_rate) {
	double secs = ss_raw_timecents_to_seconds(tc);
	if(secs < 0.0) secs = 0.0;
	return (uint64_t)(secs * (double)sample_rate);
}

/* ── ss_volume_envelope_init ─────────────────────────────────────────────── */

void ss_volume_envelope_init(SS_VolumeEnvelope *env,
                             uint32_t sample_rate, uint32_t buffer_size) {
	/* Constructor parameters */
	memset(env, 0, sizeof(*env));
	env->sample_rate = sample_rate;
	env->update_interval = buffer_size;
}

/* ── ss_volume_envelope_recalculate ──────────────────────────────────────── */

void ss_volume_envelope_recalculate(SS_Voice *v,
                                    SS_VolumeEnvelope *env,
                                    const int16_t *mod_gens,
                                    int target_key,
                                    bool is_in_release,
                                    double release_start_time,
                                    double start_time) {
	(void)start_time;
	(void)release_start_time;

	env->entered_release = false;

	/* Start at silence */
	env->output_gain = 0;

	/* Sustain */
	int sustain_raw = mod_gens[SS_GEN_SUSTAIN_VOL_ENV];
	if(sustain_raw > CB_SILENCE) sustain_raw = (int)CB_SILENCE;
	env->sustain_cb = (double)sustain_raw;

	/* SFe second decay target: sustain plus sustain2VolEnv, clamped. The
	 * silent-sustain test keys off this level, not the first sustain. */
	double sustain2 = env->sustain_cb + (double)mod_gens[SS_GEN_SUSTAIN2_VOL_ENV];
	if(sustain2 < 0.0) sustain2 = 0.0;
	if(sustain2 > CB_SILENCE) sustain2 = CB_SILENCE;
	env->sustain2_cb = sustain2;
	env->can_end_on_silent_sustain = sustain2 >= PERCEIVED_CB_SILENCE;

	/* Attack duration */
	env->attack_duration = timecents_to_samples(mod_gens[SS_GEN_ATTACK_VOL_ENV], env->sample_rate);

	/* Decay: sf spec page 35: the time is for change from attenuation to -100dB,
	 * Therefore, we need to calculate the real time
	 * (changing from attenuation to sustain instead of -100dB)
	 */
	int key_num_addition = (60 - v->target_key) *
	                       mod_gens[SS_GEN_KEYNUM_TO_VOL_ENV_DECAY];
	const double fraction = env->sustain_cb / CB_SILENCE;
	env->decay_duration = (uint64_t)(raw_timecents_to_samples(mod_gens[SS_GEN_DECAY_VOL_ENV] + key_num_addition, env->sample_rate) * fraction);

	/* Calculate absolute end times for the values */
	env->delay_end = timecents_to_samples(mod_gens[SS_GEN_DELAY_VOL_ENV], env->sample_rate);
	env->attack_end = env->attack_duration + env->delay_end;

	/* Make sure to take keyNumToVolEnvHold into account! -32768 is no hold,
	 * the key excursion included; otherwise the hold clamps at -12000 before
	 * the excursion (SFe 4.0, section 7.1). */
	const int hold = mod_gens[SS_GEN_HOLD_VOL_ENV];
	const int hold_excursion = (60 - v->target_key) * mod_gens[SS_GEN_KEYNUM_TO_VOL_ENV_HOLD];
	env->hold_end = (hold <= -32768 ? 0
	                  : raw_timecents_to_samples((hold < -12000 ? -12000 : hold) + hold_excursion,
	                                             env->sample_rate))
	                + env->attack_end;

	env->decay_end = env->decay_duration + env->hold_end;

	/* Decay 2 (SFe): same rate convention and key scaling as decay, ramping
	 * from sustain to sustain2. Zero length when there is no second decay. */
	const double decay2_fraction = fabs(env->sustain2_cb - env->sustain_cb) / CB_SILENCE;
	env->decay2_duration = (uint64_t)(raw_timecents_to_samples(mod_gens[SS_GEN_DECAY2_VOL_ENV] + key_num_addition, env->sample_rate) * decay2_fraction);
	env->decay2_end = env->decay2_duration + env->decay_end;

	/* If the voice has no attack or delay time, set current db to peak */
	if(env->attack_end <= env->update_interval) {
		/* This.attenuationCb = this.attenuationTarget; */
		env->state = SS_VOLENV_HOLD;
	}
	/* No delay and no attack: the first block starts at the peak instead of
	 * ramping up from silence (upstream volEnv.startsAtPeak). */
	env->starts_at_peak = (env->attack_end == 0);
}

/* ── ss_volume_envelope_start_release ───────────────────────────────────── */

void ss_volume_envelope_start_release(SS_Voice *v,
                                      SS_VolumeEnvelope *env,
                                      const int16_t *mod_gens,
                                      int target_key,
                                      double release_start_time,
                                      double start_time) {
	env->release_start_time_samples = env->sample_time;

	double timecents = v->override_release_vol_env ? (double)v->override_release_vol_env : (double)mod_gens[SS_GEN_RELEASE_VOL_ENV];
	if(timecents < -7200.0) timecents = -7200.0;

	env->release_duration = timecents_to_samples((int)timecents, env->sample_rate);

	if(env->entered_release) {
		/* The envelope is already in release, but we request an update
		 * This can happen with exclusiveClass for example
		 * Don't compute the releaseStartCb as it's tracked in attenuationCb
		 */
		env->release_start_cb = env->attenuation_cb;
	} else {
		/* The envelope now enters the release phase from the current gain
		 * Compute the current gain level in decibel attenuation
		 */

		double sustain_cb = env->sustain_cb;
		if(sustain_cb < 0.0)
			sustain_cb = 0.0;
		else if(sustain_cb > CB_SILENCE)
			sustain_cb = CB_SILENCE;
		const double fraction = sustain_cb / CB_SILENCE;

		/* Decay: sf spec page 35: the time is for change from attenuation to -100dB,
		 * Therefore, we need to calculate the real time
		 * (changing from attenuation to sustain instead of -100dB)
		 */
		const int key_num_addition = (60 - v->target_key) * mod_gens[SS_GEN_KEYNUM_TO_VOL_ENV_DECAY];

		env->decay_duration = (uint64_t)(raw_timecents_to_samples(mod_gens[SS_GEN_DECAY_VOL_ENV] + key_num_addition, env->sample_rate) * fraction);

		double release_start_cb = CB_SILENCE;
		switch(env->state) {
			case SS_VOLENV_DELAY:
				/* Delay phase: no sound is produced */
				release_start_cb = CB_SILENCE;
				break;

			case SS_VOLENV_ATTACK: {
				/* Attack phase: get linear gain of the attack phase when release started
				 * And turn it into db as we're ramping the db up linearly
				 * (to make volume go down exponentially)
				 * Attack is linear (in gain) so we need to do get db from that
				 */
				const double elapsed =
				1.0 -
				(double)(env->attack_end - env->release_start_time_samples) /
				(double)env->attack_duration;
				/* Calculate the gain that the attack would have, so
				 * Turn that into cB
				 */
				release_start_cb = 200.0 * log10(elapsed) * -1.0;
				break;
			}

			case SS_VOLENV_HOLD:
				release_start_cb = 0;
				break;

			case SS_VOLENV_DECAY:
				release_start_cb = (1.0 - ((double)(env->decay_end - env->release_start_time_samples) / (double)env->decay_duration)) * sustain_cb;
				break;

			case SS_VOLENV_DECAY2:
				release_start_cb = (1.0 - ((double)(env->decay2_end - env->release_start_time_samples) / (double)env->decay2_duration)) * (env->sustain2_cb - sustain_cb) + sustain_cb;
				break;

			case SS_VOLENV_SUSTAIN:
				release_start_cb = env->sustain2_cb;
				break;
		}
		if(release_start_cb < 0.0)
			release_start_cb = 0;
		else if(release_start_cb > CB_SILENCE)
			release_start_cb = CB_SILENCE;
		env->release_start_cb = release_start_cb;
		env->attenuation_cb = release_start_cb;
	}

	env->entered_release = true;

	/* Release: sf spec page 35: the time is for change from attenuation to -100dB,
	 * Therefore, we need to calculate the real time
	 * (changing from release start to -100dB instead of from peak to -100dB)
	 */
	const double release_fraction = (CB_SILENCE - env->release_start_cb) / CB_SILENCE;
	env->release_duration = (uint64_t)((double)env->release_duration * release_fraction);
	/* Voice may be off instantly
	 * Testcase: mono mode
	 */
	if(env->release_start_cb >= PERCEIVED_CB_SILENCE) {
		v->is_active = false;
	}
}

/* ── ss_volume_envelope_process ─────────────────────────────────────────── */

bool ss_volume_envelope_process(SS_VolumeEnvelope *env,
                                int sample_count, double gain_target) {
	const uint64_t release_start_time_samples = env->release_start_time_samples;
	const double release_start_cb = env->release_start_cb;
	const uint64_t release_duration = env->release_duration;
	const uint64_t delay_end = env->delay_end;
	const uint64_t attack_end = env->attack_end;
	const uint64_t attack_duration = env->attack_duration;
	const uint64_t hold_end = env->hold_end;
	const uint64_t decay_end = env->decay_end;
	const uint64_t decay_duration = env->decay_duration;
	const uint64_t decay2_end = env->decay2_end;
	const uint64_t decay2_duration = env->decay2_duration;
	const double sustain_cb = env->sustain_cb;
	const double sustain2_cb = env->sustain2_cb;

	// Advance time by the entire block to calculate the last sample's gain
	const uint64_t sample_time = (env->sample_time += sample_count);

	if(env->entered_release) {
		/* How much time has passed since release was started? */
		const uint64_t elapsed_release = sample_time - release_start_time_samples;
		const double cb_difference = CB_SILENCE - release_start_cb;

		/* Linearly ramp down decibels */
		env->attenuation_cb = ((double)elapsed_release / (double)release_duration) * cb_difference + release_start_cb;
		env->output_gain = ss_centibel_attenuation_to_gain(env->attenuation_cb) * gain_target;
		return env->attenuation_cb < PERCEIVED_CB_SILENCE;
	}

	for(;;) {
		switch(env->state) {
			case SS_VOLENV_DELAY: {
				/* Delay phase: no sound is produced */
				if(sample_time < delay_end) {
					/* Silence */
					env->attenuation_cb = CB_SILENCE;
					env->output_gain = 0.0;
					return true;
				}
				env->state++;
				break;
			}

			case SS_VOLENV_ATTACK: {
				/* Attack phase: ramp from 0 to attenuation */
				if(sample_time < attack_end) {
					/* Set current attenuation to peak as its invalid during this phase */
					env->attenuation_cb = 0.0;
					/* Special case: linear gain ramp instead of linear db ramp */
					const double linear_gain = 1.0 - (double)(attack_end - sample_time) / (double)attack_duration;
					env->output_gain = linear_gain * gain_target;
					return true;
				}
				env->state++;
				break;
			}

			case SS_VOLENV_HOLD: {
				/* Hold/peak phase: stay at max volume */
				if(sample_time < hold_end) {
					/* Peak, no attenuation */
					env->attenuation_cb = 0.0;
					env->output_gain = gain_target;
					return true;
				}
				env->state++;
				break;
			}
			case SS_VOLENV_DECAY: {
				if(sample_time < decay_end) {
					/* Linear centibel ramp down to sustain */
					env->attenuation_cb = (1.0 - (double)(decay_end - sample_time) / (double)decay_duration) * sustain_cb;
					env->output_gain = gain_target * ss_centibel_attenuation_to_gain(env->attenuation_cb);
					return true;
				}
				env->state++;
				break;
			}

			case SS_VOLENV_DECAY2: {
				if(sample_time < decay2_end) {
					/* Linear centibel ramp from sustain to sustain2 */
					env->attenuation_cb = (1.0 - (double)(decay2_end - sample_time) / (double)decay2_duration) * (sustain2_cb - sustain_cb) + sustain_cb;
					env->output_gain = gain_target * ss_centibel_attenuation_to_gain(env->attenuation_cb);
					return true;
				}
				env->state++;
				break;
			}

			case SS_VOLENV_SUSTAIN: {
				if(env->can_end_on_silent_sustain && sustain2_cb >= PERCEIVED_CB_SILENCE) {
					/* Make sure to fill with silence */
					/* https://github.com/spessasus/spessasynth_core/issues/57 */
					env->attenuation_cb = 0.0;
					env->output_gain = 0.0;
					return false;
				}

				/* Sustain phase: stay at sustain2 */
				env->attenuation_cb = sustain2_cb;
				env->output_gain = gain_target * ss_centibel_attenuation_to_gain(sustain2_cb);
				return true;
			}
		}
	}
}
