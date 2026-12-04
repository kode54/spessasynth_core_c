/*
 * choruses.c
 * Port of upstream effects/xg/implementation/dsp/effects/choruses.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>

#include "choruses.h"
#include "../blocks/input_eq.h"
#include "../blocks/modulated_line.h"
#include "../conversion.h"
#include "../../../dsp/lfo.h"

#define CELESTE_C_LATE 64
#define CHORUS_3_TAP_LEVEL 1.0467
#define CELESTE_TAP_LEVEL 0.875
/* 1-sample base + 50 ms offset + widest chorus sweep (1024) + celeste tap C. */
#define LONGEST_READ (1 + SS_XG_LONGEST_OFFSET + 1024 + CELESTE_C_LATE)

/* inputEQRanges(5, 10): shelves at 5-8, mid band at 10-12. */
#define CHORUS_EQ_RANGES {5, 4, 40}, {6, 52, 76}, {7, 28, 58}, {8, 52, 76}, {10, 14, 54}, {11, 52, 76}, {12, 10, 120}
static const SS_XGParamRange CHORUS_RANGES[] = {
	{2, 1, 127}, {9, 1, 127}, CHORUS_EQ_RANGES, {14, 0, 1}, {-1, 0, 0}
};
static const SS_XGParamRange FLANGER_RANGES[] = {
	{2, 1, 127}, {9, 1, 127}, CHORUS_EQ_RANGES, {13, 4, 124}, {-1, 0, 0}
};

/* The shared chorus base: input EQ, LFO, a modulated line per side, input mode. */
typedef struct {
	SS_XGInputEQ eq;
	SS_DSPLfo lfo;
	SS_XGModulatedLine left, right;
	bool stereo, hasInputMode, variation;
	double feedback;
	int chorusBlockLate;
} ChorusCommon;

static void cc_init(ChorusCommon *cc, double sr, SS_DSPDelayMemory *m, SS_XGBlock block,
                    unsigned leftTaps, unsigned rightTaps, bool hasInputMode) {
	cc->variation = (block == SS_XG_BLOCK_VARIATION || block == SS_XG_BLOCK_INSERTION);
	cc->hasInputMode = hasInputMode;
	cc->chorusBlockLate = cc->variation ? 0 : 1;
	ss_xg_input_eq_init(&cc->eq, sr, 5, cc->variation ? 10 : -1);
	ss_dsp_lfo_init(&cc->lfo, sr);
	ss_xg_modulated_line_init(&cc->left, sr, m, leftTaps, LONGEST_READ, true);
	ss_xg_modulated_line_init(&cc->right, sr, m, rightTaps, LONGEST_READ, true);
	cc->stereo = false; cc->feedback = 0;
}
static void cc_clear(ChorusCommon *cc) {
	ss_xg_input_eq_clear(&cc->eq);
	ss_xg_modulated_line_clear(&cc->left);
	ss_xg_modulated_line_clear(&cc->right);
	cc->lfo.phase = SS_XG_LFO_START;
}
static void cc_free(ChorusCommon *cc) {
	ss_xg_modulated_line_free(&cc->left);
	ss_xg_modulated_line_free(&cc->right);
}
/* The common update; returns the sweep base (1 + offset). The program then places its taps. */
static double cc_update_begin(ChorusCommon *cc, const int16_t *p) {
	ss_xg_input_eq_set(&cc->eq, p);
	ss_dsp_lfo_set_rate(&cc->lfo, ss_xg_lfo_frequency(p[0]));
	const bool stereo = !cc->hasInputMode || p[14] == 1;
	if(stereo && !cc->stereo) ss_xg_modulated_line_clear(&cc->right);
	cc->stereo = stereo;
	return 1 + ss_xg_offset_samples(p[3]);
}

/* ── The chorus / flanger program (one tap per side, triangle sweep) ─────── */

typedef struct {
	const SS_XGParamRange *ranges;
	int (*sweep)(int);
	double (*feedback)(int);
	double level;
	bool hasInputMode, phaseDifference;
} ChorusLaw;

static const ChorusLaw CHORUS_LAW = {
	CHORUS_RANGES, ss_xg_chorus_sweep, ss_xg_chorus_feedback, SS_XG_MODULATION_TAP_LEVEL, true, false
};
static const ChorusLaw FLANGER_LAW = {
	FLANGER_RANGES, ss_xg_flanger_sweep, ss_xg_feedback_gain, 1, false, true
};

typedef struct {
	SS_XGEffect base;
	ChorusCommon cc;
	const ChorusLaw *law;
	double rightLead;
} ChorusProgram;

