/*
 * pitch_shifter_effect.c
 * Port of upstream
 * effects/gs/implementation/dsp/effects/pitch_shifter_effect.ts.
 */
#include "pitch_shifter_effect.h"

#include <string.h>

#include "../glue.h"

int ss_efx_pitch_shifter_controlled(const SS_PitchShifterFX *e, int source,
	int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void ps_process(SS_InsertionProcessor *self,
                       const float *iL, const float *iR,
                       float *oL, float *oR,
                       float *oRev, float *oCho, float *oDel,
                       int start, int n) {
	SS_PitchShifterFX *e = (SS_PitchShifterFX *)self;
	const unsigned voices = e->shifter.voices;
	const double input_gain = e->inputGain;
	for(int i = 0; i < n; i++) {
		const double l = iL[i], r = iR[i];
		ss_gs_pitch_shifter_process(&e->shifter,
			ss_efx_mono_mix_process(&e->mix, l, r) * input_gain);
		double left = 0, right = 0;
		for(unsigned v = 0; v < voices; v++) {
			left += e->gainsL[v] * e->shifter.early[v];
			right += e->gainsR[v] * e->shifter.output[v];
		}
		/* The left output takes the voices one 32 kHz sample ahead (the
		 * shared stage's timing of the mono types). */
		ss_gs_stereo_output_process(&e->out, l, left, r, right);
		oL[start + i] = (float)e->out.left;
		oR[start + i] = (float)e->out.right;
		/* The sends take the processed output, mono. */
		const double mono = (e->out.left + e->out.right) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * self->send_level_to_reverb);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * self->send_level_to_chorus);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * self->send_level_to_delay);
	}
}

static void ps_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_PitchShifterFX *e = (SS_PitchShifterFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	/* Like the hardware, a value outside the type's range is ignored. */
	if(v < e->param_min[idx] || v > e->param_max[idx]) return;
	/* The fine pitch column only reaches -100 to +100 cents: a write outside
	 * it is clamped, not refused (unlike the coarse limits). */
	for(int f = 0; f < 2; f++) {
		if(e->fine_parameters[f] == idx) {
			if(v < 14) v = 14;
			if(v > 114) v = 114;
			break;
		}
	}
	e->parameters[idx] = (uint8_t)v;
	e->update(e);
}

static void ps_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_PitchShifterFX *e = (SS_PitchShifterFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	e->update(e);
}

static void ps_reset(SS_InsertionProcessor *self) {
	SS_PitchShifterFX *e = (SS_PitchShifterFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	ss_efx_mono_mix_clear(&e->mix);
	ss_gs_pitch_shifter_clear(&e->shifter);
	ss_gs_stereo_output_clear(&e->out);
	e->update(e);
}

void ss_efx_pitch_shifter_effect_init(SS_PitchShifterFX *e, uint32_t type,
	uint32_t sample_rate, const uint8_t *defaults, unsigned voices) {
	e->base.type = type;
	e->base.process = ps_process;
	e->base.set_parameter = ps_set_param;
	e->base.set_control = ps_set_control;
	e->base.reset = ps_reset;
	e->base.free = ss_efx_pitch_shifter_effect_free;
	e->defaults = defaults;
	for(int i = 0; i < 20; i++) {
		e->param_max[i] = 127;
		e->param_min[i] = 0;
	}
	e->fine_parameters[0] = e->fine_parameters[1] = -1;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_gs_pitch_shifter_init(&e->shifter, sr, voices);
	ss_gs_stereo_output_init(&e->out, sr);
}

void ss_efx_pitch_shifter_effect_free(SS_InsertionProcessor *self) {
	SS_PitchShifterFX *e = (SS_PitchShifterFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_gs_pitch_shifter_free(&e->shifter);
	free(e);
}
