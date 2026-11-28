/**
 * step_flanger.c
 * Step Flanger (0x0124) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/step_flanger.ts: St. Flanger without
 * the tone filter, whose LFO phase is held in steps (twice per cycle of the
 * step rate) and smoothed. Parameters: 1 pre delay, 2 rate (Rate1 column),
 * 3 depth, 4 feedback, 5 phase, 6 step rate (Rate1 column), 16 balance,
 * 17 low gain, 18 high gain, 20 level. EFX control source 1 modulates the
 * feedback, source 2 the step rate.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "stereo_modulated_delay.h"

static const uint8_t STEP_DEFAULTS[20] = {
	0x0a, 0x05, 0x5f, 0x4f, 0x5a, 0x36, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x00, 0x60
};

static void sf_update(SS_StereoModDelayFX *self) {
	const uint8_t *p = self->parameters;
	ss_gs_lfo_set_rate(&self->lfo, ss_efx_rate1(p[1]));
	self->step_increment =
		(2 * ss_efx_rate1(ss_efx_stereo_mod_delay_controlled(self, 1, 5))) / self->sample_rate;
	const double feedback = ss_efx_feedback_gain(ss_efx_stereo_mod_delay_controlled(self, 0, 3));
	SS_GSModulatedDelay *const delays[2] = { &self->delay_l, &self->delay_r };
	for(int i = 0; i < 2; i++) {
		SS_GSModulatedDelay *d = delays[i];
		ss_gs_mod_delay_set_pre_delay(d, 0, ss_efx_pre_delay(p[0]));
		ss_gs_mod_delay_set_depth(d, 0, ss_efx_modulation_depth(p[2]));
		ss_gs_mod_delay_set_feedback(d, feedback);
	}
	ss_gs_mod_delay_set_phase(&self->delay_r, 0, ss_efx_chorus_phase(p[4]));
	ss_efx_stereo_mod_delay_set_output(self, p[15], p[16], p[17], p[19]);
}

SS_InsertionProcessor *ss_insertion_step_flanger_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_StereoModDelayFX *e = (SS_StereoModDelayFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	if(!ss_efx_stereo_mod_delay_init(e, type, sample_rate, STEP_DEFAULTS, sf_update, 1)) {
		free(e);
		return NULL;
	}
	e->stepped = true;
	ss_gs_mod_delay_set_curve(&e->delay_l, true);
	ss_gs_mod_delay_set_curve(&e->delay_r, true);
	ss_gs_mod_delay_set_step_smoothing(&e->delay_l, true);
	ss_gs_mod_delay_set_step_smoothing(&e->delay_r, true);
	e->base.reset(&e->base);
	return &e->base;
}
