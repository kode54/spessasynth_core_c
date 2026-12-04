/*
 * phasers.c
 * Port of upstream effects/xg/implementation/dsp/effects/phasers.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>

#include "phasers.h"
#include "sweep_effect.h"
#include "../blocks/allpass_chain.h"
#include "../conversion.h"

#define RIGHT_OFFSET 0.93794
#define PHASER_COMMON_RANGES {3, 1, 127}, {9, 1, 127}, {5, 4, 40}, {6, 52, 76}, {7, 28, 58}, {8, 52, 76}

/* ── PHASER 1 (48 00) ────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffect base;
	SweepCommon sw;
	SS_XGAllpassChain chain;
	SS_XGSampleLag leftLag;
	bool stereo;
} Phaser1;

static const int16_t PHASER1_DEFAULTS[16] = { 8, 111, 74, 104, 0, 28, 64, 46, 64, 64, 6, 1, 64, 0, 0, 0 };
static const SS_XGParamRange PHASER1_RANGES[] = {
	PHASER_COMMON_RANGES, {10, 4, 12}, {11, 0, 1}, {-1, 0, 0}
};
static void phaser1_update(SS_XGEffect *e) {
	Phaser1 *t = (Phaser1 *)e;
	ss_xg_sweep_update_begin(&t->sw, e->parameters);
	const int16_t *p = e->parameters;
	ss_xg_allpass_chain_set_stages(&t->chain, p[10]);
	ss_xg_allpass_chain_set_feedback(&t->chain, ss_xg_feedback_gain(p[3]));
	t->stereo = p[11] == 1;
}
static void phaser1_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	Phaser1 *t = (Phaser1 *)e;
	const unsigned early = (unsigned)e->parameters[10] - 1;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->sw.eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->sw.eq, iR[i]);
		ss_xg_allpass_chain_set_coefficient(&t->chain,
			ss_xg_phaser_sweep(t->sw.bottom + t->sw.span * fabs(ss_dsp_lfo_process(&t->sw.lfo))));
		const double end = ss_xg_allpass_chain_process(&t->chain, 0.5 * (l + r));
		const double side = ss_xg_sample_lag_process(&t->leftLag, t->chain.taps[early]);
		oL[i] = (float)(l * e->dry + (t->stereo ? side : end) * e->wet);
		oR[i] = (float)(r * e->dry + (t->stereo ? -end : end) * e->wet);
	}
}
static void phaser1_clear(SS_XGEffect *e) {
	Phaser1 *t = (Phaser1 *)e;
	ss_xg_sweep_clear(&t->sw);
	ss_xg_allpass_chain_clear(&t->chain);
	ss_xg_sample_lag_clear(&t->leftLag);
}
static void phaser1_destroy(SS_XGEffect *e) {
	ss_xg_allpass_chain_free(&((Phaser1 *)e)->chain);
	free(e);
}
SS_XGEffect *ss_xg_phaser1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	Phaser1 *t = (Phaser1 *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = 0x4800;
	t->base.defaults = PHASER1_DEFAULTS;
	t->base.ranges = PHASER1_RANGES;
	t->base.mix_law = SS_XG_MIX_EQUAL_POWER;
	t->base.update = phaser1_update; t->base.render = phaser1_render;
	t->base.clear = phaser1_clear; t->base.destroy = phaser1_destroy;
	ss_xg_sweep_init(&t->sw, sr);
	ss_xg_allpass_chain_init(&t->chain, sr, 12, 1, 1);
	ss_xg_sample_lag_init(&t->leftLag, sr);
	t->stereo = true;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

/* ── PHASER 2 (48 08) ────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffect base;
	SweepCommon sw;
	SS_XGAllpassChain left, right;
	double rightBottom, rightSpan, shift;
} Phaser2;

static const int16_t PHASER2_DEFAULTS[16] = { 8, 111, 74, 108, 0, 28, 64, 46, 64, 64, 5, 1, 4, 0, 0, 0 };
static const SS_XGParamRange PHASER2_RANGES[] = {
	PHASER_COMMON_RANGES, {10, 3, 6}, {12, 4, 124}, {-1, 0, 0}
};
static void phaser2_update(SS_XGEffect *e) {
	Phaser2 *t = (Phaser2 *)e;
	ss_xg_sweep_update_begin(&t->sw, e->parameters);
	const int16_t *p = e->parameters;
	const double feedback = ss_xg_feedback_gain(p[3]);
	ss_xg_allpass_chain_set_stages(&t->left, p[10]);
	ss_xg_allpass_chain_set_feedback(&t->left, feedback);
	ss_xg_allpass_chain_set_stages(&t->right, p[10]);
	ss_xg_allpass_chain_set_feedback(&t->right, feedback);
	t->rightBottom = RIGHT_OFFSET * p[2];
	t->rightSpan = ((127 - t->rightBottom) * p[1]) / 127;
	t->shift = (p[12] - 64) / 60.0;
}
static void phaser2_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	Phaser2 *t = (Phaser2 *)e;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->sw.eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->sw.eq, iR[i]);
		const double triangle = fabs(ss_dsp_lfo_process(&t->sw.lfo));
		/* The right triangle is the left one moved and folded at both ends. */
		double folded = triangle + t->shift;
		if(folded < 0) folded = -folded;
		else if(folded > 1) folded = 2 - folded;
		ss_xg_allpass_chain_set_coefficient(&t->left, ss_xg_phaser_sweep(t->sw.bottom + t->sw.span * triangle));
		ss_xg_allpass_chain_set_coefficient(&t->right, ss_xg_phaser_sweep(t->rightBottom + t->rightSpan * folded));
		oL[i] = (float)(l * e->dry + ss_xg_allpass_chain_process(&t->left, l) * e->wet);
		oR[i] = (float)(r * e->dry + ss_xg_allpass_chain_process(&t->right, r) * e->wet);
	}
}
static void phaser2_clear(SS_XGEffect *e) {
	Phaser2 *t = (Phaser2 *)e;
	ss_xg_sweep_clear(&t->sw);
	ss_xg_allpass_chain_clear(&t->left);
	ss_xg_allpass_chain_clear(&t->right);
}
static void phaser2_destroy(SS_XGEffect *e) {
	Phaser2 *t = (Phaser2 *)e;
	ss_xg_allpass_chain_free(&t->left);
	ss_xg_allpass_chain_free(&t->right);
	free(e);
}
SS_XGEffect *ss_xg_phaser2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	Phaser2 *t = (Phaser2 *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = 0x4808;
	t->base.defaults = PHASER2_DEFAULTS;
	t->base.ranges = PHASER2_RANGES;
	t->base.mix_law = SS_XG_MIX_EQUAL_POWER;
	t->base.update = phaser2_update; t->base.render = phaser2_render;
	t->base.clear = phaser2_clear; t->base.destroy = phaser2_destroy;
	ss_xg_sweep_init(&t->sw, sr);
	ss_xg_allpass_chain_init(&t->left, sr, 6, 0, 1);
	ss_xg_allpass_chain_init(&t->right, sr, 6, 0, 1);
	t->rightBottom = 0; t->rightSpan = 0; t->shift = 0;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
