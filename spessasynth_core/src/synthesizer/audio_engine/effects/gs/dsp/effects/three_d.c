/*
 * three_d.c
 * The shared stage of 3D Auto and 3D Manual.  Port of upstream
 * effects/gs/implementation/dsp/effects/three_d.ts.
 */
#include "three_d.h"
#include "../glue.h"

static void td_clear(SS_ThreeDFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_gs_positioner_3d_clear(&e->positioner);
	ss_gs_output_mode_3d_clear(&e->output);
	ss_efx_lag_clear(&e->lag);
}

static void td_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_ThreeDFX *e = (SS_ThreeDFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		ss_gs_positioner_3d_process(&e->positioner,
			ss_efx_mono_mix_process(&e->mix, iL[i], iR[i]));
		ss_gs_output_mode_3d_process(&e->output, e->positioner.left, e->positioner.right);
		const double ol = e->output.left * e->gain;
		const double or = ss_efx_lag_process(&e->lag, e->output.right * e->gain);
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double send = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + send * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + send * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + send * del);
	}
}

static void td_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_ThreeDFX *e = (SS_ThreeDFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	e->update(e);
}

static void td_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_ThreeDFX *e = (SS_ThreeDFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	e->update(e);
}

static void td_reset(SS_InsertionProcessor *self) {
	SS_ThreeDFX *e = (SS_ThreeDFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	td_clear(e);
	e->resetting = true;
	e->update(e);
	e->resetting = false;
	/* The output mode settles at its position at once (a reset). */
	ss_gs_output_mode_3d_settle(&e->output);
}

static void td_free(SS_InsertionProcessor *self) {
	SS_ThreeDFX *e = (SS_ThreeDFX *)self;
	ss_gs_positioner_3d_free(&e->positioner);
	ss_gs_output_mode_3d_free(&e->output);
	ss_efx_mono_mix_free(&e->mix);
	ss_efx_lag_free(&e->lag);
	free(e);
}

bool ss_three_d_init(SS_ThreeDFX *e, uint32_t type, uint32_t sample_rate,
		     const uint8_t *defaults, void (*update)(SS_ThreeDFX *)) {
	e->base.type = type;
	e->base.process = td_process;
	e->base.set_parameter = td_set_param;
	e->base.set_control = td_set_control;
	e->base.reset = td_reset;
	e->base.free = td_free;
	e->sample_rate = (double)sample_rate;
	e->defaults = defaults;
	e->update = update;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	/* The output is a two-way switch. */
	e->param_max[14] = 1;
	ss_efx_mono_mix_init(&e->mix, e->sample_rate);
	ss_gs_positioner_3d_init(&e->positioner, e->sample_rate);
	ss_gs_output_mode_3d_init(&e->output, e->sample_rate, 12, true);
	ss_efx_lag_init(&e->lag, e->sample_rate, 1);
	return true;
}

int ss_three_d_controlled(const SS_ThreeDFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}
