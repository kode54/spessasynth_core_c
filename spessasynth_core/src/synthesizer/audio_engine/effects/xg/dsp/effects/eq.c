/*
 * eq.c
 * Port of upstream effects/xg/implementation/dsp/effects/{two_band_eq,three_band_eq}.ts.
 */
#include <stdlib.h>

#include "eq.h"
#include "../blocks/input_eq.h"
#include "../conversion.h"
#include "../../../dsp/first_order_filter.h"
#include "../../../dsp/svf_section.h"

/* ── 2BAND EQ (4D 00) ────────────────────────────────────────────────────── */

typedef struct { SS_XGEffect base; SS_XGInputEQ eq; } SS_XGTwoBandEQ;

static const int16_t TWO_BAND_DEFAULTS[16] = {
	28, 70, 46, 70, 0, 0, 0, 0, 0, 127, 34, 64, 10, 0, 0, 0
};
/* inputEQRanges(0): the four shelf parameters. */
static const SS_XGParamRange TWO_BAND_RANGES[] = {
	{0, 4, 40}, {1, 52, 76}, {2, 28, 58}, {3, 52, 76}, {-1, 0, 0}
};
static void two_band_update(SS_XGEffect *e) {
	SS_XGTwoBandEQ *t = (SS_XGTwoBandEQ *)e;
	ss_xg_input_eq_set(&t->eq, e->parameters);
}
static void two_band_render(SS_XGEffect *e, const float *iL, const float *iR,
                            float *oL, float *oR, int n) {
	SS_XGTwoBandEQ *t = (SS_XGTwoBandEQ *)e;
	for(int i = 0; i < n; i++) {
		oL[i] = (float)ss_xg_input_eq_process_left(&t->eq, iL[i]);
		oR[i] = (float)ss_xg_input_eq_process_right(&t->eq, iR[i]);
	}
}
static void two_band_clear(SS_XGEffect *e) { ss_xg_input_eq_clear(&((SS_XGTwoBandEQ *)e)->eq); }
static void two_band_destroy(SS_XGEffect *e) { free(e); }

