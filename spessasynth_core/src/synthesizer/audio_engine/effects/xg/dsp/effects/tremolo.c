/*
 * tremolo.c
 * Port of upstream effects/xg/implementation/dsp/effects/tremolo.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>

#include "tremolo.h"
#include "../blocks/input_eq.h"
#include "../blocks/modulated_line.h"
#include "../conversion.h"
#include "../../../dsp/lfo.h"

/* 1 sample after the input plus the widest pitch sweep (124). */
#define LONGEST_READ (1 + 124)
#define TREMOLO_EQ_RANGES {5, 4, 40}, {6, 52, 76}, {7, 28, 58}, {8, 52, 76}, {10, 14, 54}, {11, 52, 76}, {12, 10, 120}

/* ── TREMOLO (46 00) ─────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffect base;
	SS_XGInputEQ eq;
	SS_DSPLfo lfo;
	SS_XGModulatedLine left, right;
	bool stereo;
	double amplitude, rightLead;
} Tremolo;

static const int16_t TREMOLO_DEFAULTS[16] = {
	83, 56, 0, 0, 0, 28, 64, 46, 64, 127, 40, 64, 10, 64, 0, 0
};
static const SS_XGParamRange TREMOLO_RANGES[] = {
	{9, 1, 127}, TREMOLO_EQ_RANGES, {13, 4, 124}, {14, 0, 1}, {-1, 0, 0}
};
static void tremolo_update(SS_XGEffect *e) {
	Tremolo *t = (Tremolo *)e;
	const int16_t *p = e->parameters;
	ss_xg_input_eq_set(&t->eq, p);
	ss_dsp_lfo_set_rate(&t->lfo, ss_xg_lfo_frequency(p[0]));
	t->amplitude = p[1] / 127.0;
	const double sweep = ss_xg_pitch_sweep(p[2]);
	ss_xg_modulated_line_set_tap(&t->left, 0, 1, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->left, 1, 1, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->right, 0, 1, sweep, 0);
	t->rightLead = ss_xg_phase_lead(p[13]);
	const bool stereo = p[14] == 1;
	if(stereo && !t->stereo) ss_xg_modulated_line_clear(&t->right);
	t->stereo = stereo;
}
static void tremolo_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	Tremolo *t = (Tremolo *)e;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->eq, iR[i]);
		const double p = ss_dsp_lfo_process(&t->lfo);
		const double u = ss_dsp_bent_triangle(p);
		const double v = ss_dsp_bent_triangle(ss_dsp_wrap_phase(p + t->rightLead));
		double tapL, tapR;
		if(t->stereo) {
			t->left.position[0] = u; t->right.position[0] = v;
			ss_xg_modulated_line_read(&t->left, 1);
			ss_xg_modulated_line_read(&t->right, 1);
			ss_xg_modulated_line_write(&t->left, l);
			ss_xg_modulated_line_write(&t->right, r);
			tapL = t->left.output[0]; tapR = t->right.output[0];
		} else {
			t->left.position[0] = u; t->left.position[1] = v;
			ss_xg_modulated_line_read(&t->left, 2);
			ss_xg_modulated_line_write(&t->left, 0.5 * (l + r));
			tapL = t->left.output[0]; tapR = t->left.output[1];
		}
		oL[i] = (float)(tapL * SS_XG_MODULATION_TAP_LEVEL * (1 - t->amplitude * u));
		oR[i] = (float)(tapR * SS_XG_MODULATION_TAP_LEVEL * (1 - t->amplitude * v));
	}
}
static void tremolo_clear(SS_XGEffect *e) {
	Tremolo *t = (Tremolo *)e;
	ss_xg_input_eq_clear(&t->eq);
	ss_xg_modulated_line_clear(&t->left);
	ss_xg_modulated_line_clear(&t->right);
	t->lfo.phase = SS_XG_LFO_START;
}
static void tremolo_destroy(SS_XGEffect *e) {
	Tremolo *t = (Tremolo *)e;
	ss_xg_modulated_line_free(&t->left);
	ss_xg_modulated_line_free(&t->right);
	free(e);
}
SS_XGEffect *ss_xg_tremolo_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	Tremolo *t = (Tremolo *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = 0x4600;
	t->base.defaults = TREMOLO_DEFAULTS;
	t->base.ranges = TREMOLO_RANGES;
	t->base.mix_law = SS_XG_MIX_NONE;
	t->base.update = tremolo_update; t->base.render = tremolo_render;
	t->base.clear = tremolo_clear; t->base.destroy = tremolo_destroy;
	ss_xg_input_eq_init(&t->eq, sr, 5, 10);
	ss_dsp_lfo_init(&t->lfo, sr);
	ss_xg_modulated_line_init(&t->left, sr, m, 2, LONGEST_READ, false);
	ss_xg_modulated_line_init(&t->right, sr, m, 1, LONGEST_READ, false);
	t->stereo = false; t->amplitude = 0; t->rightLead = 0;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

/* ── AUTO PAN (47 00) ────────────────────────────────────────────────────── */

