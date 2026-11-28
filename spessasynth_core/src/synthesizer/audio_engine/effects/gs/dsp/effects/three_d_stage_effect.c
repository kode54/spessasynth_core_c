/*
 * three_d_stage_effect.c
 * The shared stage of 3D Chorus and 3D Delay.  Port of upstream
 * effects/gs/implementation/dsp/effects/three_d_stage_effect.ts: the mono
 * input, two 3D stages (each placing its two sources at left and right 90
 * degrees and switching the speaker network), and the balance plus 2-band EQ
 * on the way out.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "three_d_stage_effect.h"

int ss_three_d_stage_controlled(const SS_ThreeDStageFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

void ss_three_d_stage_apply(SS_ThreeDStageFX *e) {
	const uint8_t *p = e->parameters;
	ss_gs_crosstalk_3d_set_phones(&e->stage_l, p[14] == 1);
	ss_gs_crosstalk_3d_set_phones(&e->stage_r, p[14] == 1);
	ss_gs_stereo_output_set(&e->output, ss_three_d_stage_controlled(e, 1, 15), p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

void ss_three_d_stage_clear(SS_ThreeDStageFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_gs_crosstalk_3d_clear(&e->stage_l);
	ss_gs_crosstalk_3d_clear(&e->stage_r);
	ss_gs_stereo_output_clear(&e->output);
}

static void tds_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_ThreeDStageFX *e = (SS_ThreeDStageFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	e->update(e);
}

static void tds_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_ThreeDStageFX *e = (SS_ThreeDStageFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	e->update(e);
}

static void tds_reset(SS_InsertionProcessor *self) {
	SS_ThreeDStageFX *e = (SS_ThreeDStageFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	ss_three_d_stage_clear(e);
	e->update(e);
}

static void tds_free(SS_InsertionProcessor *self) {
	ss_three_d_stage_free((SS_ThreeDStageFX *)self);
}

void ss_three_d_stage_free(SS_ThreeDStageFX *e) {
	ss_gs_crosstalk_3d_free(&e->stage_l);
	ss_gs_crosstalk_3d_free(&e->stage_r);
	ss_efx_mono_mix_free(&e->mix);
	free(e);
}

bool ss_three_d_stage_init(SS_ThreeDStageFX *e, uint32_t type, uint32_t sample_rate,
	const uint8_t *defaults, void (*update)(SS_ThreeDStageFX *)) {
	e->base.type = type;
	/* The abstract stage has no process: the type overrides it. */
	e->base.process = NULL;
	e->base.set_parameter = tds_set_param;
	e->base.set_control = tds_set_control;
	e->base.reset = tds_reset;
	e->base.free = tds_free;
	e->sample_rate = (double)sample_rate;
	e->defaults = defaults;
	e->update = update;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	/* The output is a two-way switch. */
	e->param_max[14] = 1;
	ss_efx_mono_mix_init(&e->mix, e->sample_rate);
	ss_gs_crosstalk_3d_init(&e->stage_l, e->sample_rate);
	ss_gs_crosstalk_3d_init(&e->stage_r, e->sample_rate);
	ss_gs_stereo_output_init(&e->output, e->sample_rate);
	return true;
}