SS_XGEffect *ss_xg_two_band_eq_new(double sr, SS_DSPDelayMemory *memory, SS_XGBlock block) {
	SS_XGTwoBandEQ *t = (SS_XGTwoBandEQ *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, memory, block);
	t->base.type = 0x4D00;
	t->base.defaults = TWO_BAND_DEFAULTS;
	t->base.ranges = TWO_BAND_RANGES;
	t->base.mix_law = SS_XG_MIX_NONE;
	t->base.update = two_band_update;
	t->base.render = two_band_render;
	t->base.clear = two_band_clear;
	t->base.destroy = two_band_destroy;
	ss_xg_input_eq_init(&t->eq, sr, 0, -1);
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

/* ── 3BAND EQ (4C 00) ────────────────────────────────────────────────────── */

/* One channel: low shelf (two half-gain sections), mid peaking, high shelf (two sections). */
typedef struct {
	SS_DSPFirstOrder low1, low2, high1, high2;
	SS_DSPSVF mid;
} ThreeBandChain;

static void chain_init(ThreeBandChain *c, double sr) {
	ss_dsp_fo_init(&c->low1, sr);
	ss_dsp_fo_init(&c->low2, sr);
	ss_dsp_fo_init(&c->high1, sr);
	ss_dsp_fo_init(&c->high2, sr);
	ss_dsp_svf_init(&c->mid, sr);
}
static void chain_set(ThreeBandChain *c, const int16_t *p) {
	const double lowFrequency = ss_xg_eq_frequency(p[5]);
	const double lowGain = ss_xg_eq_gain(p[0]) / 2;
	const double highFrequency = ss_xg_eq_frequency(p[6]);
	const double highGain = ss_xg_eq_gain(p[4]) / 2;
	ss_dsp_fo_low_shelf_plateau(&c->low1, lowFrequency, lowGain);
	ss_dsp_fo_low_shelf_plateau(&c->low2, lowFrequency, lowGain);
	ss_dsp_svf_peaking(&c->mid, ss_xg_eq_frequency(p[1]), ss_xg_eq_q(p[3]), ss_xg_eq_gain(p[2]));
	ss_dsp_fo_high_shelf_plateau(&c->high1, highFrequency, highGain);
	ss_dsp_fo_high_shelf_plateau(&c->high2, highFrequency, highGain);
}
static double chain_process(ThreeBandChain *c, double x) {
	const double low = ss_dsp_fo_process(&c->low2, ss_dsp_fo_process(&c->low1, x));
	return ss_dsp_fo_process(&c->high2, ss_dsp_fo_process(&c->high1, ss_dsp_svf_process(&c->mid, low)));
}
static void chain_clear(ThreeBandChain *c) {
	ss_dsp_fo_clear(&c->low1); ss_dsp_fo_clear(&c->low2);
	ss_dsp_fo_clear(&c->high1); ss_dsp_fo_clear(&c->high2);
	ss_dsp_svf_clear(&c->mid);
}

typedef struct { SS_XGEffect base; ThreeBandChain left, right; bool stereo; } SS_XGThreeBandEQ;

static const int16_t THREE_BAND_DEFAULTS[16] = {
	70, 34, 60, 10, 70, 28, 46, 0, 0, 127, 0, 0, 0, 0, 0, 0
};
static const SS_XGParamRange THREE_BAND_RANGES[] = {
	{0, 52, 76}, {1, 14, 54}, {2, 52, 76}, {3, 10, 120}, {4, 52, 76},
	{5, 8, 40}, {6, 28, 58}, {14, 0, 1}, {-1, 0, 0}
};
static void three_band_update(SS_XGEffect *e) {
	SS_XGThreeBandEQ *t = (SS_XGThreeBandEQ *)e;
	const bool stereo = e->parameters[14] == 1;
	/* The right chain starts from silence when the mode turns stereo. */
	if(stereo && !t->stereo) chain_clear(&t->right);
	t->stereo = stereo;
	chain_set(&t->left, e->parameters);
	chain_set(&t->right, e->parameters);
}
static void three_band_render(SS_XGEffect *e, const float *iL, const float *iR,
                              float *oL, float *oR, int n) {
	SS_XGThreeBandEQ *t = (SS_XGThreeBandEQ *)e;
	if(t->stereo) {
		for(int i = 0; i < n; i++) {
			oL[i] = (float)chain_process(&t->left, iL[i]);
			oR[i] = (float)chain_process(&t->right, iR[i]);
		}
		return;
	}
	for(int i = 0; i < n; i++) {
		const float y = (float)chain_process(&t->left, 0.5 * (iL[i] + iR[i]));
		oL[i] = y; oR[i] = y;
	}
}
static void three_band_clear(SS_XGEffect *e) {
	SS_XGThreeBandEQ *t = (SS_XGThreeBandEQ *)e;
	chain_clear(&t->left); chain_clear(&t->right);
}
static void three_band_destroy(SS_XGEffect *e) { free(e); }

SS_XGEffect *ss_xg_three_band_eq_new(double sr, SS_DSPDelayMemory *memory, SS_XGBlock block) {
	SS_XGThreeBandEQ *t = (SS_XGThreeBandEQ *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, memory, block);
	t->base.type = 0x4C00;
	t->base.defaults = THREE_BAND_DEFAULTS;
	t->base.ranges = THREE_BAND_RANGES;
	t->base.mix_law = SS_XG_MIX_NONE;
	t->base.update = three_band_update;
	t->base.render = three_band_render;
	t->base.clear = three_band_clear;
	t->base.destroy = three_band_destroy;
	chain_init(&t->left, sr);
	chain_init(&t->right, sr);
	t->stereo = false;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
