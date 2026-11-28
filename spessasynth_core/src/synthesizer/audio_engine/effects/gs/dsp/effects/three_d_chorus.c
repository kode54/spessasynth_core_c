/*
 * three_d_chorus.c
 * 3D Chorus (0x0144) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/three_d_chorus.ts: L+R through a
 * chorus (two voices 180 degrees apart) into the 3D stage, then the balance
 * and the EQ.  The chorus reads four times: reads 0 and 1 drive the right
 * output, reads 2 and 3 the same a 32 kHz sample earlier for the left one.
 * Parameters: 1 pre delay, 2 rate (Rate1 column), 3 depth, 15 output
 * (speaker, phones), 16 balance, 17 low gain, 18 high gain, 20 level.  EFX
 * control source 1 modulates the rate, source 2 the balance.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/lfo.h"
#include "../blocks/modulated_delay.h"
#include "three_d_stage_effect.h"

/* The line holds the 100 ms pre delay and the swing, with a ms to spare. */
#define TC_LONGEST_MS (101.0 + SS_EFX_SWING_MS)

static const uint8_t TC_DEFAULTS[20] = {
	0x0a, 0x08, 0x48, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x00, 0x50
};

typedef struct {
	/* First: the shared stage's free runs on this pointer. */
	SS_ThreeDStageFX stage;
	SS_GSLfo lfo;
	SS_GSModulatedDelay voices;
} SS_ThreeDChorusFX;

static void tc_update(SS_ThreeDStageFX *self) {
	SS_ThreeDChorusFX *e = (SS_ThreeDChorusFX *)self;
	const uint8_t *p = self->parameters;
	ss_gs_lfo_set_rate(&e->lfo, ss_efx_rate1(ss_three_d_stage_controlled(self, 0, 1)));
	const double pre = ss_efx_pre_delay(p[0]);
	const double depth = ss_efx_modulation_depth(p[2]);
	for(int read = 0; read < 4; read++) {
		/* The early pair reads a 32 kHz sample before the late one. */
		double ms = pre - (read >> 1) * SS_EFX_STEP_MS;
		if(ms < 0) ms = 0;
		ss_gs_mod_delay_set_pre_delay(&e->voices, read, ms);
		ss_gs_mod_delay_set_depth(&e->voices, read, depth);
		ss_gs_mod_delay_set_phase(&e->voices, read, (read & 1) * 180.0);
	}
	ss_three_d_stage_apply(self);
}

static void tc_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_ThreeDChorusFX *e = (SS_ThreeDChorusFX *)self;
	SS_ThreeDStageFX *s = &e->stage;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = iL[i];
		const double r = iR[i];
		ss_gs_mod_delay_process(&e->voices, ss_efx_mono_mix_process(&s->mix, l, r),
			ss_gs_lfo_process(&e->lfo));
		const double *v = e->voices.output;
		ss_gs_crosstalk_3d_process(&s->stage_l, v[2], v[3]);
		ss_gs_crosstalk_3d_process(&s->stage_r, v[0], v[1]);
		ss_gs_stereo_output_process(&s->output, l, s->stage_l.left, r, s->stage_r.right);
		const double ol = s->output.left;
		const double or = s->output.right;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void tc_reset(SS_InsertionProcessor *self) {
	SS_ThreeDChorusFX *e = (SS_ThreeDChorusFX *)self;
	memcpy(e->stage.parameters, e->stage.defaults, sizeof(e->stage.parameters));
	ss_three_d_stage_clear(&e->stage);
	ss_gs_lfo_clear(&e->lfo);
	ss_gs_mod_delay_clear(&e->voices);
	e->stage.update(&e->stage);
}

static void tc_free(SS_InsertionProcessor *self) {
	SS_ThreeDChorusFX *e = (SS_ThreeDChorusFX *)self;
	ss_gs_mod_delay_free(&e->voices);
	ss_three_d_stage_free(&e->stage);
}

SS_InsertionProcessor *ss_insertion_three_d_chorus_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_ThreeDChorusFX *e = (SS_ThreeDChorusFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	if(!ss_three_d_stage_init(&e->stage, type, sample_rate, TC_DEFAULTS, tc_update)) {
		free(e);
		return NULL;
	}
	if(!ss_gs_mod_delay_init(&e->voices, (double)sample_rate, TC_LONGEST_MS, 4)) {
		ss_three_d_stage_free(&e->stage);
		return NULL;
	}
	ss_gs_lfo_init(&e->lfo, (double)sample_rate);
	e->stage.base.process = tc_process;
	e->stage.base.reset = tc_reset;
	e->stage.base.free = tc_free;
	e->stage.base.reset(&e->stage.base);
	return &e->stage.base;
}