static void cp_update(SS_XGEffect *e) {
	ChorusProgram *t = (ChorusProgram *)e;
	const int16_t *p = e->parameters;
	const double base = cc_update_begin(&t->cc, p);
	const double sweep = t->law->sweep(p[1]);
	ss_xg_modulated_line_set_tap(&t->cc.left, 0, base, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.left, 1, base + t->cc.chorusBlockLate, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.right, 0, base + t->cc.chorusBlockLate, sweep, 0);
	t->cc.feedback = t->law->feedback(p[2]);
	t->rightLead = t->law->phaseDifference ? ss_xg_phase_lead(p[13]) : 1;
}
static void cp_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	ChorusProgram *t = (ChorusProgram *)e;
	ChorusCommon *cc = &t->cc;
	const double wet = e->wet * t->law->level;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&cc->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&cc->eq, iR[i]);
		const double phase = ss_dsp_lfo_process(&cc->lfo);
		const double leftSweep = fabs(phase);
		const double rightSweep = fabs(ss_dsp_wrap_phase(phase + t->rightLead));
		double tapL, tapR;
		if(cc->stereo) {
			cc->left.position[0] = leftSweep;
			cc->right.position[0] = rightSweep;
			ss_xg_modulated_line_read(&cc->left, 1);
			ss_xg_modulated_line_read(&cc->right, 1);
			tapL = cc->left.output[0]; tapR = cc->right.output[0];
			ss_xg_modulated_line_write(&cc->left, l + cc->feedback * tapL);
			ss_xg_modulated_line_write(&cc->right, r + cc->feedback * tapR);
		} else {
			cc->left.position[0] = leftSweep;
			cc->left.position[1] = rightSweep;
			ss_xg_modulated_line_read(&cc->left, 2);
			tapL = cc->left.output[0]; tapR = cc->left.output[1];
			ss_xg_modulated_line_write(&cc->left, 0.5 * (l + r) + cc->feedback * tapL);
		}
		oL[i] = (float)(l * e->dry + tapL * wet);
		oR[i] = (float)(r * e->dry + tapR * wet);
	}
}
static void cp_clear(SS_XGEffect *e) { cc_clear(&((ChorusProgram *)e)->cc); }
static void cp_destroy(SS_XGEffect *e) { cc_free(&((ChorusProgram *)e)->cc); free(e); }

static SS_XGEffect *chorus_program_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block,
                                       uint32_t type, const int16_t *defaults, const ChorusLaw *law) {
	ChorusProgram *t = (ChorusProgram *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = type;
	t->base.defaults = defaults;
	t->base.ranges = law->ranges;
	t->base.mix_law = SS_XG_MIX_EQUAL_POWER;
	t->base.update = cp_update; t->base.render = cp_render;
	t->base.clear = cp_clear; t->base.destroy = cp_destroy;
	cc_init(&t->cc, sr, m, block, 2, 1, law->hasInputMode);
	t->law = law; t->rightLead = 1;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

/* ── CHORUS 3 (41 02): two taps per side, triangle + sine ────────────────── */

typedef struct { SS_XGEffect base; ChorusCommon cc; } Chorus3;

static void c3_update(SS_XGEffect *e) {
	Chorus3 *t = (Chorus3 *)e;
	const int16_t *p = e->parameters;
	const double base = cc_update_begin(&t->cc, p);
	const double sineSweep = floor((657.0 * p[1]) / 127 + 0.09);
	const double margin = floor((185.0 * p[1]) / 128 + 0.46);
	const double sweep = sineSweep + 2 * margin;
	ss_xg_modulated_line_set_tap(&t->cc.left, 0, base, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.left, 1, base - (t->cc.variation ? 1 : 0) + margin, sineSweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.left, 2, base, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.left, 3, base + margin, sineSweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.right, 0, base, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.right, 1, base + margin, sineSweep, 0);
	t->cc.feedback = ss_xg_feedback_gain(p[2]) / 2;
}
static void c3_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	Chorus3 *t = (Chorus3 *)e;
	ChorusCommon *cc = &t->cc;
	const double wet = e->wet * CHORUS_3_TAP_LEVEL;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&cc->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&cc->eq, iR[i]);
		const double phase = ss_dsp_lfo_process(&cc->lfo);
		const double leftPhase = ss_dsp_wrap_phase(phase + 2.0 / 3);
		const double rightPhase = ss_dsp_wrap_phase(phase - 2.0 / 3);
		const double leftTriangle = fabs(leftPhase);
		const double leftSine = ss_dsp_raised_cosine(ss_dsp_wrap_phase(leftPhase + 1));
		const double rightTriangle = fabs(rightPhase);
		const double rightSine = ss_dsp_raised_cosine(ss_dsp_wrap_phase(rightPhase + 1));
		double wetL, wetR;
		if(cc->stereo) {
			cc->left.position[0] = leftTriangle; cc->left.position[1] = leftSine;
			cc->right.position[0] = rightTriangle; cc->right.position[1] = rightSine;
			ss_xg_modulated_line_read(&cc->left, 2);
			ss_xg_modulated_line_read(&cc->right, 2);
			wetL = cc->left.output[0] + cc->left.output[1];
			wetR = cc->right.output[0] + cc->right.output[1];
			ss_xg_modulated_line_write(&cc->left, l + cc->feedback * wetL);
			ss_xg_modulated_line_write(&cc->right, r + cc->feedback * wetR);
		} else {
			cc->left.position[0] = leftTriangle; cc->left.position[1] = leftSine;
			cc->left.position[2] = rightTriangle; cc->left.position[3] = rightSine;
			ss_xg_modulated_line_read(&cc->left, 4);
			wetL = cc->left.output[0] + cc->left.output[1];
			wetR = cc->left.output[2] + cc->left.output[3];
			ss_xg_modulated_line_write(&cc->left, 0.5 * (l + r) + cc->feedback * wetL);
		}
		oL[i] = (float)(l * e->dry + wetL * wet);
		oR[i] = (float)(r * e->dry + wetR * wet);
	}
}
static void c3_clear(SS_XGEffect *e) { cc_clear(&((Chorus3 *)e)->cc); }
static void c3_destroy(SS_XGEffect *e) { cc_free(&((Chorus3 *)e)->cc); free(e); }

