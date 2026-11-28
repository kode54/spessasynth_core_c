/*
 * dynamics_effect.c
 * Port of upstream
 * effects/gs/implementation/dsp/effects/dynamics_effect.ts.
 */
#include "dynamics_effect.h"

#include "../glue.h"

const double SS_EFX_POST_GAINS[SS_EFX_POST_GAIN_COUNT] = {
	1.0, 2.0, 4.0, (2.0 * 127.0) / 32.0
};

static int dy_controlled(const SS_DynamicsFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void dy_update(SS_DynamicsFX *e) {
	const uint8_t *p = e->parameters;
	ss_efx_shelf_eq_set_low(&e->shelves, SS_EFX_SHELF_LOW_200, ss_efx_shelf_gain(p[16]));
	ss_efx_shelf_eq_set_high(&e->shelves, SS_EFX_SHELF_HIGH_4K, ss_efx_shelf_gain(p[17]));
	/* The post gain is the type's index into the table, times the type's fixed
	 * gain in front of it. */
	ss_efx_dynamics_set_post_gain((SS_EFXDynamics *)e->dynamics,
	                              SS_EFX_POST_GAINS[e->dyn_update(e->dynamics, p)] * e->preGain);
	/* The EQ input has one more 127/128 than the output stage. */
	ss_efx_mono_pan_set(&e->pan, dy_controlled(e, 0, 18),
	                    (ss_efx_level_gain(dy_controlled(e, 1, 19)) * SS_EFX_STAGE_OUTPUT * 127.0) / 128.0);
}

static void dy_clear(SS_DynamicsFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	e->dyn_clear(e->dynamics);
	ss_efx_shelf_eq_clear(&e->shelves);
	ss_efx_mono_pan_clear(&e->pan);
}

static void dy_process(SS_InsertionProcessor *self,
                       const float *iL, const float *iR,
                       float *oL, float *oR,
                       float *oRev, float *oCho, float *oDel,
                       int start, int n) {
	SS_DynamicsFX *e = (SS_DynamicsFX *)self;
	double (*const dyn_process)(void *, double) = e->dyn_process;
	void *const dyn = e->dynamics;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		/* A saturating stage: the input runs at half scale. */
		const double x = ss_efx_mono_mix_process(&e->mix,
		                 ss_efx_saturate_at(iL[i], SS_EFX_SATURATED_INPUT),
		                 ss_efx_saturate_at(iR[i], SS_EFX_SATURATED_INPUT));
		ss_efx_mono_pan_process(&e->pan,
		                 ss_efx_shelf_eq_process(&e->shelves,
		                 dyn_process(dyn, x * SS_EFX_MONO_INPUT)));
		const double ol = ss_efx_saturate_at(e->pan.left, SS_EFX_SATURATED_OUTPUT);
		const double or = ss_efx_saturate_at(e->pan.right, SS_EFX_SATURATED_OUTPUT);
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		/* The sends take the processed output (after the saturation), mono. */
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void dy_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_DynamicsFX *e = (SS_DynamicsFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	/* Like the hardware, a value above the type's limit is ignored. */
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	dy_update(e);
}

static void dy_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_DynamicsFX *e = (SS_DynamicsFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	dy_update(e);
}

static void dy_reset(SS_InsertionProcessor *self) {
	SS_DynamicsFX *e = (SS_DynamicsFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	dy_clear(e);
	dy_update(e);
}

void ss_efx_dynamics_effect_init(SS_DynamicsFX *e, uint32_t type, uint32_t sample_rate,
                                 const uint8_t *defaults, double preGain) {
	e->base.type = type;
	e->base.process = dy_process;
	e->base.set_parameter = dy_set_param;
	e->base.set_control = dy_set_control;
	e->base.reset = dy_reset;
	e->base.free = ss_efx_dynamics_effect_free;
	e->defaults = defaults;
	e->preGain = preGain;
	for(int i = 0; i < 20; i++) e->param_max[i] = 127;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_efx_shelf_eq_init(&e->shelves, sr);
	ss_efx_mono_pan_init(&e->pan, sr);
}

void ss_efx_dynamics_effect_free(SS_InsertionProcessor *self) {
	SS_DynamicsFX *e = (SS_DynamicsFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_efx_mono_pan_free(&e->pan);
	if(e->dyn_free) e->dyn_free(e->dynamics);
	free(e);
}
