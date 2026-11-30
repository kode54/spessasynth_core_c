/**
 * modulation_envelope.c
 * SoundFont2 modulation envelope.  Direct port of modulation_envelope.ts.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/synth.h>
#else
#include "spessasynth/synthesizer/synth.h"
#endif

extern double ss_timecents_to_seconds(int tc);
extern double ss_convex_attack(int index_0_to_999);

const SS_ModulationEnvelopeGens SS_MOD_ENV_GENERATORS = {
	SS_GEN_DELAY_MOD_ENV, SS_GEN_ATTACK_MOD_ENV, SS_GEN_HOLD_MOD_ENV,
	SS_GEN_DECAY_MOD_ENV, SS_GEN_SUSTAIN_MOD_ENV, SS_GEN_RELEASE_MOD_ENV,
	SS_GEN_KEYNUM_TO_MOD_ENV_HOLD, SS_GEN_KEYNUM_TO_MOD_ENV_DECAY
};

const SS_ModulationEnvelopeGens SS_MOD_ENV_2_GENERATORS = {
	SS_GEN_DELAY_MOD_ENV2, SS_GEN_ATTACK_MOD_ENV2, SS_GEN_HOLD_MOD_ENV2,
	SS_GEN_DECAY_MOD_ENV2, SS_GEN_SUSTAIN_MOD_ENV2, SS_GEN_RELEASE_MOD_ENV2,
	SS_GEN_KEYNUM_TO_MOD_ENV2_HOLD, SS_GEN_KEYNUM_TO_MOD_ENV2_DECAY
};

double ss_modulation_envelope_get_value(const SS_ModulationEnvelope *env,
                                        double current_time);
void ss_modulation_envelope_start_release(SS_ModulationEnvelope *env,
                                          const SS_ModulationEnvelopeGens *gens,
                                          const int16_t *mod_gens,
                                          int midi_note,
                                          double release_start_time,
                                          double start_time);

static double tc2Sec(double timecents) {
	/* At such low values, buffer size of 128 may cause clicks in the lowpass filter
	 * -10114 is the lowest for it to fit at least twice in 128 samples@44.1kHz
	 * Testcase: MS_Basic-v0.2.1.sf2 Bass & Lead
	 * Upstream uses the raw conversion here: the -12000 floor of timecentsToSeconds
	 * does not apply, only the key-clamped hold excursion below re-introduces it.
	 */
	if(timecents <= -10114.0) return 0.0;
	extern double ss_raw_timecents_to_seconds(int tc);
	return ss_raw_timecents_to_seconds((int)timecents);
}

void ss_modulation_envelope_recalculate(SS_ModulationEnvelope *env,
                                        const SS_ModulationEnvelopeGens *gens,
                                        const int16_t *mod_gens,
                                        int midi_note,
                                        bool is_in_release,
                                        double release_start_time,
                                        double start_time) {
	env->entered_release = false;

	env->sustain_level = 1.0f - (float)mod_gens[gens->sustain] / 1000.0f;
	if(env->sustain_level < 0.0f) env->sustain_level = 0.0f;
	if(env->sustain_level > 1.0f) env->sustain_level = 1.0f;

	env->attack_duration = tc2Sec(mod_gens[gens->attack]);

	int decay_key_exc = (60 - midi_note) * mod_gens[gens->key_num_to_decay];
	double decay_time = tc2Sec((double)(mod_gens[gens->decay] + decay_key_exc));
	env->decay_duration = decay_time * (1.0f - env->sustain_level);

	/* -32768 is no hold, the key excursion included. Otherwise the hold is
	 * clamped at -12000 before the excursion (like the volume envelope). */
	const int hold = mod_gens[gens->hold];
	int hold_key_exc = (60 - midi_note) * mod_gens[gens->key_num_to_hold];
	env->hold_duration = (hold <= -32768) ? 0.0
	                     : tc2Sec((double)((hold < -12000 ? -12000 : hold) + hold_key_exc));

	int rel_tc = mod_gens[gens->release];
	if(rel_tc < -7200) rel_tc = -7200;
	const double rel_time = tc2Sec((double)rel_tc);
	env->release_duration = rel_time * env->release_start_level;

	env->delay_end = start_time + tc2Sec(mod_gens[gens->delay]);
	env->attack_end = env->delay_end + env->attack_duration;
	env->hold_end = env->attack_end + env->hold_duration;
	env->decay_end = env->hold_end + env->decay_duration;

	if(is_in_release) {
		ss_modulation_envelope_start_release(env, gens, mod_gens, midi_note, release_start_time, start_time);
	}
}

void ss_modulation_envelope_start_release(SS_ModulationEnvelope *env,
                                          const SS_ModulationEnvelopeGens *gens,
                                          const int16_t *mod_gens,
                                          int midi_note,
                                          double release_start_time,
                                          double start_time) {
	env->release_start_level = env->current_value;
	env->release_start_time = release_start_time;
	env->entered_release = true;

	/* Min is set to -7200 to prevent lowpass clicks */
	double releasecents = mod_gens[gens->release];
	if(releasecents < -7200.0) releasecents = -7200.0;
	const double release_time = tc2Sec(releasecents);

	/* Release time is from the full level to 0%
	 * To get the actual time, multiply by the release start level
	 */
	env->release_duration = release_time * env->release_start_level;
}

double ss_modulation_envelope_get_value(const SS_ModulationEnvelope *env,
                                        double current_time) {
	SS_ModulationEnvelope *e = (SS_ModulationEnvelope *)env; /* cast away const for currentValue */

	if(e->entered_release) {
		/* If the voice is still in the delay phase,
		 * Start level will be 0 that will result in divide by zero
		 */
		if(e->release_start_level == 0) {
			return 0;
		}
		double value = ((1.0 - (current_time - e->release_start_time) / e->release_duration) * e->release_start_level);
		if(value < 0.0) value = 0.0;
		return value;
	}

	if(current_time < e->delay_end) {
		e->current_value = 0;
	} else if(current_time < e->attack_end) {
		/* Modulation envelope uses convex curve for attack */
		int idx = (int)((1.0 - (e->attack_end - current_time) / e->attack_duration) * 1000.0);
		if(idx < 0)
			idx = 0;
		else if(idx > 999)
			idx = 999;
		e->current_value = ss_convex_attack(idx);
	} else if(current_time < e->hold_end) {
		/* Hold: stay at 1 */
		e->current_value = 1.0;
	} else if(current_time < e->decay_end) {
		/* Decay: linear ramp from 1 to sustain level */
		e->current_value = ((1.0 - (e->decay_end - current_time) / e->decay_duration) * (e->sustain_level - 1.0) + 1.0);
	} else {
		/* Sustain: stay at sustain level */
		e->current_value = e->sustain_level;
	}
	return e->current_value;
}