/* ── The celeste program: three taps on sine (or bent triangle) sweeps ───── */

typedef struct { SS_XGEffect base; ChorusCommon cc; } Celeste;

static void cel_update(SS_XGEffect *e) {
	Celeste *t = (Celeste *)e;
	const int16_t *p = e->parameters;
	const double base = cc_update_begin(&t->cc, p);
	const double sweep = ss_xg_chorus_sweep(p[1]);
	ss_xg_modulated_line_set_tap(&t->cc.left, 0, base, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.left, 1, base + CELESTE_C_LATE, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.left, 2, base + t->cc.chorusBlockLate, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.right, 0, base + t->cc.chorusBlockLate, sweep, 0);
	ss_xg_modulated_line_set_tap(&t->cc.right, 1, base + CELESTE_C_LATE, sweep, 0);
	t->cc.feedback = ss_xg_chorus_feedback(p[2]);
}
static void cel_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	Celeste *t = (Celeste *)e;
	ChorusCommon *cc = &t->cc;
	const double wet = e->wet * CELESTE_TAP_LEVEL;
	const bool bent = cc->variation;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&cc->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&cc->eq, iR[i]);
		const double phase = ss_dsp_lfo_process(&cc->lfo);
		const double pb = ss_dsp_wrap_phase(phase + 2.0 / 3);
		const double pc = ss_dsp_wrap_phase(phase - 2.0 / 3);
		const double a = bent ? ss_dsp_bent_triangle(phase) : ss_dsp_raised_cosine(phase);
		const double b = bent ? ss_dsp_bent_triangle(pb) : ss_dsp_raised_cosine(pb);
		const double c = bent ? ss_dsp_bent_triangle(pc) : ss_dsp_raised_cosine(pc);
		double wetL, wetR;
		if(cc->stereo) {
			cc->left.position[0] = a; cc->left.position[1] = c;
			cc->right.position[0] = b; cc->right.position[1] = c;
			ss_xg_modulated_line_read(&cc->left, 2);
			ss_xg_modulated_line_read(&cc->right, 2);
			wetL = cc->left.output[0] + cc->left.output[1];
			wetR = cc->right.output[0] + cc->right.output[1];
			ss_xg_modulated_line_write(&cc->left, l + cc->feedback * cc->left.output[0]);
			ss_xg_modulated_line_write(&cc->right, r + cc->feedback * cc->right.output[0]);
		} else {
			cc->left.position[0] = a; cc->left.position[1] = c; cc->left.position[2] = b;
			ss_xg_modulated_line_read(&cc->left, 3);
			wetL = cc->left.output[0] + cc->left.output[1];
			wetR = cc->left.output[2] + cc->left.output[1];
			ss_xg_modulated_line_write(&cc->left, 0.5 * (l + r) + cc->feedback * cc->left.output[0]);
		}
		oL[i] = (float)(l * e->dry + wetL * wet);
		oR[i] = (float)(r * e->dry + wetR * wet);
	}
}
static void cel_clear(SS_XGEffect *e) { cc_clear(&((Celeste *)e)->cc); }
static void cel_destroy(SS_XGEffect *e) { cc_free(&((Celeste *)e)->cc); free(e); }

