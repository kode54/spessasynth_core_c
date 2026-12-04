/*
 * delays.c
 * Port of upstream effects/xg/implementation/dsp/effects/delays.ts.
 */
#include <stdlib.h>

#include "delays.h"
#include "../blocks/input_eq.h"
#include "../blocks/tapped_line.h"
#include "../conversion.h"

/* Dry/Wet (balance) + the stereo input EQ at parameters 13-16 (0-based 12-15). */
#define DELAY_COMMON_RANGES {9, 1, 127}, {12, 4, 40}, {13, 52, 76}, {14, 28, 58}, {15, 52, 76}, {-1, 0, 0}

/* ── DELAY L,C,R (05 00) ─────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffect base;
	SS_XGInputEQ eq;
	SS_XGTappedLine line;
	double feedback, centerLevel, damp;
} SS_XGDelayLCR;

static const int16_t LCR_DEFAULTS[16] = {
	3333, 1667, 5000, 5000, 74, 100, 10, 0, 0, 32, 0, 60, 28, 64, 46, 64
};
static const SS_XGParamRange LCR_RANGES[] = {
	{0, 1, 14860}, {1, 1, 14860}, {2, 1, 14860}, {3, 1, 14860}, {4, 1, 127}, {6, 1, 10},
	DELAY_COMMON_RANGES
};
static const unsigned LCR_LATER[1] = { 3 };
static const bool LCR_BAND[4] = { false, false, false, true };

static void lcr_update(SS_XGEffect *e) {
	SS_XGDelayLCR *t = (SS_XGDelayLCR *)e;
	ss_xg_input_eq_set(&t->eq, e->parameters);
	const int16_t *p = e->parameters;
	for(int tap = 0; tap < 4; tap++)
		ss_xg_tapped_line_set_tap(&t->line, tap, ss_xg_delay_samples(p[tap]));
	t->feedback = ss_xg_feedback_gain(p[4]);
	t->centerLevel = ss_xg_level_gain(p[5]);
	t->damp = ss_xg_high_damp_weight(p[6]);
	ss_xg_tapped_line_set_later_reads(&t->line, t->damp != 1);
}
static void lcr_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	SS_XGDelayLCR *t = (SS_XGDelayLCR *)e;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->eq, iR[i]);
		ss_xg_tapped_line_read(&t->line);
		const double center = t->line.output[2] * t->centerLevel;
		const double back = t->damp * t->line.output[3] + (1 - t->damp) * t->line.later[0];
		ss_xg_tapped_line_write(&t->line, 0.5 * (l + r) + t->feedback * back);
		oL[i] = (float)(l * e->dry + (t->line.output[0] + center) * e->wet);
		oR[i] = (float)(r * e->dry + (t->line.output[1] + center) * e->wet);
	}
}
static void lcr_clear(SS_XGEffect *e) {
	SS_XGDelayLCR *t = (SS_XGDelayLCR *)e;
	ss_xg_input_eq_clear(&t->eq);
	ss_xg_tapped_line_clear(&t->line);
}
static void lcr_destroy(SS_XGEffect *e) {
	ss_xg_tapped_line_free(&((SS_XGDelayLCR *)e)->line);
	free(e);
}
SS_XGEffect *ss_xg_delay_lcr_new(double sr, SS_DSPDelayMemory *memory, SS_XGBlock block) {
	SS_XGDelayLCR *t = (SS_XGDelayLCR *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, memory, block);
	t->base.type = 0x0500;
	t->base.defaults = LCR_DEFAULTS;
	t->base.ranges = LCR_RANGES;
	t->base.mix_law = SS_XG_MIX_BALANCE;
	t->base.update = lcr_update; t->base.render = lcr_render;
	t->base.clear = lcr_clear; t->base.destroy = lcr_destroy;
	ss_xg_input_eq_init(&t->eq, sr, 12, -1);
	ss_xg_tapped_line_init(&t->line, sr, memory, 4, ss_xg_delay_samples(14860), LCR_LATER, 1, LCR_BAND);
	t->feedback = 0; t->centerLevel = 0; t->damp = 1;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

/* ── DELAY L,R (06 00) ───────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffect base;
	SS_XGInputEQ eq;
	SS_XGTappedLine line;
	double feedback, damp;
} SS_XGDelayLR;

static const int16_t LR_DEFAULTS[16] = {
	2500, 3750, 3752, 3750, 87, 10, 0, 0, 0, 32, 0, 60, 28, 64, 46, 64
};
static const SS_XGParamRange LR_RANGES[] = {
	{0, 1, 14860}, {1, 1, 14860}, {2, 1, 14860}, {3, 1, 14860}, {4, 1, 127}, {5, 1, 10},
	DELAY_COMMON_RANGES
};
static const unsigned LR_LATER[2] = { 2, 3 };
static const bool LR_BAND[4] = { false, false, true, true };

static void lr_update(SS_XGEffect *e) {
	SS_XGDelayLR *t = (SS_XGDelayLR *)e;
	ss_xg_input_eq_set(&t->eq, e->parameters);
	const int16_t *p = e->parameters;
	for(int tap = 0; tap < 4; tap++)
		ss_xg_tapped_line_set_tap(&t->line, tap, ss_xg_delay_samples(p[tap]));
	t->feedback = ss_xg_feedback_gain(p[4]);
	t->damp = ss_xg_high_damp_weight(p[5]);
	ss_xg_tapped_line_set_later_reads(&t->line, t->damp != 1);
}
static void lr_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	SS_XGDelayLR *t = (SS_XGDelayLR *)e;
	const double half = t->feedback / 2;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->eq, iR[i]);
		ss_xg_tapped_line_read(&t->line);
		const double back = t->damp * (t->line.output[2] + t->line.output[3]) +
			(1 - t->damp) * (t->line.later[0] + t->line.later[1]);
		ss_xg_tapped_line_write(&t->line, 0.5 * (l + r) + half * back);
		oL[i] = (float)(l * e->dry + t->line.output[0] * e->wet);
		oR[i] = (float)(r * e->dry + t->line.output[1] * e->wet);
	}
}
static void lr_clear(SS_XGEffect *e) {
	SS_XGDelayLR *t = (SS_XGDelayLR *)e;
	ss_xg_input_eq_clear(&t->eq);
	ss_xg_tapped_line_clear(&t->line);
}
static void lr_destroy(SS_XGEffect *e) {
	ss_xg_tapped_line_free(&((SS_XGDelayLR *)e)->line);
	free(e);
}
SS_XGEffect *ss_xg_delay_lr_new(double sr, SS_DSPDelayMemory *memory, SS_XGBlock block) {
	SS_XGDelayLR *t = (SS_XGDelayLR *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, memory, block);
	t->base.type = 0x0600;
	t->base.defaults = LR_DEFAULTS;
	t->base.ranges = LR_RANGES;
	t->base.mix_law = SS_XG_MIX_BALANCE;
	t->base.update = lr_update; t->base.render = lr_render;
	t->base.clear = lr_clear; t->base.destroy = lr_destroy;
	ss_xg_input_eq_init(&t->eq, sr, 12, -1);
	ss_xg_tapped_line_init(&t->line, sr, memory, 4, ss_xg_delay_samples(14860), LR_LATER, 2, LR_BAND);
	t->feedback = 0; t->damp = 1;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

/* ── ECHO (07 00) ────────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffect base;
	SS_XGInputEQ eq;
	SS_XGTappedLine left, right;
	double feedbackLeft, feedbackRight, delay2Level, damp;
} SS_XGEcho;

static const int16_t ECHO_DEFAULTS[16] = {
	1700, 80, 1780, 80, 10, 1700, 1780, 0, 0, 40, 0, 60, 28, 64, 46, 64
};
static const SS_XGParamRange ECHO_RANGES[] = {
	{0, 1, 7430}, {1, 1, 127}, {2, 1, 7430}, {3, 1, 127}, {4, 1, 10}, {5, 1, 7430}, {6, 1, 7430},
	DELAY_COMMON_RANGES
};
static const unsigned ECHO_LATER[1] = { 0 };
static const bool ECHO_BAND[2] = { true, false };

static void echo_update(SS_XGEffect *e) {
	SS_XGEcho *t = (SS_XGEcho *)e;
	ss_xg_input_eq_set(&t->eq, e->parameters);
	const int16_t *p = e->parameters;
	ss_xg_tapped_line_set_tap(&t->left, 0, ss_xg_delay_samples(p[0]));
	ss_xg_tapped_line_set_tap(&t->left, 1, ss_xg_delay_samples(p[5]));
	ss_xg_tapped_line_set_tap(&t->right, 0, ss_xg_delay_samples(p[2]));
	ss_xg_tapped_line_set_tap(&t->right, 1, ss_xg_delay_samples(p[6]));
	t->feedbackLeft = ss_xg_feedback_gain(p[1]);
	t->feedbackRight = ss_xg_feedback_gain(p[3]);
	t->damp = ss_xg_high_damp_weight(p[4]);
	ss_xg_tapped_line_set_later_reads(&t->left, t->damp != 1);
	ss_xg_tapped_line_set_later_reads(&t->right, t->damp != 1);
	t->delay2Level = ss_xg_level_gain(p[7]);
	const unsigned reads = t->delay2Level == 0 ? 1 : 2;
	ss_xg_tapped_line_set_read_count(&t->left, reads);
	ss_xg_tapped_line_set_read_count(&t->right, reads);
}
static void echo_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	SS_XGEcho *t = (SS_XGEcho *)e;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->eq, iR[i]);
		ss_xg_tapped_line_read(&t->left);
		ss_xg_tapped_line_read(&t->right);
		const double backL = t->damp * t->left.output[0] + (1 - t->damp) * t->left.later[0];
		const double backR = t->damp * t->right.output[0] + (1 - t->damp) * t->right.later[0];
		ss_xg_tapped_line_write(&t->left, l + t->feedbackLeft * backL);
		ss_xg_tapped_line_write(&t->right, r + t->feedbackRight * backR);
		oL[i] = (float)(l * e->dry + (t->left.output[0] + t->left.output[1] * t->delay2Level) * e->wet);
		oR[i] = (float)(r * e->dry + (t->right.output[0] + t->right.output[1] * t->delay2Level) * e->wet);
	}
}
static void echo_clear(SS_XGEffect *e) {
	SS_XGEcho *t = (SS_XGEcho *)e;
	ss_xg_input_eq_clear(&t->eq);
	ss_xg_tapped_line_clear(&t->left);
	ss_xg_tapped_line_clear(&t->right);
}
static void echo_destroy(SS_XGEffect *e) {
	SS_XGEcho *t = (SS_XGEcho *)e;
	ss_xg_tapped_line_free(&t->left);
	ss_xg_tapped_line_free(&t->right);
	free(e);
}
SS_XGEffect *ss_xg_echo_new(double sr, SS_DSPDelayMemory *memory, SS_XGBlock block) {
	SS_XGEcho *t = (SS_XGEcho *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, memory, block);
	t->base.type = 0x0700;
	t->base.defaults = ECHO_DEFAULTS;
	t->base.ranges = ECHO_RANGES;
	t->base.mix_law = SS_XG_MIX_BALANCE;
	t->base.update = echo_update; t->base.render = echo_render;
	t->base.clear = echo_clear; t->base.destroy = echo_destroy;
	ss_xg_input_eq_init(&t->eq, sr, 12, -1);
	const unsigned shortDelay = ss_xg_delay_samples(7430);
	ss_xg_tapped_line_init(&t->left, sr, memory, 2, shortDelay, ECHO_LATER, 1, ECHO_BAND);
	ss_xg_tapped_line_init(&t->right, sr, memory, 2, shortDelay, ECHO_LATER, 1, ECHO_BAND);
	t->feedbackLeft = 0; t->feedbackRight = 0; t->delay2Level = 0; t->damp = 1;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

/* ── CROSS DELAY (08 00) ─────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffect base;
	SS_XGInputEQ eq;
	SS_XGTappedLine toRight, toLeft;
	double feedback, damp;
	int inputSelect;
} SS_XGCrossDelay;

static const int16_t CROSS_DEFAULTS[16] = {
	1700, 1750, 111, 1, 10, 0, 0, 0, 0, 32, 0, 60, 28, 64, 46, 64
};
static const SS_XGParamRange CROSS_RANGES[] = {
	{0, 1, 7430}, {1, 1, 7430}, {2, 1, 127}, {3, 0, 2}, {4, 1, 10},
	DELAY_COMMON_RANGES
};
static const unsigned CROSS_LATER[1] = { 0 };
static const bool CROSS_BAND[1] = { true };

static void cross_update(SS_XGEffect *e) {
	SS_XGCrossDelay *t = (SS_XGCrossDelay *)e;
	ss_xg_input_eq_set(&t->eq, e->parameters);
	const int16_t *p = e->parameters;
	ss_xg_tapped_line_set_tap(&t->toRight, 0, ss_xg_delay_samples(p[0]));
	ss_xg_tapped_line_set_tap(&t->toLeft, 0, ss_xg_delay_samples(p[1]));
	t->feedback = ss_xg_feedback_gain(p[2]);
	t->inputSelect = p[3];
	t->damp = ss_xg_high_damp_weight(p[4]);
	ss_xg_tapped_line_set_later_reads(&t->toRight, t->damp != 1);
	ss_xg_tapped_line_set_later_reads(&t->toLeft, t->damp != 1);
}
static void cross_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	SS_XGCrossDelay *t = (SS_XGCrossDelay *)e;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->eq, iR[i]);
		ss_xg_tapped_line_read(&t->toRight);
		ss_xg_tapped_line_read(&t->toLeft);
		const double right = t->toRight.output[0];
		const double left = t->toLeft.output[0];
		const double mono = 0.5 * (l + r);
		const double intoRight = t->inputSelect == 0 ? mono : (t->inputSelect == 2 ? l : 0);
		const double intoLeft = t->inputSelect == 1 ? mono : (t->inputSelect == 2 ? r : 0);
		const double backFromLeft = t->damp * left + (1 - t->damp) * t->toLeft.later[0];
		const double backFromRight = t->damp * right + (1 - t->damp) * t->toRight.later[0];
		ss_xg_tapped_line_write(&t->toRight, intoRight + t->feedback * backFromLeft);
		ss_xg_tapped_line_write(&t->toLeft, intoLeft + t->feedback * backFromRight);
		oL[i] = (float)(l * e->dry + left * e->wet);
		oR[i] = (float)(r * e->dry + right * e->wet);
	}
}
static void cross_clear(SS_XGEffect *e) {
	SS_XGCrossDelay *t = (SS_XGCrossDelay *)e;
	ss_xg_input_eq_clear(&t->eq);
	ss_xg_tapped_line_clear(&t->toRight);
	ss_xg_tapped_line_clear(&t->toLeft);
}
static void cross_destroy(SS_XGEffect *e) {
	SS_XGCrossDelay *t = (SS_XGCrossDelay *)e;
	ss_xg_tapped_line_free(&t->toRight);
	ss_xg_tapped_line_free(&t->toLeft);
	free(e);
}
SS_XGEffect *ss_xg_cross_delay_new(double sr, SS_DSPDelayMemory *memory, SS_XGBlock block) {
	SS_XGCrossDelay *t = (SS_XGCrossDelay *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, memory, block);
	t->base.type = 0x0800;
	t->base.defaults = CROSS_DEFAULTS;
	t->base.ranges = CROSS_RANGES;
	t->base.mix_law = SS_XG_MIX_BALANCE;
	t->base.update = cross_update; t->base.render = cross_render;
	t->base.clear = cross_clear; t->base.destroy = cross_destroy;
	ss_xg_input_eq_init(&t->eq, sr, 12, -1);
	const unsigned shortDelay = ss_xg_delay_samples(7430);
	ss_xg_tapped_line_init(&t->toRight, sr, memory, 1, shortDelay, CROSS_LATER, 1, CROSS_BAND);
	ss_xg_tapped_line_init(&t->toLeft, sr, memory, 1, shortDelay, CROSS_LATER, 1, CROSS_BAND);
	t->feedback = 0; t->inputSelect = 0; t->damp = 1;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
