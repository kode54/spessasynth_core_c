/*
 * three_d_delay.c
 * 3D Delay (0x0157) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/three_d_delay.ts: L+R plus the
 * feedback from the center tap through the HF damp into one line; the left
 * and right taps go through the 3D stage (at left and right 90 degrees), the
 * center tap straight to both sides, then the balance and the EQ.  Parameters:
 * 1-3 center, left and right delay (Dly3 column), 4 feedback (from the center
 * tap), 5-7 center, left and right level, 8 HF damp, 15 output (speaker,
 * phones), 16 balance, 17 low gain, 18 high gain, 20 level.  EFX control
 * source 1 modulates the feedback, source 2 the balance.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/delay.h"
#include "three_d_stage_effect.h"

/* The taps: center, left and right for the right output, then the same one
 * 32 kHz sample earlier for the left one.  The delay parameters 1-3 come in
 * the same order. */
#define TC_TAP_CENTER 0
#define TC_TAP_LEFT 1
#define TC_TAP_RIGHT 2
#define TC_TAP_EARLY 3

static const uint8_t TD_DEFAULTS[20] = {
	0x74, 0x6a, 0x6e, 0x50, 0x28, 0x40, 0x40, 0x7f, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x40, 0x40, 0x00, 0x7f
};

typedef struct {
	/* First: the shared stage's free runs on this pointer. */
	SS_ThreeDStageFX stage;
	SS_GSTapDelay delay;
	double feedback, center, left, right;
} SS_ThreeDDelayFX;

static void tdd_update(SS_ThreeDStageFX *self) {
	SS_ThreeDDelayFX *e = (SS_ThreeDDelayFX *)self;
	const uint8_t *p = self->parameters;
	for(int tap = TC_TAP_CENTER; tap <= TC_TAP_RIGHT; tap++) {
		const double ms = ss_efx_delay3(p[tap]);
		ss_gs_tap_delay_set_tap(&e->delay, tap, ms);
		double early = ms - SS_EFX_STEP_MS;
		if(early < 0) early = 0;
		ss_gs_tap_delay_set_tap(&e->delay, TC_TAP_EARLY + tap, early);
	}
	e->feedback = ss_efx_feedback_gain(ss_three_d_stage_controlled(self, 0, 3));
	e->center = ss_efx_level_gain(p[4]);
	e->left = ss_efx_level_gain(p[5]);
	e->right = ss_efx_level_gain(p[6]);
	ss_gs_tap_delay_set_hf_damp(&e->delay, ss_efx_hf_damp(p[7]));
	ss_three_d_stage_apply(self);
}

static void tdd_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_ThreeDDelayFX *e = (SS_ThreeDDelayFX *)self;
	SS_ThreeDStageFX *s = &e->stage;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = iL[i];
		const double r = iR[i];
		ss_gs_tap_delay_process(&e->delay,
			ss_efx_mono_mix_process(&s->mix, l, r)
			+ ss_gs_tap_delay_feedback(&e->delay, 1) * e->feedback);
		const double *t = e->delay.output;
		ss_gs_crosstalk_3d_process(&s->stage_l, e->left * t[TC_TAP_EARLY + TC_TAP_LEFT],
			e->right * t[TC_TAP_EARLY + TC_TAP_RIGHT]);
		ss_gs_crosstalk_3d_process(&s->stage_r, e->left * t[TC_TAP_LEFT],
			e->right * t[TC_TAP_RIGHT]);
		ss_gs_stereo_output_process(&s->output, l,
			s->stage_l.left + e->center * t[TC_TAP_EARLY + TC_TAP_CENTER], r,
			s->stage_r.right + e->center * t[TC_TAP_CENTER]);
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

static void tdd_reset(SS_InsertionProcessor *self) {
	SS_ThreeDDelayFX *e = (SS_ThreeDDelayFX *)self;
	memcpy(e->stage.parameters, e->stage.defaults, sizeof(e->stage.parameters));
	ss_three_d_stage_clear(&e->stage);
	ss_gs_tap_delay_clear(&e->delay);
	e->stage.update(&e->stage);
}

static void tdd_free(SS_InsertionProcessor *self) {
	SS_ThreeDDelayFX *e = (SS_ThreeDDelayFX *)self;
	ss_gs_tap_delay_free(&e->delay);
	ss_three_d_stage_free(&e->stage);
}

SS_InsertionProcessor *ss_insertion_three_d_delay_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_ThreeDDelayFX *e = (SS_ThreeDDelayFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	if(!ss_three_d_stage_init(&e->stage, type, sample_rate, TD_DEFAULTS, tdd_update)) {
		free(e);
		return NULL;
	}
	if(!ss_gs_tap_delay_init(&e->delay, (double)sample_rate, 6, 501.0)) {
		ss_three_d_stage_free(&e->stage);
		return NULL;
	}
	ss_gs_tap_delay_set_feedback_tap(&e->delay, TC_TAP_CENTER);
	ss_gs_tap_delay_set_damp_taps(&e->delay, true);
	e->stage.base.process = tdd_process;
	e->stage.base.reset = tdd_reset;
	e->stage.base.free = tdd_free;
	e->stage.base.reset(&e->stage.base);
	return &e->stage.base;
}