static SS_XGEffect *celeste_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block,
                                uint32_t type, const int16_t *defaults) {
	Celeste *t = (Celeste *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = type;
	t->base.defaults = defaults;
	t->base.ranges = CHORUS_RANGES;
	t->base.mix_law = SS_XG_MIX_EQUAL_POWER;
	t->base.update = cel_update; t->base.render = cel_render;
	t->base.clear = cel_clear; t->base.destroy = cel_destroy;
	cc_init(&t->cc, sr, m, block, 3, 2, true);
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

/* ── The 17 types ────────────────────────────────────────────────────────── */

#define CP(name, type, law, ...) \
	static const int16_t name##_DEFAULTS[16] = { __VA_ARGS__ }; \
	SS_XGEffect *ss_xg_##name##_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b) { \
		return chorus_program_new(sr, m, b, type, name##_DEFAULTS, law); \
	}

CP(chorus1, 0x4100, &CHORUS_LAW, 6, 54, 77, 106, 0, 28, 64, 46, 64, 64, 46, 64, 10, 0, 0, 0)
CP(chorus2, 0x4101, &CHORUS_LAW, 8, 63, 64, 30, 0, 28, 62, 42, 58, 64, 46, 64, 10, 0, 0, 0)
CP(chorus4, 0x4108, &CHORUS_LAW, 9, 32, 69, 104, 0, 28, 64, 46, 64, 64, 46, 64, 10, 0, 1, 0)
CP(gm_chorus1, 0x4103, &CHORUS_LAW, 9, 10, 64, 109, 0, 28, 64, 46, 64, 64, 46, 64, 10, 0, 0, 0)
CP(gm_chorus2, 0x4104, &CHORUS_LAW, 26, 34, 67, 105, 0, 28, 64, 46, 64, 64, 46, 64, 10, 0, 0, 0)
CP(gm_chorus3, 0x4105, &CHORUS_LAW, 9, 34, 69, 105, 0, 28, 64, 46, 66, 64, 46, 64, 10, 0, 0, 0)
CP(gm_chorus4, 0x4106, &CHORUS_LAW, 26, 29, 75, 102, 0, 28, 64, 46, 64, 64, 46, 64, 10, 0, 0, 0)
CP(fb_chorus, 0x4107, &CHORUS_LAW, 6, 43, 107, 111, 0, 28, 64, 46, 64, 64, 46, 64, 10, 0, 0, 0)
CP(flanger1, 0x4300, &FLANGER_LAW, 14, 14, 104, 2, 0, 28, 64, 46, 64, 96, 40, 64, 10, 4, 1, 0)
CP(flanger2, 0x4301, &FLANGER_LAW, 32, 17, 26, 2, 0, 28, 64, 46, 60, 96, 40, 64, 10, 4, 1, 0)
CP(flanger3, 0x4308, &FLANGER_LAW, 4, 109, 109, 2, 0, 28, 64, 46, 64, 127, 40, 64, 10, 4, 1, 0)
CP(gm_flanger, 0x4307, &FLANGER_LAW, 3, 21, 120, 1, 0, 28, 64, 46, 64, 96, 40, 64, 10, 4, 0, 0)

static const int16_t CHORUS3_DEFAULTS[16] = { 4, 44, 64, 110, 0, 28, 64, 46, 66, 64, 46, 64, 10, 0, 0, 0 };
SS_XGEffect *ss_xg_chorus3_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	Chorus3 *t = (Chorus3 *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = 0x4102;
	t->base.defaults = CHORUS3_DEFAULTS;
	t->base.ranges = CHORUS_RANGES;
	t->base.mix_law = SS_XG_MIX_EQUAL_POWER;
	t->base.update = c3_update; t->base.render = c3_render;
	t->base.clear = c3_clear; t->base.destroy = c3_destroy;
	cc_init(&t->cc, sr, m, block, 4, 2, true);
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

#define CEL(name, type, ...) \
	static const int16_t name##_DEFAULTS[16] = { __VA_ARGS__ }; \
	SS_XGEffect *ss_xg_##name##_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b) { \
		return celeste_new(sr, m, b, type, name##_DEFAULTS); \
	}

CEL(celeste1, 0x4200, 12, 32, 64, 0, 0, 28, 64, 46, 64, 127, 40, 68, 10, 0, 0, 0)
CEL(celeste2, 0x4201, 28, 18, 90, 2, 0, 28, 62, 42, 60, 84, 40, 68, 10, 0, 0, 0)
CEL(celeste3, 0x4202, 4, 63, 44, 2, 0, 28, 64, 46, 68, 127, 40, 68, 10, 0, 0, 0)
CEL(celeste4, 0x4208, 8, 29, 64, 0, 0, 28, 64, 51, 66, 127, 40, 68, 10, 0, 1, 0)