static double soft_pan(double phase) {
	const double v = 2 * ss_dsp_raised_cosine(phase) - 1;
	return 0.5 + 0.25 * v * (3 - v * v);
}
static double hard_pan(double phase) {
	return fmax(0, fmin(1, 0.5 + 7.75 * (2 * ss_dsp_raised_cosine(phase) - 1)));
}
static const double DIRECTIONS[6][2] = {
	{0, 1}, {1.0 / 3, 0}, {0, 1.0 / 3}, {1.0 / 2, 0}, {0, 1.0 / 2}, {0, 1}
};

typedef struct {
	SS_XGEffect base;
	SS_XGInputEQ eq;
	SS_DSPLfo lfo;
	SS_XGModulatedLine line;
	double amplitude, leftLead, rightLead;
	bool hard;
} AutoPan;

static const int16_t AUTOPAN_DEFAULTS[16] = {
	76, 80, 32, 5, 0, 28, 64, 46, 64, 127, 40, 64, 10, 0, 0, 0
};
static const SS_XGParamRange AUTOPAN_RANGES[] = {
	{3, 0, 5}, {9, 1, 127}, TREMOLO_EQ_RANGES, {-1, 0, 0}
};
static void auto_pan_update(SS_XGEffect *e) {
	AutoPan *t = (AutoPan *)e;
	const int16_t *p = e->parameters;
	ss_xg_input_eq_set(&t->eq, p);
	ss_dsp_lfo_set_rate(&t->lfo, ss_xg_lfo_frequency(p[0]));
	t->amplitude = p[1] / 127.0;
	const int direction = p[3];
	t->leftLead = DIRECTIONS[direction][0];
	t->rightLead = DIRECTIONS[direction][1];
	t->hard = direction == 5;
	const double sweep = (direction == 3 || direction == 4) ? ss_xg_pitch_sweep(p[2]) : 0;
	ss_xg_modulated_line_set_tap(&t->line, 0, 1, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->line, 1, 1, sweep, 0);
}
static void auto_pan_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	AutoPan *t = (AutoPan *)e;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->eq, iR[i]);
		const double p = ss_dsp_lfo_process(&t->lfo);
		const double pl = ss_dsp_wrap_phase(p + t->leftLead);
		const double pr = ss_dsp_wrap_phase(p + t->rightLead);
		const double x = t->hard ? hard_pan(pl) : soft_pan(pl);
		const double y = t->hard ? hard_pan(pr) : soft_pan(pr);
		t->line.position[0] = x; t->line.position[1] = y;
		ss_xg_modulated_line_read(&t->line, 2);
		ss_xg_modulated_line_write(&t->line, 0.5 * (l + r));
		oL[i] = (float)(t->line.output[0] * (1 - t->amplitude * x));
		oR[i] = (float)(t->line.output[1] * (1 - t->amplitude * y));
	}
}
static void auto_pan_clear(SS_XGEffect *e) {
	AutoPan *t = (AutoPan *)e;
	ss_xg_input_eq_clear(&t->eq);
	ss_xg_modulated_line_clear(&t->line);
	t->lfo.phase = SS_XG_LFO_START;
}
static void auto_pan_destroy(SS_XGEffect *e) {
	ss_xg_modulated_line_free(&((AutoPan *)e)->line);
	free(e);
}
SS_XGEffect *ss_xg_auto_pan_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	AutoPan *t = (AutoPan *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = 0x4700;
	t->base.defaults = AUTOPAN_DEFAULTS;
	t->base.ranges = AUTOPAN_RANGES;
	t->base.mix_law = SS_XG_MIX_NONE;
	t->base.update = auto_pan_update; t->base.render = auto_pan_render;
	t->base.clear = auto_pan_clear; t->base.destroy = auto_pan_destroy;
	ss_xg_input_eq_init(&t->eq, sr, 5, 10);
	ss_dsp_lfo_init(&t->lfo, sr);
	ss_xg_modulated_line_init(&t->line, sr, m, 2, LONGEST_READ, false);
	t->amplitude = 0; t->leftLead = 0; t->rightLead = 1; t->hard = false;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
