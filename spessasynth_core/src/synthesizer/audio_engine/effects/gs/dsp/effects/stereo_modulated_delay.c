/**
 * stereo_modulated_delay.c
 * The shared stage of the stereo choruses and flangers. Port of upstream
 * effects/gs/implementation/dsp/effects/stereo_modulated_delay.ts: one LFO
 * drives both channels' modulated delay lines (the right read offset by the
 * phase), whose reads mix with the dry input through the balance and the
 * 2-band EQ.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "stereo_modulated_delay.h"

int ss_efx_stereo_mod_delay_controlled(const SS_StereoModDelayFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

void ss_efx_stereo_mod_delay_set_output(SS_StereoModDelayFX *e, int balance, int low, int high,
	int level) {
	ss_gs_stereo_output_set(&e->output, balance, low, high,
		ss_efx_level_gain(level) * SS_EFX_STAGE_GAIN);
}

/** The LFO phase of this sample (the step flanger holds it in steps). */
static double smd_next_phase(SS_StereoModDelayFX *e) {
	if(!e->stepped) return ss_gs_lfo_process(&e->lfo);
	const double phase = ss_gs_lfo_process(&e->lfo);
	e->step_clock += e->step_increment;
	if(e->step_clock >= 0) {
		e->held_phase = phase;
		e->step_clock = -1;
	}
	return e->held_phase;
}

static void smd_clear(SS_StereoModDelayFX *e) {
	ss_gs_lfo_clear(&e->lfo);
	ss_gs_mod_delay_clear(&e->delay_l);
	ss_gs_mod_delay_clear(&e->delay_r);
	ss_gs_stereo_output_clear(&e->output);
	e->step_clock = 0;
	e->held_phase = 0;
}

static void smd_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_StereoModDelayFX *e = (SS_StereoModDelayFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double phase = smd_next_phase(e);
		const double l = iL[i];
		const double r = iR[i];
		ss_gs_mod_delay_process(&e->delay_l, l * SS_EFX_LINE_INPUT, phase);
		ss_gs_mod_delay_process(&e->delay_r, r * SS_EFX_LINE_INPUT, phase);
		ss_gs_stereo_output_process(&e->output, l, e->delay_l.output[0],
			r, e->delay_r.output[0]);
		const double ol = e->output.left;
		const double or = e->output.right;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void smd_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_StereoModDelayFX *e = (SS_StereoModDelayFX *)self;
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v < e->param_min[idx] || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	e->update(e);
}

static void smd_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_StereoModDelayFX *e = (SS_StereoModDelayFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	e->update(e);
}

static void smd_reset(SS_InsertionProcessor *self) {
	SS_StereoModDelayFX *e = (SS_StereoModDelayFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	smd_clear(e);
	e->update(e);
}

static void smd_free(SS_InsertionProcessor *self) {
	SS_StereoModDelayFX *e = (SS_StereoModDelayFX *)self;
	ss_gs_mod_delay_free(&e->delay_l);
	ss_gs_mod_delay_free(&e->delay_r);
	free(e);
}

bool ss_efx_stereo_mod_delay_init(SS_StereoModDelayFX *e, uint32_t type, uint32_t sample_rate,
	const uint8_t *defaults, void (*update)(SS_StereoModDelayFX *), int reads) {
	e->base.type = type;
	e->base.process = smd_process;
	e->base.set_parameter = smd_set_param;
	e->base.set_control = smd_set_control;
	e->base.reset = smd_reset;
	e->base.free = smd_free;
	e->sample_rate = (double)sample_rate;
	e->defaults = defaults;
	e->update = update;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	memset(e->param_min, 0, sizeof(e->param_min));
	const double sr = (double)sample_rate;
	ss_gs_lfo_init(&e->lfo, sr);
	if(!ss_gs_mod_delay_init(&e->delay_l, sr, SS_SMD_LONGEST_MS, reads)) return false;
	if(!ss_gs_mod_delay_init(&e->delay_r, sr, SS_SMD_LONGEST_MS, reads)) {
		ss_gs_mod_delay_free(&e->delay_l);
		return false;
	}
	ss_gs_stereo_output_init(&e->output, sr);
	return true;
}
